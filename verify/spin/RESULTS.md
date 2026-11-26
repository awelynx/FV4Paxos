# verify/spin: SPIN model of the Go Paxos node (R50 to R53)

**Scope.** Everything below is about a hand-written Promela model,
`verify/spin/paxos.pml`. It transfers to `go_original/pkg/paxos/server.go` only
as far as the conformance check of section 3 supports: on seven closed
scenarios the model and the Go code have the same number of states and edges
and exactly the same set of reachable local transitions. Nothing here is a
proof about the Go code, and nothing is claimed outside the listed scenarios,
bounds and caps.

All numbers in this file were measured by one complete run of
`sh verify/spin/run.sh` (started 2026-11-26T05:13:30Z, finished 05:34:53Z,
exit 0, console output in `out/run_stdout.txt`). Section 8 lists what did not
finish and what was not run.

## 1. How to reproduce

From the repository root:

```sh
sh verify/spin/run.sh            # all groups: r50 r51 r52 r53 (about 21 minutes)
sh verify/spin/run.sh r50        # one group
```

| Item | Value |
| --- | --- |
| SPIN | `Spin Version 6.5.2 -- 6 December 2019` (`/opt/homebrew/bin/spin`) |
| C compiler | `Apple clang version 21.0.0 (clang-2100.4.1.1)` |
| Python / Go (replays only) | 3.15.2 / go1.25.1 darwin/arm64 |
| Host | Darwin 27.2.0 arm64 |
| Commit | `06596fb9cdf0b0f6ec3e90125321fb6956b7719b`, branch `yuxuan/part-c-verify`; `git status --porcelain -- go_original c0 c1 fuzzing tests results` empty |
| `go_original/pkg/paxos/server.go` sha256 | `93ff4b5aa0c992d9d1480e1c929b7becc8e06ac01d57feee526d3c8331d17e8c` |
| `verify/spin/paxos.pml` sha256 | `9e19bbc99f29caea33cf151b68cb8e4f56d30c9cf30c8e0f313a6edcbd72b3d1` |
| Other hashes (message.go, state.go, the Go exports used as reference) | `out/env.txt` |

Every verifier run is made by `tools/one.sh NAME "<spin defines>" "<cc defines>" <pan args>`,
which executes exactly these three commands in `build/NAME/` and logs them at
the top of `out/NAME.log`:

```sh
spin -o2 -a <spin defines> paxos.pml
cc -O2 -w -DMEMLIM=4096 -DNOREDUCE <cc defines> -o pan pan.c
python3 verify/tools/run_capped.py --mem-gb 6 --time-s 600 -- ./pan <pan args>
```

Runs are strictly sequential; nothing is started in the background; the limits
were never raised. `-DNOREDUCE` switches partial-order reduction off.
`out/summary.md` (generated, reproduced in section 9) has one row per run with
the three argument lists.

Trail replays (`tools/replay.sh`) use `spin -t` (SPIN's simulator on one path,
not a verifier run). The two Go replays (`tools/go_replay.sh`) run one
`go test -overlay` of the frozen driver `tests/go_oracle_test.go` on a fixture,
also through the capped wrapper; nothing is written into `go_original/`.

## 2. The model

One Promela statement, a `d_step`, is one scheduler event of
`go_original/pkg/base/state.go`:

- `timer(t)` = `State.TriggerNodeTimer` (`TriggerTimer` then `StartPropose`);
- `deliver(k, w)` = one successor of `State.HandleMessage(k, true)`, i.e. of
  `Server.MessageHandler` on pending message `k`. Each pool slot has two
  alternatives: `w = 0` is the only successor, or the "advance" successor when
  the handler returns two; `w = 1` is the "keep waiting" successor and is
  enabled only by the guard `TWOSUCC` (fresh reply of the current session and
  phase, success count reaches the majority, response count not yet 3), which
  is the condition under which the Go handler returns two successors
  (`server.go:172-200`, `:237-263`). An assertion inside the handler checks that
  the guard and the handler agree.

### Correspondence between Go fields and Promela variables

| Go (`server.go`, `message.go`, `state.go`) | Promela (`paxos.pml`) | Encoding |
| --- | --- | --- |
| `ServerAttribute.n_p` | `n_p[i]` | byte |
| `ServerAttribute.n_a` | `n_a[i]` | byte |
| `ServerAttribute.v_a` | `v_a[i]` | 0 = nil, 1 = "v1", 2 = "v2" |
| `ServerAttribute.agreedValue` | `agreed[i]` | same |
| `Proposer.N` | `pN[i]` | byte |
| `Proposer.Phase` | `phase[i]` | 0 = "", 1 = propose, 2 = accept, 3 = decide |
| `Proposer.N_a_max` | `pNaMax[i]` | byte |
| `Proposer.V` | `pV[i]` | value code |
| `Proposer.SuccessCount` | `succ[i]` | byte |
| `Proposer.ResponseCount` | `resp[i]` | byte |
| `Proposer.Responses []bool` | `bits[i]` | bit j = `Responses[j]` |
| `Proposer.SessionId` | `sid[i]` | byte |
| `Proposer.InitialValue` | macro `INITV(i)` | constant per scenario, no variable |
| `ServerAttribute.peers`, `me`, `timeout` | none | constants (3 peers, index i, timer always present) |
| `State.Network` (pending multiset) | `int pool[POOLSZ]` | one packed int per message, array kept sorted descending, 0 = empty slot |
| message kind, `From`, `To` | bits 23-25, 21-22, 19-20 | kinds 1..5 = ProposeRequest, ProposeResponse, AcceptRequest, AcceptResponse, DecideRequest |
| `SessionId` of every message | bits 15-18 | |
| `ProposeRequest.N`, `AcceptRequest.N` | bits 11-14 | |
| `ProposeResponse.Ok`, `AcceptResponse.Ok` | bit 10 | |
| `ProposeResponse.N_p`, `AcceptResponse.N_p` | bits 6-9 | carried although no handler reads it: it is part of the Go protocol key |
| `ProposeResponse.N_a` | bits 2-5 | |
| `ProposeResponse.V_a`, `AcceptRequest.V`, `DecideRequest.V` | bits 0-1 | value code |
| scenario timer budget (part of the Go dedup key) | `left[2]` | only in S3r, S1b, S2c and R52 |

Not state: the scratch variables `h_*` and `off_*` are declared `hidden`
(outside the state vector, always written before they are read inside one
`d_step`). History variables (`voted`, `ch`) exist only with `-DHIST`; the
ghosts `tick`, `busy` only with `-DLIVE`; `ev` only with `-DLOCK`.

The departures from textbook Paxos listed in the task are modelled literally:
`pN = n_p + 1` without node id; prepare granted for `N > n_p`, accept for
`N >= n_p`, both replies carry the pre-update `n_p`; a proposer's requests to
itself go through the pool; two successors on a majority unless all three
replies are in, and a waiting proposer advances on the next fresh reply when
`succ >= 2` even if that reply is negative; replies matched by session id and
phase, duplicates filtered by the bitmap; DecideRequest sets `agreed` and `v_a`
unconditionally and leaves `n_a`; the timer restarts a round at any time, also
after learning, with the node's own initial value.

## 3. R50: conformance of the model to the code

### How the counts are made comparable

1. **One process, one control location.** The conformance scenarios use a
   single process `Sched`. Every event is one `d_step`, after which control is
   back at the same `do`. The process counter therefore has one value in every
   state after the leading timer steps; each pre-timer state has its own
   counter value but is a single state, and the Go search counts those states
   too. There are no channels.
2. **Canonical pool.** The pending multiset is a sorted array of packed
   messages, so two delivery orders that leave the same multiset give the same
   state vector.
3. **No auxiliary state.** Scratch variables are `hidden`; `InitialValue` is a
   macro; no history or ghost variable exists in the conformance builds.
4. **`spin -o2`.** By default SPIN 6.5.2 silently removes `agreed` from the
   state vector because the handlers only write it (in `pan.h`:
   `/* hidden variable: */ uchar agreed[3]`). `-o2` ("don't hide write-only
   variables") keeps it. The run `r50_S0_spin_default` (without `-o2`) also
   stores 883 states, i.e. in S0 `agreedValue` is determined by the rest of the
   state; all other runs use `-o2`.
5. **Reading pan's numbers.** "states, stored" is the number of distinct state
   vectors. "transitions" is stored + matched, which is the number of edges
   plus one (pan counts storing the initial state; checked on a three-line toy
   model and visible in every row below).
6. **Independent count.** A second build (`spin -DDUMP`, `cc -DPRINTF`) prints,
   for every transition pan executes, the global state before and after as
   Promela variables (three nodes, sorted pool, budget), the handling node's
   state before and after, the event and the outbox. `tools/conformance.py`
   counts distinct printed global states, edges, BFS depth, terminal states,
   deliveries with two successors and distinct `(node state, event)` local
   transitions from those lines only, never from pan's statistics.
7. **Local transition relation.** The same script translates the model's local
   transitions into the text format of the Go exports written by the sibling
   task `verify/equiv` (`verify/equiv/out/s0_go.txt`,
   `verify/equiv/out/scen/<scenario>_go.txt`; read only, hashes in
   `out/env.txt`) and compares, per `(node state, event)`, the set of
   successors, each successor being the node state plus its ordered outbox.
   For the large scenarios the lines are piped straight into the script
   (nothing kept on disk) and only this comparison and the edge count are made.

Without `-o2` my first independent count gave 894 printed states instead of
883, because the printed `agreed` was a stale hidden variable; that is how item
4 was found. No other normalisation was needed.

### Result

| Scenario | Reference states / edges / depth | pan stored / transitions | Independent count from printed states | Local transitions: model vs Go export | Verdict |
| --- | --- | --- | --- | --- | --- |
| S0 | 883 / 2,842 / 16 | 883 / 2,843 (= 2,842 + 1), depth 16 | 883 states, 2,842 edges, BFS depth 16, 1 terminal (all three learned v1), 144 deliveries with two successors | 211 = 211 (timer 1, PRQ 27, PRS 106, ARQ 20, ARS 48, DRQ 9); 26 with two successors, 237 successors; identical | **match** |
| S1c | 847 / 2,746 / 16 | 847 / 2,747, depth 16 | 847 states, 2,746 edges, BFS depth 16, 1 terminal, 144 two-successor deliveries; root equals the unique S0 terminal state | 176 = 176, identical | **match** |
| S3 | 23 / 33 | 23 / 34, depth 11 | 23 states, 33 edges, BFS depth 11, 3 terminals, 4 two-successor deliveries | 19 = 19, identical | **match** |
| S2a | 152,460 / 796,734 (table); 152,462 / 796,736 (`verify/equiv` Go search) | 152,462 / 796,737, depth 23 | 796,736 printed edges (states not recounted) | 1,484 = 1,484, identical | **match** with the Go search; +2 states and +2 edges against the table, see below |
| S3r (extra) | 1,114 / 2,989 | 1,114 / 2,990 | 2,989 printed edges | 399 = 399, identical | **match** |
| S1b (extra) | 2,305,022 / 14,283,573 | 2,305,022 / 14,283,574 | 14,283,573 printed edges | 5,593 = 5,593, identical | **match** |
| S2c (extra) | 5,149,125 / 31,935,104 | 5,149,125 / 31,935,105 | 31,935,104 printed edges | 13,384 = 13,384, identical | **match** |
| S0 with the majority threshold lowered to 1 (`-DMAJ=1`, mutant K1) | 7,927 / 36,217 / 16 (`verify/monitor`) | 7,927 / 36,218, depth 16 | not dumped | not compared | **match** on counts |

Notes.

- pan's "depth reached" is the longest DFS path. In S0, S1c and S3 it equals
  the BFS depth computed independently from the dump (16, 16, 11).
- S2a: the model has 2 states and 2 edges more than the SCENARIOS.md table.
  It counts the initial state, the state between the two leading timers, and
  the two timer edges; the Go search of `verify/equiv`
  (`out/scen/S2a_search.log`: `states=152462 edges=796736 timer_events=2`)
  counts the same way and agrees exactly. I did not inspect how the pilot that
  produced 152,460 counted, so "the pilot starts after both timers" is the
  likely explanation, not a checked one.
- The S1c initial state is written as initial values in the model; the script
  checks that it equals the unique terminal state of the S0 dump.
- The Go exports are not produced by this task. If they change, rerun
  `run.sh r50`; a missing export only skips the comparison.

## 4. R51: safety with history variables

History variables are compiled in only with `-DHIST` and are never part of a
conformance count: `voted[b*3+v]` is the set of acceptors that ever accepted
`(b, v)` (updated where the AcceptRequest handler accepts), `ch[v]` is set when
some `(b, v)` has two distinct acceptors. The quorum in the properties is the
fixed constant 2, independent of `MAJ`. The properties are assertions inside
the event `d_step`s (`CHK(n, ...)`; `-DPROPSEL=n` checks only number n):

| # | Property | Where it is asserted |
| --- | --- | --- |
| 1 | chosen agreement: not both `ch[v1]` and `ch[v2]` | after every accepted AcceptRequest |
| 2 | learned agreement: all non-nil `agreed[i]` equal | after every DecideRequest |
| 3 | validity: every accepted and every learned value is a non-nil initial value | on accept and on DecideRequest |
| 4 | decision stability: `agreed[i]` is nil or equals the delivered value | before the DecideRequest handler overwrites it |
| 5 | learning certificate: a node learns v only if `ch[v]` | on DecideRequest |
| 6 | broadcast certificate: when a proposer moves to decide with `(pN, pV)`, two acceptors have accepted `(pN, pV)` | at the advance that emits the DecideRequests |

| Run | Scenario | Properties | Result | States stored / transitions | Finished |
| --- | --- | --- | --- | --- | --- |
| r51_S0_all | S0 | 1-6 | **0 errors** | 883 / 2,843 | yes |
| r51_S1C_all | S1c | 1-6 | **0 errors** | 847 / 2,747 | yes |
| r51_S2A_all | S2a | 1-6 | **0 errors** | 152,462 / 796,737 | yes |
| r51_S3R_all (extra) | S3r | 1-6 | 0 errors | 1,154 / 3,062 | yes |
| r51_S1B_all (extra) | S1b | 1-6 | 0 errors | 2,791,349 / 16,894,452 | yes |
| r51_S2C_all (extra) | S2c | 1-6 | 0 errors | 5,594,377 / 34,367,825 | yes |

The history did not split any state in S0, S1c and S2a (same counts as R50);
it does in S3r, S1b and S2c. In S2a every statement of the model, hence every
assertion, was reached (pan reports only `-end-` as unreached). S1c starts with
the history of the S0 terminal state (`voted[(1,v1)] = {s1,s2,s3}`).

**The checks can fail.** Model variant `-DMAJ=1` (the proposer advances on one
positive reply; same change as the Go mutant K1) on S0, one property per run,
all violations counted (`pan -c0`):

| Run | Property | Violating transitions | States / transitions |
| --- | --- | ---: | --- |
| r51_S0_K1_p1 .. p4 | 1 chosen agreement, 2 learned agreement, 3 validity, 4 stability | 0 each | 7,927 / 36,218 |
| r51_S0_K1_p5 | 5 learning certificate | **1,011** | 7,927 / 36,218 |
| r51_S0_K1_p6 | 6 broadcast certificate | **87** | 7,927 / 36,218 |

The shortest violations (`-DREACH`, `pan -i`; pan refuses `-DBFS` for a model
with hidden variables) are in `out/r51_S0_K1_p6_shortest.trace.txt` and
`..._p5_shortest.trace.txt`:

- broadcast certificate, violated **in the 5th event**: timer s1; prepare
  s1->s1; promise s1->s1 (advance); accept-request s1->s1 (accepted);
  accept-response s1->s1 (advance to decide with only s1 having accepted
  `(1, v1)`). This is the path `k1_planned` of `verify/monitor`.
- learning certificate, violated in the 6th event: the same five events, then
  DecideRequest s1->s1.

The numbers 87 and 1,011 and the positions 5 and 6 are the ones the Go monitor
reports for K1 (`verify/monitor/RESULTS.md`, section 5). As there, only the two
certificate properties see the weakened threshold in a single-value scenario.

## 5. R52: liveness under stated assumptions (model only)

Scenario (`-DLIVE`): s1 has v1; no message to or from s3 is ever delivered (as
S3); the first event is s1's timer; afterwards s1's timer may fire at most
`RETRIES` more times, with `RETRIES` = 2 and 3 (the bound is part of the
state: `left[0]`). Property: `<> (agreed[0] != nil && agreed[1] != nil)`.

### Process structure and encoding of the assumptions

- Process `Net` contains only the deliveries.
- Process `Env` does the first timer and then loops over two alternatives:
  fire s1's timer (guard `left[0] > 0`), or an **idle step** (`tick = !tick`,
  always enabled: time passes and nothing happens). The idle step makes "the
  system simply stops delivering or retrying" an explicit behaviour instead of
  relying on SPIN's stutter rule, so no fairness is built in. (pan rejects a
  bare `skip` self-loop, hence the ghost bit `tick`.)

| Id | Assumption | Encoding |
| --- | --- | --- |
| D | weak fairness on message delivery | `pan -a -f`. SPIN's weak fairness is per process: a process that stays enabled must eventually move. `Env` is always enabled and can always idle, so for `Env` it is vacuous; for `Net` it says "if some deliverable message stays pending, a delivery happens". Only finitely many messages exist in a bounded run, so this is the same as "every deliverable message is eventually delivered". Cross-check: instead of `-f`, the LTL premise `[]<> quiet` (`-DPREM_A1`), same verdict in all 16 rows (`out/r52x_matrix_r2.md`). |
| T | the timer fires again when no message is pending and not both have learned | LTL premise `[]<> !(quiet && !done && left[0] > 0)` (`-DPREM_A2`): the run does not stay forever in a quiet, unfinished state while retries remain. `quiet` = no deliverable message pending. |
| Q | the timer is never premature (not in the task's list; needed, see below) | model flag `-DONLYQUIET`: timer guard `left[0] > 0 && quiet && !done` |
| W | when a majority has replied the advance successor is eventually taken | LTL premise `[]<> !((phase[0] is propose or accept) && succ[0] >= 2)` (`-DPREM_A3`): s1 does not stay forever in "majority reached, not advanced". |
| (W') | advance is always taken at once | model flag `-DNOWAIT`: the keep-waiting alternative is removed |

`quiet` is kept in a derived bit `busy`, recomputed at the end of every event,
because SPIN's LTL parser rejected the 24-slot expression; it is a function of
the pool and cannot split states.

A property that fails is rerun with the weaker goal
`<> (done || left[0] == 0)` to tell "stuck although retries remain" from "the
retry budget ran out". All counterexamples are lassos whose cycle is the idle
step only (checked: every trail's cycle contains a step of the model, none is a
stutter artefact of a depth bound). A counterexample is first searched with
depth bounds 24, 36, 52 to get a short trail; "holds" is only taken from a run
whose depth bound was not hit.

### Matrix (identical verdicts for 2 and 3 retries)

| D | T | Q | W | `<> (learned1 && learned2)` | Counterexample (2 retries; 3 retries in brackets) | `<> (done or retries exhausted)` |
| :-: | :-: | :-: | :-: | --- | --- | --- |
| - | any | any | any | **fails** (8 rows) | delivery starved: 9 events, then idle forever with 2 deliverable messages pending | fails |
| yes | - | - | - | **fails** | 5 events: timer; prepare s1->s2; promise s2->s1; prepare s1->s1; promise s1->s1 with the **keep-waiting** successor; then the timer never fires again (quiet, retries left 2 [3], s1 in propose with succ=2 resp=2) | fails |
| yes | - | - | yes | **fails** | 10 events, 2 timers: a premature second timer, the round cannot reach a majority, the timer never fires again (retries left 1 [2], succ=1 resp=2) | fails |
| yes | - | yes | - | **fails** | as row D | fails |
| yes | - | yes | yes | **holds** | | |
| yes | yes | - | - | **fails** | 19 [20] events, 3 [4] timers, keep-waiting chosen 3 [4] times: s1 waits with a majority in every round until the budget is gone | holds |
| yes | yes | - | yes | **fails** | 19 [20] events, 3 [4] timers: retries wasted by premature timers; the last round has succ=1 resp=2 and no retry is left | holds |
| yes | yes | yes | - | **fails** | as row D+T | holds |
| yes | yes | yes | yes | **holds** | | |

Per-row run names, states, transitions and depths: `out/r52_matrix_r2.md`,
`out/r52_matrix_r3.md`; readable trails: `out/<deciding run>.trace.txt`.
Deciding runs of the two "holds" rows: `r52_r2_DQW` 617 states, `r52_r2_DTQW`
925, `r52_r3_DQW` 1,321, `r52_r3_DTQW` 1,981 (states of the product with the
claim, weak-fairness copies included).

Waiting successor removed (`-DNOWAIT`, `pan -a -f`, no LTL premise):

| Run | Assumptions | Result |
| --- | --- | --- |
| r52_r2_DQ_nowait, r52_r3_DQ_nowait | D + Q, no waiting successor | **holds** (41 states each) |
| r52_r2_D_nowait, r52_r3_D_nowait | D, no waiting successor, timer at any time | fails (premature timers waste the budget) |

### What the matrix says

1. Without delivery fairness the property fails whatever else is assumed.
2. **Delivery fairness alone is not enough, because of the waiting successor**:
   the 5-event counterexample of row D ends with s1 holding two positive
   replies and waiting for a third that s3 will never send. The comparison
   D + Q (fails) against D + Q + NOWAIT (holds) isolates the cause: with timers
   that are never premature, delivery fairness suffices exactly when the
   waiting successor is removed.
3. With the three assumptions of the task (D, T, W) and a timer that may fire
   at any time, the property still **fails in the bounded model**, and only
   because the budget runs out (the weaker goal holds): a premature retry
   reuses the same proposal number (`N = n_p + 1` while s1's own `n_p` has not
   moved), s2 rejects it, and the last round is stuck at one positive reply.
   The combination that makes the property hold is **D + Q + W**.
4. T is not needed once W is assumed: with D and Q, a quiet unfinished state
   always has s1 waiting with a majority, and W as encoded forbids staying
   there, which can only be satisfied by another timer. So W, as a state
   premise, already implies the retry. A strong-fairness reading of W ("if the
   choice is offered infinitely often, advance is taken infinitely often")
   would be vacuous here because a bounded run offers the choice finitely often.
5. D + T fails by budget exhaustion with keep-waiting chosen in every round
   (3 times with 2 retries, 4 times with 3). That the counterexample grows with
   the bound is what one expects from a genuine non-progress cycle "timer, four
   deliveries, keep waiting" in a model with unbounded retries; that unbounded
   single-proposer model was **not run**.

The trails of rows D and D+T (2 retries) were also replayed on the real Go
handlers: 5 and 19 steps, every successor state equal to the model's, nobody
learned (`out/r52_r2_D_m24.go.txt`, `out/r52_r2_DT_m52.go.txt`).

## 6. R53: livelock between two proposers (model only)

Scenario (`-DLOCK`): v1, v2, nil; s1 and s2 may time out without bound; all
messages deliverable. Processes `Env` (the two timers) and `Net` (deliveries).

### Abstraction that makes the state space finite

- **Shift quotient (exact for what the handlers do).** After every event the
  same constant is subtracted from every ballot-valued field (`n_p`, `pN`,
  `pNaMax`, `n_a`, request `N`, reply `N_p`, reply `N_a`) and, per proposer,
  from its session id and the session ids of its pending messages, as far as
  possible. The handlers only compare ballots with `>` and `>=`, copy them and
  add 1, and only test session ids for equality. 0 keeps its meaning "never
  accepted" for `n_a`, `N_a_max` and reply `N_a` (those fields are shifted only
  when positive and stay positive), and every ballot that can still become an
  accepted ballot stays at least 1. A cycle of the quotient is an infinite run
  of the unshifted model in which ballots and session ids grow by a constant
  per iteration.
- **Caps (they only remove behaviour).** `BCAP`: a timer is disabled when the
  proposer's shifted `n_p` is already B; B = 3 and B = 4. `SCAP`: same for
  the shifted session id (3, 4). `POOLSZ` = 8 pending messages: a timer needs 3
  free slots, a delivery 2. Because the caps only disable transitions, a lasso
  found under them is a lasso without them; "no lasso found" under them is not
  a proof.
- `cc -DNOSTUTTER`: a state without successors (cap reached, or the depth bound
  of the search) is not extended by stuttering. Without it pan reported an
  "acceptance cycle" consisting of never-claim steps only at the depth bound
  (`attempts/r53_stutter_artefact_m70.log`).
- Ghost `ev` (kind of the last event) so that "the timer of s1 fired" can be
  written in LTL.

Claim checked: `!( []<> (s1 timer) && []<> (s2 timer) && [] !(anybody learned) )`;
an acceptance cycle of its negation is a lasso in which both proposers restart
forever and nobody learns.

Fairness variants, all of which only restrict the search:

- `-DMARKS` (**every message is eventually delivered**): at an s1 timer, if no
  marked message is pending, all pending messages are marked; the claim then
  requires such marking timers infinitely often. Every message that is ever
  pending is thus delivered within two marking epochs. This is stronger than
  SPIN's per-process `-f` on `Net`, which would only force some delivery.
- `-DNOWAIT` (**advance always taken at once**, the strongest form of W).
- `-DTREJ` (**a proposer restarts only after it has counted a negative reply in
  its current round**, or before its first round).
- `-DONLYQUIET` (**timers only when no message is pending**).

### Results

| Run | Variant | Result | States stored / transitions | Finished |
| --- | --- | --- | --- | --- |
| r53_b3_fair | B=3, MARKS + NOWAIT, `-a -m80` | **lasso A**: prefix 15 events, cycle 20 | 8,331,225 / 39,235,972 | yes, depth-bounded (not exhaustive) |
| r53_b3_fair_trej | B=3, MARKS + NOWAIT + TREJ, `-a -m80` | **lasso B**: prefix 19, cycle 20 | 2,006,987 / 13,074,583 | yes, depth-bounded |
| r53_b3_any | B=3, no fairness, waiting successor present, `-a -m80` | lasso: prefix 16, cycle 20 | 4,009,432 / 29,901,827 | yes, depth-bounded |
| r53_b4_fair | B=4, as r53_b3_fair | the same lasso A (trace files identical) | 15,903,693 / 71,898,146 | yes, depth-bounded |
| r53_b4_fair_trej | B=4, as r53_b3_fair_trej | lasso: prefix 16, cycle 20 | 4,535,740 / 31,685,222 | yes, depth-bounded |
| r53_b3_quiet, r53_b3_quiet_p12, r53_b4_quiet | ONLYQUIET, B=3 (pool 8 and 12) and B=4, `-a -m100000` | **no lasso, 0 errors**, exhaustive | 1,698 / 3,828 each, depth 28 | yes |
| r53_b3_p12_fair_trej_dnf | B=3, pool cap 12, MARKS + NOWAIT + TREJ, unbounded depth | none found before the limit | 27,242,678 stored | **did not finish** (pan reached `-DMEMLIM=4096`) |

**Lasso A** (`out/r53_b3_fair.trace.txt`; concrete, unshifted values; each
cycle adds 1 to all ballots and session ids). Marked `*` = an s1 timer that
starts a new marking epoch.

```
  1. TIMER s1 *: N=1, sid=1, V=v1; ProposeRequest to s1,s2,s3
  2. ProposeRequest(N=1) s1->s3: granted
  3. ProposeRequest(N=1) s1->s2: granted
  4. ProposeRequest(N=1) s1->s1: granted
  5. ProposeResponse(ok) s3->s1: counted (succ=1)
  6. ProposeResponse(ok) s2->s1: majority, ADVANCE; AcceptRequest(N=1,v1) to s1,s2,s3
  7. AcceptRequest(N=1,v1) s1->s3: accepted
  8. AcceptResponse(ok) s3->s1: counted (succ=1)
  9. AcceptRequest(N=1,v1) s1->s2: accepted
 10. ProposeResponse(ok) s1->s1: ignored (phase already accept)
 11. TIMER s1 *: N=2, sid=2, V=v1
 12. AcceptResponse(ok, sid=1) s2->s1: ignored (stale session)
 13. ProposeRequest(N=2, sid=2) s1->s3: granted
 14. ProposeResponse(ok, n_a=1, v_a=v1, sid=2) s3->s1: counted (succ=1)
 15. TIMER s2: N=2, sid=1, V=v2          (same proposal number as s1)
---- START OF CYCLE ----
 16. ProposeRequest(N=2, sid=2) s1->s2: granted
 17. ProposeRequest(N=2, sid=1) s2->s3: rejected
 18. ProposeResponse(REJECT) s3->s2: counted (succ=0, resp=1)
 19. ProposeRequest(N=2, sid=1) s2->s2: rejected
 20. ProposeResponse(REJECT) s2->s2: counted (succ=0, resp=2)
 21. ProposeResponse(ok, n_a=1, v_a=v1, sid=2) s2->s1: majority, ADVANCE; AcceptRequest(N=2,v1) to s1,s2,s3
 22. AcceptRequest(N=2,v1) s1->s3: accepted
 23. AcceptResponse(ok, sid=2) s3->s1: counted (succ=1)
 24. AcceptRequest(N=2,v1) s1->s2: accepted
 25. ProposeRequest(N=2, sid=1) s2->s1: granted
 26. AcceptRequest(N=1,v1, sid=1) s1->s1: rejected (stale)
 27. ProposeRequest(N=2, sid=2) s1->s1: rejected
 28. AcceptResponse(REJECT, sid=1) s1->s1: ignored (stale session)
 29. ProposeResponse(ok, sid=1) s1->s2: counted (succ=1, resp=3)
 30. ProposeResponse(REJECT, sid=2) s1->s1: ignored (phase already accept)
 31. TIMER s1 *: N=3, sid=3, V=v1
 32. AcceptResponse(ok, sid=2) s2->s1: ignored (stale session)
 33. ProposeRequest(N=3, sid=3) s1->s3: granted
 34. ProposeResponse(ok, n_a=2, v_a=v1, sid=3) s3->s1: counted (succ=1)
 35. TIMER s2: N=3, sid=2, V=v2
---- END OF CYCLE: same state as at START, shifted by ballots +1, session ids +1 ----
```

In every cycle s3 and s2 accept `(N, v1)`, so v1 is accepted by a majority each
time, but s1 restarts before the second AcceptResponse arrives and never sends
a DecideRequest; s2 restarts with a number equal to s1's and is rejected.

**Lasso B** (`out/r53_b3_fair_trej.trace.txt`, 39 events, cycle = events 20 to
39) is the duel in which a proposer restarts only after a rejection it has
counted: in each cycle s1 gets promises from s3 and s1 and advances, s3 accepts
`(N, v1)`, s2 times out and takes the next number, s2 rejects s1's
AcceptRequest, s1 counts that rejection and times out with the same number as
s2 (again equal proposal numbers), s2's prepares are rejected by s1 and s3.
Here too two acceptors (s3, then s1) accept `(N, v1)` in every cycle and nobody
ever learns.

### Which assumptions the livelock survives

- survives **delivery fairness in the strong per-message form** (MARKS), hence
  also weak fairness on delivery;
- survives **"advance is always taken"** (NOWAIT), hence also the weaker W;
- survives T (the timer fires again when the network is quiet): the network is
  never quiet on the cycle, so T is vacuously true;
- lasso B additionally survives "restart only after a counted rejection";
- does **not** survive "timers only when no message is pending": exhaustively
  no lasso (1,698 states). The count is the same for B = 3 and 4 and for pool
  caps 8 and 12, which indicates that the caps do not bind in that variant; the
  search is small because the claim stops at the first learned node, and with
  quiet-only timers the first round always completes.

No lasso in which nothing is ever accepted (the textbook duel) was searched
for; not run.

**Check against the code.** Lassos A and B were unrolled (prefix plus three
iterations of the cycle, 75 and 79 steps) into fixtures in the format of
`tests/scenarios.txt` and replayed on the real Go handlers with
`tests/go_oracle_test.go`: all steps accepted, the successor state of the
handling node equals the model's concrete state at every step, and no
`agreedValue` is ever set (`out/r53_b3_fair.go.txt`,
`out/r53_b3_fair_trej.go.txt`, fixtures next to them). This checks these two
paths for three iterations; it does not check the quotient in general.

## 7. Abstractions, and where the model might differ from the code

1. Exactly three nodes; addresses are indices 0, 1, 2. `peers`, `me` and the
   timer object are constants. The majority is the constant 2 (`MAJ`), not
   `len(Responses)/2 + 1` computed at run time.
2. Values are the codes nil / v1 / v2; Go's `interface{}` values are only ever
   copied and compared for equality in the code paths modelled.
3. `InitialValue` is a per-scenario constant; `SendCommand` (which changes it)
   is not modelled. A timer at a node with nil initial value is not an event.
4. Integers are bytes and message fields are 4 bits wide: ballots and session
   ids must stay below 16 (asserted at every timer, never violated in any run).
   Go's `int` is unbounded.
5. The network is a multiset in a sorted array of fixed size (`POOLSZ` 8, 12 or
   24, overflow asserted and never hit outside the LOCK caps). Go keeps an
   ordered slice; the order is irrelevant for the set of successors but matters
   for `RandomNextState`, which is not modelled.
6. Message identity is all fields including `N_p` of replies, as in the
   reference key. The code's own `Equals`/`Hash` (which ignore some fields) and
   `State.Equals`/`Hash`, `Depth`, `Prev`, `Event` are not modelled.
7. Scheduler: only "deliver once" and "timer". No drop, duplicate, partition
   (`blockLists`), unknown destination, or `DecideResponse`. The isolation of
   s3 is a guard that leaves the messages pending, as in SCENARIOS.md; the real
   `State` would delete a partitioned message.
8. The handler works in place inside one `d_step`; Go copies the node and
   returns successors. The outbox order (s1, s2, s3) was compared with the Go
   exports through the printed lines, but is not part of the state.
9. Timer budgets (`left`) are scenario bookkeeping, as in the Go searches.
10. R51 only: history variables `voted`, `ch`; ballots up to `BMAX` = 5
    (asserted).
11. R52 only: explicit idle step with ghost `tick`; derived bit `busy`;
    bounded retries (2, 3); the assumptions are encoded as described in
    section 5, in particular W as a state premise; undeliverable messages to s3
    stay in the pool.
12. R53 only: shift quotient, caps B / session / pool, ghost `ev`, mark bit on
    messages, `-DNOSTUTTER`, depth-bounded searches for the lassos.

Where the model could still differ from the code although section 3 matches:
handler behaviour that is not reachable in the seven conformance scenarios
(more than two timers of one node, more than one timer per node with two
proposers, ballots above 3, the R52 runs with 3 retries, the R53 runs) uses the
same model text but was compared with Go only on the four replayed paths; the
comparison depends on Go exports produced by another task; and any property of
the Go scheduler outside "deliver once / timer" is outside the model.

## 8. Did not finish, not run

Did not finish:

- `r53_b3_p12_fair_trej_dnf` (B = 3 with pool cap 12, unbounded depth): pan
  reached `-DMEMLIM=4096` after 27,242,678 stored states and 54 s without
  finding a cycle; wrapper peak RSS 4.41 GB, below the 6 GB cap. Not retried
  with a larger limit. The lassos were then found with pool cap 8 and a depth
  bound.
- An earlier formulation of the same search (pool cap 12, marking as a separate
  nondeterministic step, `-m150`) also reached the memory limit at 28,440,037
  states (`attempts/r53_first_attempt_m150_memlim.log`). That model text no
  longer exists, so this attempt is not reproducible from the final sources.

Depth-bounded, therefore not exhaustive: the five R53 runs that found lassos
(`-m80`) and the R52 runs named `_m24`, `_m36`, `_m52` (used only to find short
counterexamples; every "holds" comes from a run that did not hit its bound).

Not run:

- R52 with unbounded retries; R52 with any bound other than 2 and 3.
- R53: an exhaustive search of the capped quotient with timers at any time; a
  lasso in which no acceptor ever accepts; any cap other than B = 3, 4.
- R51 on scenarios with drops or duplicates (S1a, S3d), and on S2b.
- Conformance on S1a, S3d (drop / duplicate are not modelled) and S2b.
- The C translations (`c0/`, `c1/`) are not touched by this task.
- Replay of the K1 counterexample on the Go mutant (done by `verify/monitor`,
  not repeated here).

## 9. One row per verifier run

Generated by `tools/summary.py` from `out/*.log` (also in `out/summary.md`).
The model flags give the scenario and variant; `-a` = acceptance cycles of the
`ltl` claim, `-f` = weak fairness, `-mN` = depth bound, `-c0` = count all
errors, `-i` = iterative shortening. "errors" is pan's count (assertion
violations, or 1 for an acceptance cycle). In the R52 rows, `_exh` = goal
"done or retries exhausted", `r52x` = cross-check with D as an LTL premise,
letters D/T/Q/W as in section 5.

| Run | model flags (`spin -o2 -a ...`) | cc flags (plus `-O2 -w -DMEMLIM=4096 -DNOREDUCE`) | pan args | errors | states stored | transitions | depth reached | pan time (s) | pan memory (MB) | wrapper wall / peak RSS | finished |
| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | --- | --- |
| r50_S0 | `-DS0` | `-DSAFETY` | `-m10000` | 0 | 883 | 2843 | 16 | 0.01 | 128.653 | 0.2s / 0.00GB | yes |
| r50_S0_K1 | `-DS0 -DMAJ=1` | `-DSAFETY` | `-m10000` | 0 | 7927 | 36218 | 16 | 0.01 | 129.337 | 0.2s / 0.00GB | yes |
| r50_S0_dump | `-DS0 -DDUMP` | `-DSAFETY -DPRINTF` | `-m10000` | 0 | 883 | 2843 | 16 | 0.02 | 128.653 | 0.2s / 0.00GB | yes |
| r50_S0_spin_default | `-DS0 (spin without -o2)` | `-DSAFETY` | `-m10000` | 0 | 883 | 2843 | 16 | 0.01 | 128.653 | 0.2s / 0.00GB | yes |
| r50_S1B | `-DS1B` | `-DSAFETY` | `-m10000` | 0 | 2305022 | 14283574 | 32 | 2.97 | 374.845 | 3.2s / 0.39GB | yes |
| r50_S1B_local | `-DS1B` | `-DSAFETY -DPRINTF` | `-m10000` | 0 | 2305022 | 14283574 | 32 | 38.5 | 374.845 | 38.6s / 0.40GB | yes |
| r50_S1C | `-DS1C` | `-DSAFETY` | `-m10000` | 0 | 847 | 2747 | 16 | 0 | 128.653 | 0.2s / 0.00GB | yes |
| r50_S1C_dump | `-DS1C -DDUMP` | `-DSAFETY -DPRINTF` | `-m10000` | 0 | 847 | 2747 | 16 | 0.02 | 128.653 | 0.2s / 0.00GB | yes |
| r50_S2A | `-DS2A` | `-DSAFETY` | `-m10000` | 0 | 152462 | 796737 | 23 | 0.16 | 144.864 | 0.5s / 0.00GB | yes |
| r50_S2A_local | `-DS2A` | `-DSAFETY -DPRINTF` | `-m10000` | 0 | 152462 | 796737 | 23 | 2.17 | 144.864 | 2.3s / 0.14GB | yes |
| r50_S2C | `-DS2C` | `-DSAFETY` | `-m10000` | 0 | 5149125 | 31935105 | 32 | 6.41 | 678.751 | 6.5s / 0.72GB | yes |
| r50_S2C_local | `-DS2C` | `-DSAFETY -DPRINTF` | `-m10000` | 0 | 5149125 | 31935105 | 32 | 88 | 678.751 | 88.2s / 0.73GB | yes |
| r50_S3 | `-DS3` | `-DSAFETY` | `-m10000` | 0 | 23 | 34 | 11 | 0 | 128.653 | 0.2s / 0.00GB | yes |
| r50_S3R | `-DS3R` | `-DSAFETY` | `-m10000` | 0 | 1114 | 2990 | 22 | 0 | 128.751 | 0.2s / 0.00GB | yes |
| r50_S3R_local | `-DS3R` | `-DSAFETY -DPRINTF` | `-m10000` | 0 | 1114 | 2990 | 22 | 0 | 128.751 | 0.2s / 0.00GB | yes |
| r50_S3_dump | `-DS3 -DDUMP` | `-DSAFETY -DPRINTF` | `-m10000` | 0 | 23 | 34 | 11 | 0 | 128.653 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p1 | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=1` | `-DSAFETY` | `-m10000 -c0` | 0 | 7927 | 36218 | 16 | 0 | 129.434 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p2 | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=2` | `-DSAFETY` | `-m10000 -c0` | 0 | 7927 | 36218 | 16 | 0.01 | 129.434 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p3 | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=3` | `-DSAFETY` | `-m10000 -c0` | 0 | 7927 | 36218 | 16 | 0.01 | 129.434 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p4 | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=4` | `-DSAFETY` | `-m10000 -c0` | 0 | 7927 | 36218 | 16 | 0.01 | 129.434 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p5 | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=5` | `-DSAFETY` | `-m10000 -c0` | 1011 | 7927 | 36218 | 16 | 0.01 | 129.434 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p5_shortest | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=5` | `-DSAFETY -DREACH` | `-i -m10000` | 27 | 99 | 509 | 5 | 0 | 128.653 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p6 | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=6` | `-DSAFETY` | `-m10000 -c0` | 87 | 7927 | 36218 | 16 | 0.01 | 129.434 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p6_shortest | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=6` | `-DSAFETY -DREACH` | `-i -m10000` | 9 | 36 | 161 | 4 | 0 | 128.653 | 0.2s / 0.00GB | yes |
| r51_S0_all | `-DS0 -DHIST` | `-DSAFETY` | `-m10000` | 0 | 883 | 2843 | 16 | 0 | 128.653 | 0.2s / 0.00GB | yes |
| r51_S1B_all | `-DS1B -DHIST` | `-DSAFETY` | `-m10000` | 0 | 2791349 | 16894452 | 32 | 4.07 | 491.153 | 4.3s / 0.52GB | yes |
| r51_S1C_all | `-DS1C -DHIST` | `-DSAFETY` | `-m10000` | 0 | 847 | 2747 | 16 | 0 | 128.653 | 0.2s / 0.00GB | yes |
| r51_S2A_all | `-DS2A -DHIST` | `-DSAFETY` | `-m10000` | 0 | 152462 | 796737 | 23 | 0.17 | 147.306 | 0.5s / 0.15GB | yes |
| r51_S2C_all | `-DS2C -DHIST` | `-DSAFETY` | `-m10000` | 0 | 5594377 | 34367825 | 32 | 8.64 | 855.216 | 8.8s / 0.91GB | yes |
| r51_S3R_all | `-DS3R -DHIST` | `-DSAFETY` | `-m10000` | 0 | 1154 | 3062 | 22 | 0 | 128.849 | 0.2s / 0.00GB | yes |
| r52_r2_DQW | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m100000` | 0 | 617 | 16231 | 67 | 0.01 | 133.941 | 0.2s / 0.00GB | yes |
| r52_r2_DQW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m24` | 0 | 139 | 3178 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DQW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m36` | 0 | 331 | 7708 | 35 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DQW_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m52` | 0 | 579 | 14531 | 51 | 0.01 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DQ_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m24` | 1 | 59 | 677 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DQ_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET` | `` | `-a -f -m24` | 1 | 59 | 684 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DQ_nowait | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DNOWAIT` | `` | `-a -f -m100000` | 0 | 41 | 588 | 27 | 0 | 133.634 | 0.2s / 0.00GB | yes |
| r52_r2_DTQW | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m100000` | 0 | 925 | 33552 | 71 | 0.02 | 133.941 | 0.2s / 0.00GB | yes |
| r52_r2_DTQW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m24` | 0 | 209 | 6049 | 23 | 0.01 | 128.503 | 0.6s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTQW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m36` | 0 | 496 | 15236 | 35 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTQW_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m52` | 0 | 868 | 29705 | 51 | 0.01 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTQ_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 139 | 3022 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTQ_exh_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m36` | 0 | 247 | 5969 | 35 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTQ_exh_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m52` | 0 | 273 | 6924 | 49 | 0 | 128.503 | 0.2s / 0.00GB | yes |
| r52_r2_DTQ_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET` | `` | `-a -f -m24` | 0 | 139 | 3035 | 23 | 0.01 | 128.503 | 0.3s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTQ_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET` | `` | `-a -f -m36` | 0 | 331 | 7638 | 35 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTQ_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET` | `` | `-a -f -m52` | 1 | 195 | 3775 | 51 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTW_exh | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m100000` | 0 | 12175 | 441644 | 55 | 0.15 | 135.797 | 0.2s / 0.00GB | yes |
| r52_r2_DTW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 5154 | 154240 | 23 | 0.05 | 129.284 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTW_exh_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m36` | 0 | 11221 | 377580 | 35 | 0.12 | 130.358 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTW_exh_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m52` | 0 | 12175 | 441639 | 51 | 0.15 | 130.456 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3` | `` | `-a -f -m24` | 0 | 40495 | 1974767 | 23 | 0.52 | 135.241 | 0.7s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3` | `` | `-a -f -m36` | 0 | 219033 | 12586787 | 35 | 3.65 | 165.319 | 3.9s / 0.17GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTW_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3` | `` | `-a -f -m52` | 1 | 24308 | 1165823 | 51 | 0.35 | 132.507 | 0.5s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DT_exh | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m100000` | 0 | 8215 | 219814 | 51 | 0.08 | 135.211 | 0.2s / 0.00GB | yes |
| r52_r2_DT_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 3451 | 78306 | 23 | 0.03 | 128.991 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DT_exh_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m36` | 0 | 7565 | 190364 | 35 | 0.06 | 129.772 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DT_exh_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m52` | 0 | 8215 | 219814 | 51 | 0.08 | 129.870 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DT_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2` | `` | `-a -f -m24` | 0 | 26997 | 1003377 | 23 | 0.28 | 132.995 | 0.5s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DT_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2` | `` | `-a -f -m36` | 0 | 146025 | 6429132 | 35 | 2 | 153.014 | 2.0s / 0.15GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DT_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2` | `` | `-a -f -m52` | 1 | 16173 | 587576 | 51 | 0.19 | 131.139 | 0.4s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 3397 | 80216 | 23 | 0.02 | 128.991 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DW_exh_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m36` | 1 | 3640 | 87579 | 35 | 0.03 | 129.089 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A3` | `` | `-a -f -m24` | 0 | 26785 | 1034593 | 23 | 0.27 | 132.995 | 0.4s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A3` | `` | `-a -f -m36` | 1 | 46315 | 1864548 | 35 | 0.53 | 136.218 | 0.7s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_D_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DGOAL_EXH` | `` | `-a -f -m24` | 1 | 400 | 4890 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_D_m24 | `-DLIVE -DDUMP -DRETRIES=2` | `` | `-a -f -m24` | 1 | 1052 | 19548 | 23 | 0 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_D_nowait | `-DLIVE -DDUMP -DRETRIES=2 -DNOWAIT` | `` | `-a -f -m100000` | 1 | 9061 | 191993 | 67 | 0.06 | 135.099 | 0.2s / 0.00GB | yes |
| r52_r2_QW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 19 | 41 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_QW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 1 | 19 | 41 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_Q_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -m24` | 1 | 16 | 35 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_Q_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET` | `` | `-a -m24` | 1 | 16 | 35 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_TQW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 16 | 53 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_TQW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 1 | 16 | 53 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_TQ_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -m24` | 1 | 16 | 45 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_TQ_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET` | `` | `-a -m24` | 1 | 16 | 45 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_TW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 23 | 253 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_TW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3` | `` | `-a -m24` | 1 | 23 | 295 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_T_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DGOAL_EXH` | `` | `-a -m24` | 1 | 23 | 185 | 23 | 0.01 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_T_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2` | `` | `-a -m24` | 1 | 23 | 213 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_W_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 32 | 184 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_W_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A3` | `` | `-a -m24` | 1 | 32 | 213 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_none_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DGOAL_EXH` | `` | `-a -m24` | 1 | 23 | 119 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_none_m24 | `-DLIVE -DDUMP -DRETRIES=2` | `` | `-a -m24` | 1 | 23 | 134 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DQW | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m100000` | 0 | 1321 | 34807 | 85 | 0.02 | 134.039 | 0.2s / 0.00GB | yes |
| r52_r3_DQW_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m24` | 0 | 139 | 3178 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DQW_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m36` | 0 | 338 | 7802 | 35 | 0.01 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DQW_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m52` | 0 | 812 | 19607 | 51 | 0 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DQ_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m24` | 1 | 59 | 684 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DQ_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET` | `` | `-a -f -m24` | 1 | 59 | 684 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DQ_nowait | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DNOWAIT` | `` | `-a -f -m100000` | 0 | 41 | 588 | 27 | 0 | 133.634 | 0.2s / 0.00GB | yes |
| r52_r3_DTQW | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m100000` | 0 | 1981 | 72144 | 89 | 0.03 | 134.136 | 0.2s / 0.00GB | yes |
| r52_r3_DTQW_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m24` | 0 | 209 | 6049 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQW_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m36` | 0 | 507 | 15407 | 35 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQW_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m52` | 0 | 1219 | 39632 | 51 | 0.01 | 128.698 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQ_exh | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m100000` | 0 | 633 | 16276 | 67 | 0.01 | 133.941 | 0.2s / 0.00GB | yes |
| r52_r3_DTQ_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 139 | 3035 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQ_exh_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m36` | 0 | 333 | 7639 | 35 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQ_exh_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m52` | 0 | 593 | 14554 | 51 | 0.01 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQ_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET` | `` | `-a -f -m24` | 0 | 139 | 3035 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQ_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET` | `` | `-a -f -m36` | 0 | 338 | 7719 | 35 | 0.01 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQ_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET` | `` | `-a -f -m52` | 1 | 691 | 15584 | 51 | 0.01 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTW_exh | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m100000` | 0 | 788313 | 36743320 | 75 | 12 | 266.265 | 12.1s / 0.28GB | yes |
| r52_r3_DTW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 63468 | 2287647 | 23 | 0.59 | 139.147 | 0.9s / 0.14GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTW_exh_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m36` | 0 | 381704 | 14785451 | 35 | 4.28 | 192.663 | 4.5s / 0.20GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTW_exh_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m52` | 0 | 765640 | 34531762 | 51 | 11.1 | 257.116 | 11.2s / 0.27GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTW_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3` | `` | `-a -f -m24` | 0 | 255094 | 15026345 | 23 | 3.38 | 171.374 | 3.6s / 0.17GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTW_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3` | `` | `-a -f -m36` | 0 | 4639923 | 3.0115748e+08 | 35 | 80 | 908.386 | 80.1s / 0.98GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTW_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3` | `` | `-a -f -m52` | 1 | 8672223 | 6.2427644e+08 | 51 | 175 | 2082.104 | 175.6s / 2.21GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DT_exh | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m100000` | 0 | 533433 | 18421346 | 71 | 6.29 | 223.492 | 6.3s / 0.23GB | yes |
| r52_r3_DT_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 42410 | 1161915 | 23 | 0.31 | 135.632 | 0.5s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DT_exh_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m36` | 0 | 256919 | 7556808 | 35 | 2.3 | 171.667 | 2.5s / 0.17GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DT_exh_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m52` | 0 | 517927 | 17412098 | 51 | 5.79 | 215.514 | 5.9s / 0.22GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DT_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2` | `` | `-a -f -m24` | 0 | 170063 | 7400860 | 23 | 1.77 | 157.018 | 1.8s / 0.16GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DT_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2` | `` | `-a -f -m36` | 0 | 3093285 | 1.5376778e+08 | 35 | 42.2 | 648.425 | 42.3s / 0.70GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DT_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2` | `` | `-a -f -m52` | 1 | 5783074 | 3.1964412e+08 | 51 | 92.9 | 1100.475 | 93.1s / 1.19GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 41729 | 1197469 | 23 | 0.32 | 135.436 | 0.5s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DW_exh_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m36` | 1 | 76663 | 2190357 | 35 | 0.65 | 141.296 | 0.9s / 0.14GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DW_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A3` | `` | `-a -f -m24` | 0 | 167766 | 7425318 | 23 | 1.73 | 156.628 | 1.8s / 0.16GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DW_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A3` | `` | `-a -f -m36` | 1 | 541814 | 24662927 | 35 | 6.22 | 219.518 | 6.3s / 0.23GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_D_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DGOAL_EXH` | `` | `-a -f -m24` | 1 | 1330 | 21913 | 23 | 0 | 128.698 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_D_m24 | `-DLIVE -DDUMP -DRETRIES=3` | `` | `-a -f -m24` | 1 | 1872 | 42799 | 23 | 0.01 | 128.796 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_D_nowait | `-DLIVE -DDUMP -DRETRIES=3 -DNOWAIT` | `` | `-a -f -m100000` | 1 | 527012 | 13793115 | 87 | 4.11 | 222.208 | 4.3s / 0.23GB | yes |
| r52_r3_QW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 19 | 41 | 23 | 0.01 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_QW_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 1 | 19 | 41 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_Q_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DGOAL_EXH` | `` | `-a -m24` | 1 | 16 | 35 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_Q_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET` | `` | `-a -m24` | 1 | 16 | 35 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_TQW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 16 | 53 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_TQW_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 1 | 16 | 53 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_TQ_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -m24` | 1 | 16 | 45 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_TQ_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET` | `` | `-a -m24` | 1 | 16 | 45 | 23 | 0.01 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_TW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 23 | 301 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_TW_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3` | `` | `-a -m24` | 1 | 23 | 301 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_T_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DGOAL_EXH` | `` | `-a -m24` | 1 | 23 | 217 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_T_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2` | `` | `-a -m24` | 1 | 23 | 217 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_W_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 32 | 217 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_W_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A3` | `` | `-a -m24` | 1 | 32 | 217 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_none_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 23 | 136 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_none_m24 | `-DLIVE -DDUMP -DRETRIES=3` | `` | `-a -m24` | 1 | 23 | 136 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DQW | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DONLYQUIET -DPREM_A3` | `` | `-a -m100000` | 0 | 658 | 4727 | 61 | 0 | 133.941 | 0.2s / 0.00GB | yes |
| r52x_r2_DQW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 0 | 151 | 1169 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DQW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DONLYQUIET -DPREM_A3` | `` | `-a -m36` | 0 | 350 | 2675 | 35 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DQW_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DONLYQUIET -DPREM_A3` | `` | `-a -m52` | 0 | 618 | 4511 | 51 | 0 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DQ_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DONLYQUIET` | `` | `-a -m24` | 1 | 22 | 56 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTQW | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -m100000` | 0 | 1233 | 9126 | 64 | 0.01 | 134.039 | 0.2s / 0.00GB | yes |
| r52x_r2_DTQW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 0 | 266 | 1911 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTQW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -m36` | 0 | 596 | 4423 | 35 | 0 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTQW_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -m52` | 0 | 1124 | 8395 | 51 | 0.01 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTQ_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DONLYQUIET` | `` | `-a -m24` | 0 | 150 | 824 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTQ_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DONLYQUIET` | `` | `-a -m36` | 0 | 349 | 2352 | 35 | 0.01 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTQ_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DONLYQUIET` | `` | `-a -m52` | 1 | 146 | 651 | 51 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DPREM_A3` | `` | `-a -m24` | 0 | 53993 | 763087 | 23 | 0.22 | 137.487 | 0.5s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DPREM_A3` | `` | `-a -m36` | 0 | 292046 | 3893961 | 35 | 1.29 | 177.526 | 1.4s / 0.17GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTW_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DPREM_A3` | `` | `-a -m52` | 1 | 8368 | 32454 | 51 | 0.01 | 129.870 | 0.3s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DT_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2` | `` | `-a -m24` | 0 | 27011 | 228237 | 23 | 0.07 | 132.995 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DT_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2` | `` | `-a -m36` | 0 | 146085 | 1177009 | 35 | 0.39 | 153.014 | 0.5s / 0.14GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DT_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2` | `` | `-a -m52` | 1 | 8144 | 31124 | 51 | 0.01 | 129.870 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A3` | `` | `-a -m24` | 0 | 27012 | 447907 | 23 | 0.14 | 132.995 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A3` | `` | `-a -m36` | 1 | 25088 | 155127 | 35 | 0.05 | 132.702 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_D_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1` | `` | `-a -m24` | 1 | 30 | 121 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_QW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 1 | 19 | 41 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_Q_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET` | `` | `-a -m24` | 1 | 16 | 35 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_TQW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 1 | 16 | 53 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_TQ_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET` | `` | `-a -m24` | 1 | 16 | 45 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_TW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3` | `` | `-a -m24` | 1 | 23 | 295 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_T_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2` | `` | `-a -m24` | 1 | 23 | 213 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_W_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A3` | `` | `-a -m24` | 1 | 32 | 213 | 23 | 0.01 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_none_m24 | `-DLIVE -DDUMP -DRETRIES=2` | `` | `-a -m24` | 1 | 23 | 134 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r53_b3_any | `-DLOCK -DBCAP=3 -DSCAP=3 -DPOOLSZ=8` | `-DNOSTUTTER` | `-a -m80` | 1 | 4009432 | 29901827 | 79 | 7.41 | 556.613 | 7.7s / 0.60GB | yes (depth-bounded search, not exhaustive) |
| r53_b3_fair | `-DLOCK -DBCAP=3 -DSCAP=3 -DPOOLSZ=8 -DMARKS -DNOWAIT` | `-DNOSTUTTER` | `-a -m80` | 1 | 8331225 | 39235972 | 79 | 10.4 | 1018.332 | 10.6s / 1.10GB | yes (depth-bounded search, not exhaustive) |
| r53_b3_fair_trej | `-DLOCK -DBCAP=3 -DSCAP=3 -DPOOLSZ=8 -DMARKS -DNOWAIT -DTREJ` | `-DNOSTUTTER` | `-a -m80` | 1 | 2006987 | 13074583 | 79 | 3.47 | 342.551 | 3.6s / 0.35GB | yes (depth-bounded search, not exhaustive) |
| r53_b3_p12_fair_trej_dnf | `-DLOCK -DBCAP=3 -DSCAP=3 -DMARKS -DNOWAIT -DTREJ` | `-DNOSTUTTER -DCOLLAPSE` | `-a -m100000` | 0 | 27242678 | 74235506 | 186 | 54.4 | 4095.927 | 54.6s / 4.41GB | NO: did not finish (pan reached -DMEMLIM=4096) |
| r53_b3_quiet | `-DLOCK -DBCAP=3 -DSCAP=3 -DPOOLSZ=8 -DONLYQUIET` | `-DNOSTUTTER` | `-a -m100000` | 0 | 1698 | 3828 | 28 | 0 | 133.731 | 0.2s / 0.00GB | yes |
| r53_b3_quiet_p12 | `-DLOCK -DBCAP=3 -DSCAP=3 -DPOOLSZ=12 -DONLYQUIET` | `-DNOSTUTTER` | `-a -m100000` | 0 | 1698 | 3828 | 28 | 0.01 | 134.029 | 0.2s / 0.00GB | yes |
| r53_b4_fair | `-DLOCK -DBCAP=4 -DSCAP=4 -DPOOLSZ=8 -DMARKS -DNOWAIT` | `-DNOSTUTTER` | `-a -m80` | 1 | 15903693 | 71898146 | 79 | 19.5 | 1827.414 | 19.7s / 1.98GB | yes (depth-bounded search, not exhaustive) |
| r53_b4_fair_trej | `-DLOCK -DBCAP=4 -DSCAP=4 -DPOOLSZ=8 -DMARKS -DNOWAIT -DTREJ` | `-DNOSTUTTER` | `-a -m80` | 1 | 4535740 | 31685222 | 79 | 8.4 | 612.766 | 8.6s / 0.65GB | yes (depth-bounded search, not exhaustive) |
| r53_b4_quiet | `-DLOCK -DBCAP=4 -DSCAP=4 -DPOOLSZ=8 -DONLYQUIET` | `-DNOSTUTTER` | `-a -m100000` | 0 | 1698 | 3828 | 28 | 0 | 133.731 | 0.2s / 0.00GB | yes |

## 10. Files

| File | Purpose |
| --- | --- |
| `paxos.pml` | the model, all scenarios and variants selected by cpp flags (listed in its header) |
| `run.sh` | reproduces every run from the repository root through the capped wrapper |
| `tools/one.sh` | one run: generate, compile with `-DMEMLIM=4096`, execute capped, log |
| `tools/conformance.py` | independent count from printed states; comparison with the Go exports |
| `tools/live_matrix.py` | R52 assumption matrix and classification of counterexamples |
| `tools/r53.sh` | R53 runs |
| `tools/replay.sh`, `tools/pretty.py` | trail replay (`spin -t`) and readable event lists, fixture export |
| `tools/go_replay.sh`, `tools/go_replay_check.py` | replay of a model trail on the Go handlers and state comparison |
| `tools/summary.py` | per-run table |
| `out/` | logs (`NAME.log`), trails, replays (`NAME.trace.txt`), conformance reports (`*.conf.txt`), matrices (`r52*_matrix_*.md`), `env.txt`, `run_stdout.txt`, `summary.md` |
| `attempts/` | logs of two superseded attempts and of the stutter artefact (not reproduced by `run.sh`) |
| `build/` | generated verifiers (ignored by git, recreated by `run.sh`) |
