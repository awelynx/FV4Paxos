# verify/monitor: independent safety monitor on the baseline scenarios (R03, R04-K1, R05, R08, R12)

Explicit-state search over the real Go handlers of `go_original/pkg/paxos`, with
an independent monitor attached as history variables, on every scenario of
`verify/SCENARIOS.md`.

**Scope.** Every result below holds only inside the ten closed scenarios listed
in section 3 (3 nodes, at most two proposers and two values, bounded timers,
at most one duplicate and one drop, and only in S1a / S3d). Nothing here is a
statement about Paxos or about this code in general. "No alarm" means: no alarm
on any edge of that closed graph.

Everything in sections 3 to 9 was measured. What was not run is in section 11.

## 1. How to reproduce

From the repository root:

```sh
sh verify/monitor/run.sh              # self-test, S3 S3d S1c S0 S3r S1a S2a, K1 calibration and replay
sh verify/monitor/run.sh only-large   # S2b, S1b, S2c: lean, one at a time, each through run_capped.py
sh verify/monitor/run.sh only-large S2c   # one large scenario only
```

| Item | Value |
| --- | --- |
| Go | `go version go1.25.1 darwin/arm64` |
| Commit | `06596fb9cdf0b0f6ec3e90125321fb6956b7719b`, branch `yuxuan/part-c-verify` |
| Working tree | `verify/` is untracked; `git status --porcelain -- go_original c0 c1 fuzzing tests results` is empty before and after every run |
| Run date | 2026-11-26 (UTC), see `out/env_*.txt` |
| `go_original/pkg/paxos/server.go` | sha256 `93ff4b5aa0c992d9d1480e1c929b7becc8e06ac01d57feee526d3c8331d17e8c` |
| `monitor/monitor.go` | sha256 `e7f99d34c03331c8edc5f4965c04012a1146178314f9f9aa0880cc6c67cbf142` |
| `search_driver.go` | sha256 `36ab2734be0d68c450adc32b0a7f4af3a0fac20c4d0c445dbb9f33f14bed083c` |
| `monitor_selftest.go` | sha256 `cb36b6cc8f22140d119948e106bcf0e08aa7f76f81311a0e2910a2c09924b83e` |
| `mutants/server_k1.go` | sha256 `4e82789949ebb5478540b8b7501cb5ee562c3b4a107f41452d88722711ab7de7` |

All logs in `out/` were produced by exactly these source files.

Commands issued by `run.sh` (`$R` = repo root, `$O` = `$R/verify/monitor/out`, all with `cd go_original`):

```sh
# self-test and the stale-AcceptRequest test
go test -vet=off -overlay $O/overlay_clean.json ./pkg/paxos -run '^TestMonitor(Self|StaleAcceptRequest)$' -count=1 -v
# one small scenario per process (S3 S3d S1c S0 S3r S1a S2a)
MON_SCENARIOS=S3 go test -vet=off -timeout 30m -overlay $O/overlay_clean.json ./pkg/paxos -run '^TestMonitorSearch$' -count=1 -v
# K1 calibration on S0, and the replay of its fixture with the frozen driver
MON_MODE=k1 go test -vet=off -overlay $O/overlay_k1.json ./pkg/paxos -run '^TestMonitorSearch$' -count=1 -v
PAXOS_TRACE_FIXTURE=$R/verify/monitor/k1_counterexample.txt go test -vet=off -overlay $O/overlay_replay_k1.json ./pkg/paxos -run '^TestPaxosTranslationTrace$' -count=1 -v
# one large scenario (S2b, S1b, S2c), lean, capped
env GOGC=50 GOMEMLIMIT=6GiB MON_SCENARIOS=S2c python3 $R/verify/tools/run_capped.py --mem-gb 8 --time-s 900 -- \
    go test -vet=off -timeout 30m -overlay $O/overlay_clean.json ./pkg/paxos -run '^TestMonitorSearch$' -count=1 -v
# bounded search that stops at the first hit, for one example path (capped)
env GOGC=50 GOMEMLIMIT=6GiB MON_HUNT=S2b:adopt python3 $R/verify/tools/run_capped.py --mem-gb 8 --time-s 900 -- go test ... (same)
```

Overlay mapping (nothing is written into `go_original/`):

| Path seen by the Go tool | Real file |
| --- | --- |
| `go_original/pkg/paxosmon/monitor.go` (new package) | `verify/monitor/monitor/monitor.go` |
| `go_original/pkg/paxos/zz_monitor_search_test.go` | `verify/monitor/search_driver.go` |
| `go_original/pkg/paxos/zz_monitor_selftest_test.go` | `verify/monitor/monitor_selftest.go` |
| `go_original/pkg/paxos/server.go` (K1 only) | `verify/monitor/mutants/server_k1.go` |
| `go_original/pkg/paxos/translation_trace_test.go` (replay only) | `tests/go_oracle_test.go` |

`-vet=off` is needed because `pkg/paxosmon` exists only in the overlay and
`go vet` tries to `chdir` into that directory. It does not affect compilation
or the tests.

Resource rules followed: one search process at a time; S2b, S1b and S2c only
through `verify/tools/run_capped.py --mem-gb 8 --time-s 900`; no cap was
raised and no capped run was retried. One deviation to report: the tool
harness that launched the S2c command moved it to the background after 180 s
of waiting in the `run_capped` queue behind another agent's run. It stayed a
single capped process and nothing else of mine ran until it had finished.

## 2. The monitor

`monitor/monitor.go` is its own package `paxosmon`. It imports only the standard
library and cannot read any unexported field of `paxos.Server`.
`search_driver.go` is the adapter: for every transition it gives the monitor
one `Obs` (timer or delivery, the delivered message, the handling node's view
before and after, the emitted messages). The view has exactly `Addr, Np, Na,
Va, Agreed, Initial`. `SuccessCount`, `ResponseCount`, `Responses`, `Phase` and
`N_a_max` appear only in the adapter's deduplication key and witness
statistics. A drop is not shown to the monitor (no node handles anything). A
duplicate delivery is shown like a delivery.

History: `votes`, `sent_accept`, `activated`, first learned value per node
(append-only), the last observed `agreedValue` per node, and for H3 the Ok
promises with a non-zero `n_a` that each proposer received in its latest
session.

### Changes since the first version

- **Vote rule corrected.** A vote `(acceptor, N, V)` is recorded when the node
  handles `AcceptRequest(N,V)` and the emitted `AcceptResponse` has `Ok=true`.
  In that case the post-state must have `n_a==N` and `v_a==V`, otherwise
  `accept-evidence-mismatch`. With `Ok=false` no vote is recorded and the state
  is not examined. The stale-AcceptRequest sequence on the real handler, which
  raised a false alarm under the old rule, is now a must-not-alarm test
  (`TestMonitorStaleAcceptRequest`: 0 alarms, votes stay `{(s2,1,v1)}`).
- **H1 promise monotonicity** (diagnostic): `n_p` of the handling node never
  decreases; no `AcceptRequest` with `N` below the node's pre-state `n_p` is
  answered `Ok=true`.
- **H3 value selection** (diagnostic): when a proposer emits
  `AcceptRequest(N,V)` in session S, S must be its latest session, and V must
  be the `v_a` of the highest non-zero `n_a` among the Ok promises delivered to
  it in session S, or its own initial value when no such promise carried a
  non-zero `n_a`. The promises are taken from the delivered messages. Promises
  with `n_a == 0` cannot influence the rule and are not stored.
- H1, H2 and H3 are implementation contracts, reported under their own names,
  and are not Paxos safety properties.

Safety: Q2a, Q2b, Q3, Q4, Q5a, Q5b, `accept-evidence-mismatch`.
Diagnostics: H1, H2, H3. All are checked on every generated edge.

### Self-test (measured, synthetic)

`TestMonitorSelf`: 25 hand-written observation sequences, no Paxos handler
involved; 7 legal ones must stay silent (among them a rejected AcceptRequest
that leaves a matching state, value adoption, restart of the promise log with a
new session) and 18 must raise, on their last step, Q2a, Q2b, Q3 (2), Q4,
Q5a (2), Q5b (3), `accept-evidence-mismatch`, H1 (2), H2, H3 (4). All pass
(`out/selftest.log`). This shows each check can fire; it says nothing about the
Paxos code.

## 3. Per-scenario results on unmodified code

Counting conventions: a state is a distinct deduplication key; an edge is one
generated successor; the pre-timer initial state and every timer edge are
counted. The protocol key is all protocol fields of the three nodes (including
`agreedValue` and `SessionId`; the code's own `Equals`/`Hash` are not used),
the sorted multiset of pending messages, and the budgets used. "With history"
adds the monitor's whole state. The visited set stores a 128-bit truncated
SHA-256 of the key.

Protocol-only numbers come from two sources that must agree: a separate search
without the monitor (small scenarios only), and the projection of the
with-history search (number of distinct protocol keys; out-degree summed once
per protocol key). They agreed in all seven small scenarios. For S2b, S1b and
S2c only the projection was computed.

| Id | Protocol states / edges | Pilot | With-history states / edges | Max depth | Alarm edges | Search time | Peak RSS | Mode | Finished |
| --- | ---: | --- | ---: | ---: | ---: | ---: | ---: | --- | --- |
| S3 | 23 / 33 | matches | 23 / 33 | 11 | 0 | 0.00 s | 6 MB | full | yes |
| S3d | 37 / 56 | matches | 37 / 56 | 11 | 0 | 0.00 s | 7 MB | full | yes |
| S1c | 847 / 2,746 | matches | 991 / 3,070 | 16 | 0 | 0.02 s | 14 MB | full | yes |
| S0 | 883 / 2,842 | matches | 883 / 2,842 | 16 | 0 | 0.02 s | 13 MB | full | yes |
| S3r | 1,114 / 2,989 | matches | 1,154 / 3,061 | 22 | 0 | 0.02 s | 13 MB | full | yes |
| S1a | 24,676 / 121,270 | matches | 24,676 / 121,270 | 17 | 0 | 0.51 s | 50 MB | full | yes |
| S2a | 152,462 / 796,736 | +2 / +2 (pilot 152,460 / 796,734) | 152,462 / 796,736 | 23 | 0 | 4.31 s | 222 MB | full | yes |
| S2b | 1,625,357 / 10,412,010 | +1 / +1 (pilot 1,625,356 / 10,412,009) | 2,054,471 / 12,752,517 | 32 | 0 | 89.1 s | 1.13 GB | lean, capped | yes |
| S1b | 2,305,022 / 14,283,573 | matches | 3,061,306 / 18,279,531 | 31 | 0 | 120.8 s | 1.54 GB | lean, capped | yes |
| S2c | 5,149,125 / 31,935,104 | matches | 6,127,873 / 37,181,344 | 32 | 0 | 277.1 s | 3.06 GB | lean, capped | yes |

- "Search time" is the with-history search alone. "Peak RSS" is the peak of the
  whole process: for the capped runs the figure printed by `run_capped.py`
  (go tool plus test binary), for the others `getrusage` of the test binary.
- "full": parent indices, event labels and the edge list are kept, so witness
  paths and the dead-state analysis are available. "lean": only the hashed
  visited sets and the BFS frontier are kept; counts only.
- **All ten runs finished.** No run reached the 8 GB cap or the 900 s limit.
- S1c with history starts from the single with-history terminal state of S0.

Notes on the pilot comparison:

- S2a differs from the pilot by exactly 2 states and 2 edges, S2b by exactly 1
  and 1. These scenarios begin with forced timers (two in S2a, one in S2b) and
  I count the states before them and the timer edges. In S2a the number of
  delivery edges (796,734) and the number of states after both timers
  (152,460) equal the pilot numbers. I did not have the pilot code for S2a/S2b,
  so this explanation is an inference from the counts.
- History splits states in S1c, S3r, S2b, S1b and S2c (for example S1b:
  3,061,306 against 2,305,022) and not in S3, S3d, S0, S1a, S2a. A likely
  cause is the H3 promise log (the protocol state forgets which promises of a
  session were Ok, the history does not); I did not break the split down by
  history component.

**Alarms on unmodified code: none, in any finished scenario.** Zero edges
raised Q2a, Q2b, Q3, Q4, Q5a, Q5b, `accept-evidence-mismatch`, H1, H2 or H3.

## 4. How often each property was actually evaluated

Edges (or states where marked) on which the antecedent of a property was true,
in the with-history graph. A zero means the property passed vacuously there.

| | S3 | S3d | S1c | S0 | S3r | S1a | S2a | S2b | S1b | S2c |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Q5a: learn transitions | 4 | 5 | **0** | 876 | 296 | 23,162 | 160,200 | 2,756,452 | 3,804,988 | 7,596,048 |
| Q5b: edges emitting DecideRequest | 2 | 2 | 183 | 165 | 112 | 3,529 | 25,938 | 809,565 | 576,727 | 1,986,670 |
| Q4: handler had already learned | **0** | **0** | 3,070 | 524 | 208 | 22,196 | 232,640 | 6,143,280 | 7,547,610 | 15,572,712 |
| of which DecideRequest delivered again | 0 | 0 | 1,020 | 0 | 16 | 1,234 | 0 | 1,559,328 | 1,556,832 | 3,133,632 |
| Q2a: states with a chosen value | 8 | 12 | 991 | 798 | 560 | 22,922 | 144,558 | 2,054,386 | 2,995,349 | 5,998,666 |
| Q2a: states with two values activated | **0** | **0** | **0** | **0** | **0** | **0** | 152,460 | 2,053,588 | **0** | 6,126,108 |
| Q2b: states with at least two learners | 1 | 1 | 991 | 307 | 79 | 7,883 | 63,130 | 1,320,865 | 1,682,048 | 3,419,840 |
| votes: AcceptRequests handled | 6 | 8 | 525 | 471 | 506 | 14,191 | 65,850 | 1,526,055 | 2,675,231 | 5,388,660 |
| answered Ok (vote and state evidence checked) | 6 | 8 | 525 | 471 | 324 | 14,191 | 65,850 | 1,047,047 | 1,558,509 | 3,109,996 |
| answered not Ok | 0 | 0 | 0 | 0 | 182 | 0 | 0 | 479,008 | 1,116,722 | 2,278,664 |
| H1: AcceptRequest with N below the promise | **0** | **0** | **0** | **0** | 182 | **0** | **0** | 479,008 | 1,116,722 | 2,278,664 |
| H2 / H3: edges emitting AcceptRequests | 2 | 2 | 15 | 15 | 96 | 173 | 1,332 | 28,842 | 40,418 | 128,194 |
| H2: ballot already used by another sender or session | **0** | **0** | **0** | **0** | **0** | **0** | **0** | **0** | **0** | **0** |
| H3: promise log held an accepted value | **0** | **0** | 15 | **0** | 40 | **0** | **0** | 28,827 | 34,299 | 67,332 |

Q3 is evaluated on every state (all voted, chosen and learned values against
`activated`); its antecedent is the "votes answered Ok" and "learn" rows.
In S1a, 14,191 Ok answers recorded 10,821 new votes; the rest repeat a vote
through a duplicated AcceptRequest.

Reading the table:

- **Q2a / Q2b with two values.** Two values are activated only in S2a, S2b and
  S2c. In S2a each proposer wins in some runs: two of the four terminal states
  have s1 in phase decide and two have s2. S2a has no adoption (W7 = 0), so
  s2's AcceptRequests carry `v2`, and Q5b held when s2 emitted its
  DecideRequest; hence `v2` is chosen in some states and `v1` in others, never
  both in one state (Q2a raised nothing).
- **Q5a is vacuous in S1c** (everybody has learned before it starts).
- **H1's second half** (an AcceptRequest below the promise) is exercised only
  where a second ballot exists: S3r, S2b, S1b, S2c. It is vacuous in S0, S1a,
  S1c, S2a, S3, S3d. In every exercised case the answer was `Ok=false`.
- **H2's non-trivial antecedent never occurs.** In no scenario do two different
  (sender, session) pairs emit AcceptRequests with the same ballot, so H2 was
  only ever checked on trivially consistent data. See section 9, item 1, for
  why this is close.
- **H3 with an accepted value in the promise log** occurs in S1c, S3r, S2b,
  S1b, S2c. Only in S2b and S2c does it lead to a value different from the
  proposer's own (W7).

## 5. Witnesses

Each witness is reported in the smallest scenario (by protocol states) where it
occurs. Paths are shortest: BFS order, rebuilt by replaying event labels. `#i/2`
marks which of two successors was taken.

| Id | Predicate | Smallest scenario | Count there | Counts elsewhere |
| --- | --- | --- | --- | --- |
| W4 | a prepare request is answered `Ok=false` while nothing is chosen yet, and a value is chosen later on that path | S0 | 6 edges (of 195 rejected prepares) | S3r 76, S1a 490, S2a 7,692; S3, S3d, S1c 0; not computed in the lean runs (needs the stored graph) |
| W5 | a reply from a peer already counted in this session and phase | S1a | 486 edges | 0 in the nine other scenarios (only S1a has duplicates) |
| W6 | a reply whose session id is not the proposer's current one | S3r | 894 edges, all verified as no-ops (handler state unchanged, nothing emitted) | S1b 4,743,900 (all no-ops); 0 elsewhere |
| W7 | a proposer emits an AcceptRequest whose value differs from its own initial value | S2b | 28,827 edges | S2c 67,332; 0 in the eight other scenarios |
| W8a | within one session a proposer receives Ok promises with two different non-zero `n_a` | none | **0 in all ten scenarios** | as expected: at most two proposal rounds exist |
| W9 | S3: both s1 and s2 have learned | S3 | 1 state | S3d 1, S3r 79 |

For reference, W1, W2, W3 and W10 of the first report still hold in S0 with the
same counts (798 states, 526 states, 144 deliveries with two distinct
successors both expanded, 120 states) and no alarm.

**W4, S0, 8 events** (the AcceptRequest overtakes the prepare at s2):
`timer s1; prepare s1->s1; promise s1->s1; prepare s1->s3; promise s3->s1 #0/2;
accept-request s1->s2; prepare s1->s2; accept-request s1->s3`.
Event 7 answers `promise s2->s1 (ok=false Np=1 Na=1 Va=v1)`; event 8 completes
the votes `{(s2,1,v1) (s3,1,v1)}`.

**W5, S1a, 4 events:** `timer s1; prepare s1->s2; DUP promise s2->s1; promise
s2->s1`. The fourth event delivers the same promise a second time; the handler
takes the already-counted branch and emits nothing.

**W6, S3r, 4 events:** `timer s1; prepare s1->s1; timer s1; promise s1->s1`.
The promise carries `sid=1`, the proposer is in session 2; nothing changes.

**W7, S2b, 12 events** (found by a bounded search that stopped at the first
hit after 2,223 states; `out/hunt_S2b_adopt.log`):
`timer s1; prepare s1->s1; promise s1->s1; prepare s1->s3; promise s3->s1 #0/2;
accept-request s1->s3; accept-request s1->s2; timer s2; prepare s2->s1; promise
s1->s2; prepare s2->s3; promise s3->s2 #0/2`. s2 (initial value `v2`, ballot 2)
receives `promise s3->s2 (ok=true Na=1 Va=v1)` and emits
`AcceptRequest(N=2, V=v1)`. H3 agrees with the choice.

**W9, S3, 11 events:** `timer s1; prepare s1->s1; promise s1->s1; prepare
s1->s2; promise s2->s1 #0/2; accept-request s1->s1; accept-response s1->s1;
accept-request s1->s2; accept-response s2->s1 #0/2; decide s1->s1; decide
s1->s2`. It is the only such state in S3, and it is terminal.

## 6. Terminal states (R08)

A terminal state has no enabled event: no deliverable message, no timer left in
the budget. Counts are over with-history states.

| Scenario | Terminal states | 0 learned | 1 learned | 2 learned | 3 learned |
| --- | ---: | ---: | ---: | ---: | ---: |
| S3 | 3 | 2 | 0 | 1 | 0 |
| S3d | 8 | 6 | 1 | 1 | 0 |
| S1c | 4 | 0 | 0 | 0 | 4 |
| S0 | 1 | 0 | 0 | 0 | 1 |
| S3r | 23 | 14 | 0 | 9 | 0 |
| S1a | 32 | 20 | 0 | 4 | 8 |
| S2a | 4 | 0 | 0 | 0 | 4 |
| S2b | 15 | 0 | 0 | 0 | 15 |
| S1b | 31 | **4** | 0 | 0 | 27 |
| S2c | 58 | 0 | 0 | 0 | 58 |

In protocol-only terms: S3 3, S3d 8, S1c 1, S0 1, S3r 19 (12 with nobody
learned), S1a 32, S2a 4. Not counted separately for the lean runs.

What the terminal states with missing learners are (classes printed in
`out/scn_<id>.log`):

- **S3 family.** s3 never learns (isolated), so 2 learners is the best case.
  The states with nobody learned are a proposer waiting in phase propose or
  accept with 2 of 2 replies positive (section 7).
- **S1a.** All 20 terminal states with nobody learned have used the drop: the
  proposer waits with `ok=2/2` or `ok=1/2` for a reply that was dropped. The 4
  with two learners lost a DecideRequest.
- **S1b: 4 terminal states where nobody learns although every message is
  delivered.** Proposer s1 ends in phase propose of session 2 with ballot 1 and
  0 or 1 Ok out of 3 replies. Shortest example, 14 events
  (`out/hunt_S1b_terminal0.log`, bounded search stopped after 97,262 states):
  `timer s1; prepare s1->s2; promise s2->s1; prepare s1->s3; promise s3->s1
  #1/2; timer s1; prepare s1->s1; promise s1->s1; prepare s1->s3; promise
  s3->s1; prepare s1->s2; promise s2->s1; prepare s1->s1; promise s1->s1`.
  In session 1 s1 had two Ok promises and took the keep-waiting successor.
  The retry (event 6) happens before s1 handled its own prepare, so `n_p` is
  still 0 and the retry reuses ballot 1 with session id 2. All three acceptors
  have promised ballot 1 by the time the session-2 prepares arrive and answer
  `Ok=false`. Both timers are used, so the state is terminal.
- **S2a, S2b, S2c.** Every terminal state has all three nodes learned. The
  losing proposer stays for ever in phase propose or accept without a majority
  (for example S2a: `s2: phase=propose, ok=0/3` or `ok=1/3`); it has learned the
  value through the winner's DecideRequest.

## 7. Dead states in S3, S3d, S3r (R08, R12)

A state is dead when no state with both s1 and s2 learned is reachable from it
(backward reachability over the stored closed graph, with-history states).

| | S3 | S3d | S3r |
| --- | ---: | ---: | ---: |
| states | 23 | 37 | 1,154 |
| goal states (s1 and s2 learned) | 1 | 1 | 79 |
| live states | 21 | 21 | 942 |
| dead states | 2 | 16 | 212 |
| dead and terminal | 2 | 7 | 14 |
| dead with a retry timer still in the budget | 0 | 0 | **0** |
| dead with the retry budget exhausted | 2 | 16 | 212 |
| edges from a live state into a dead state | 4 | 18 | 204 |
| of which: the "keep waiting" successor (1 of 2) | 4 | 4 | 188 |
| of which: a drop | 0 | 14 | 0 |
| of which: a timer | 0 | 0 | 2 |
| of which: another delivery | 0 | 0 | 14 |

Separation asked for:

- **Caused by an exhausted retry budget.** S3 and S3d have no retry at all
  (their single timer is the first step), S3r has one retry. In S3r no dead
  state has a timer left: every dead state has used both timers. So inside
  S3r, a state is dead only after the retries are used up: the S3r states with
  one timer used and one left, which correspond to the states of S3, are all
  live.
- **The rest, by the event that enters the dead region:**
  - *keep waiting* (S3: 4 of 4 edges, S3d: 4, S3r: 188). After the second
    positive reply the handler returns two successors; successor 1 waits for
    the third reply, which never comes because s3 is isolated. Shortest example
    (S3, 5 events): `timer s1; prepare s1->s1; promise s1->s1; prepare s1->s2;
    promise s2->s1 #1/2`. The same happens in the accept phase (terminal class
    `phase=accept, ok=2/2`).
  - *drop* (S3d only, 14 edges). With s3 isolated every remaining message is
    needed. Shortest example (2 events): `timer s1; DROP prepare s1->s2`.
  - *timer* (2 edges) and *another delivery* (14 edges), S3r only. In the
    shortest example of each, the mechanism is a retry that reuses the ballot;
    I did not inspect the other 14 edges one by one.
    `StartPropose` takes `N = n_p + 1` from the proposer's own `n_p`.
    If s1 has not yet handled its own first prepare, the retry gets the same
    ballot 1 under a new session id. Acceptors that already promised ballot 1
    reject it, and their earlier Ok answers belong to the old session and are
    ignored, so the retry cannot collect two Ok promises. Shortest examples
    (3 events each): `timer s1; prepare s1->s2; timer s1` (the timer itself
    enters the dead region: its prepares carry `sid=2 N=1`) and
    `timer s1; timer s1; prepare s1->s1` (delivering the session-1 prepare to s1
    first).

## 8. No-progress in S2c (R12)

The budgets are part of the key, so the S2c graph is acyclic and a "cycle" can
only show up as a maximal path that ends without a decision.

- **Measured: S2c has 58 terminal states (with history) and in all 58 every
  node has learned. There is no maximal path that ends with nobody learned**,
  and none that ends with only one or two learners. Both timers are used in
  every terminal state (a terminal state cannot have a timer left).
- Classes of the 58: both proposers in phase decide (26); one in decide and the
  other stuck in phase accept with 0 or 1 Ok of 3 replies (26); one in decide
  and the other stuck in phase propose with 0 or 1 Ok of 3 (6). "Stuck" here
  costs nothing: the stuck proposer has learned from the other one.
- Because the count is zero no example path exists, and the bounded search for
  one was not started.
- For contrast, a no-learner maximal path does exist with a single proposer and
  two timers (S1b, section 6), and it needs the retry budget to be exhausted.
- **Not searched:** a real no-progress cycle (two proposers pre-empting each
  other for ever) needs unbounded retries. With one timer per proposer it
  cannot occur, and nothing here says whether it occurs with more.

## 9. Observations and things the properties nearly flag

Measured facts about the code, in the listed scenarios only.

1. **A retry can reuse the ballot number.** `StartPropose` computes
   `N = n_p + 1` from the proposer's own `n_p`, with no proposer id in the
   ballot. If the proposer has not handled its own earlier prepare, the retry
   gets the same `N` under a new session id (S3r, S1b: `sid=2 N=1`), and two
   proposers that start early both use `N=1` (S2a; S2b and S2c in part). No
   property is violated: in none of the ten scenarios do two different
   (sender, session) pairs get as far as emitting AcceptRequests with the same
   ballot (H2 antecedent 0 everywhere). By the handler code a prepare is
   answered Ok only when `N > n_p`, so an acceptor says Ok to a given ballot at
   most once. The cost is progress: the same-ballot retry is what leaves S1b
   with 4 no-learner terminal states (all four are `sid=2, N=1`), and it is the
   mechanism in the two examined examples of the timer and other-delivery
   entries into the dead region of S3r.
2. **The keep-waiting successor is a dead end unless a retry is left.** After a
   majority of positive replies the handler also returns a successor that waits
   for the remaining reply. If that reply never comes (isolation, drop) or the
   retry budget is gone, nothing else moves the proposer. This is the dominant
   entry into the dead region in S3, S3d and S3r.
3. **A decided node still retries and the DecideRequest handler overwrites.**
   The timer at an already-learned node starts a new round (S1c 1 timer edge,
   S3r 2, S2b 304, S1b 304, S2c 608), and a DecideRequest delivered to an
   already-learned node rewrites `agreedValue` and `v_a` (S1c 1,020 edges, S1a
   1,234, S2b 1,559,328, S1b 1,556,832, S2c 3,133,632). Q4 held on every one of
   them, so the re-delivered value was always the one already learned. In S2b
   and S2c this includes DecideRequests from a second proposer whose own
   initial value is different.
4. **An Ok promise can carry `v_a` without `n_a`.** A node that learned through
   DecideRequest before any AcceptRequest has `v_a=v1, n_a=0`; if a prepare
   reaches it then, it answers `Ok=true, Na=0, Va=v1` (S0 36 deliveries of such
   promises, S1a 1,102, S2a 8,448, S2b 126,544, S1b 170,992, S2c 355,152).
   The proposer ignores it (it compares `N_a` only) and H3, which looks at
   non-zero `n_a` only, agrees. No alarm.
5. **An acceptor can accept before it promised.** In the W4 example the
   AcceptRequest reaches s2 before the prepare; s2 accepts (`N >= n_p`) and then
   rejects the prepare of the same ballot. Legal, and the vote is recorded.
6. **History changes the size of the graph but not the verdict.** With the H3
   promise log the with-history graph is up to 33 % larger than the protocol
   graph (S1b). An earlier version of the log that also stored promises with
   `n_a == 0` split S0 into 1,063 states and gave S1c seven roots (seen during
   development, log not kept); storing only
   what H3 can use brought S0 back to 883.
7. **H2 and the agreement properties remain weakly tested.** H2 never met two
   senders or sessions on one ballot. Q2a and Q2b met two activated values only
   in S2a, S2b, S2c. In S2b 28,827 of the 28,842 edges that emit AcceptRequests
   carry an adopted value and in S2c 67,332 of 128,194 do, so the runs in which
   two different values really compete are S2a (no adoption at all) and part of
   S2c.

## 10. Calibration K1 (R04), repeated with the changed monitor

Unchanged from the first run. Mutant `mutants/server_k1.go` (both thresholds
`(total/2)+1` become `(total/2)`; the diff is exactly those two lines) on S0:
7,927 states, 36,217 edges, 1,098 alarm edges (Q5b 87, Q5a 1,011, everything
else 0, including the new H1 and H3). First alarm: Q5b on the 5th event,
nothing on a shorter path. The BFS path is `timer s1; prepare s1->s1; promise
s1->s1 #0/2; accept-request s1->s3; accept-response s3->s1 #0/2`; there are 9
alarm edges at event 5 and the planned s1-only path is one of them.
`k1_counterexample.txt` holds both paths in the `tests/scenarios.txt` format.
Replayed with the frozen `tests/go_oracle_test.go`: on the mutant the test
passes and both cases end with s1 in `phase=decide`; on the unmodified code the
fixture is rejected (index out of range at step 3, no `phase=decide`).

## 11. Not run / not covered

- Every scenario of `verify/SCENARIOS.md` was run and finished; none is
  missing. Not run: any scenario outside that table (more than two proposal
  rounds, more than one duplicate or drop, duplicates together with a second
  proposer, more than three nodes).
- A separate protocol-only search was run only for the seven small scenarios.
  For S2b, S1b and S2c the protocol-only counts are the projection of the
  with-history run.
- W4 and the dead-state analysis need the stored graph and were computed only
  in full mode (S3, S3d, S1c, S0, S3r, S1a, S2a). In S2b, S1b and S2c the other
  witnesses are counts without paths, except the two bounded searches
  (W7 in S2b, the no-learner terminal state in S1b).
- The K1 calibration was run on S0 only. No new mutant was made, so H1 and H3
  have been shown to fire only by the synthetic self-test, not on a mutated
  implementation.
- The visited set stores 128-bit hashes; two different states with the same
  hash would be merged. The seven small scenarios were not re-run with exact
  string keys in this version (the first version used exact keys for S0 and S1c
  and gave the same protocol counts).
- No liveness property was checked. Sections 6 to 8 are reachability facts
  about closed, budget-bounded graphs. A no-progress cycle was not searched.
- The C translations (`c0/`, `c1/`) are not involved. `go vet` was disabled for
  these commands (section 1).

## 12. Files

| File | Purpose |
| --- | --- |
| `run.sh` | reproduces everything from the repo root |
| `monitor/monitor.go` | the monitor (package `paxosmon`) |
| `search_driver.go` | adapter, scenarios, BFS engine, witnesses, progress analysis, fixture export |
| `monitor_selftest.go` | synthetic monitor tests and the stale-AcceptRequest test |
| `mutants/server_k1.go` | K1 mutant of `server.go` |
| `k1_counterexample.txt` | K1 counterexample in fixture format (generated by `run.sh`) |
| `out/scn_<id>.log` | full log of one scenario |
| `out/hunt_*.log` | bounded searches for one example path |
| `out/selftest.log`, `out/k1*.log`, `out/k1_replay_mutant.trace` | self-test, calibration, replay |
| `out/run_*_stdout.txt`, `out/env_*.txt` | what `run.sh` printed, and the environment |
