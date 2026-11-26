# equiv: Go vs C1 local-transition equivalence (R01, R02, R04, R10, R11)

Property Q0: on every reachable (node state, event) pair of a scenario, the Go
handler and the C1 handler return the same set of successors.

Everything in sections 3 to 9 was measured. Section 10 lists what was not run.
All results hold only inside the ten scenarios of `verify/SCENARIOS.md`.

## 1. Result in one paragraph

No difference between Go and unmodified C1 was found anywhere. All ten
baseline scenarios finished (none hit the 8 GB / 900 s cap). They contain
18,862 distinct local transitions in total; on every one the C status is
`PAXOS_OK` and the successor sets, and also the ordered successor lists, are
equal. Replaying one path to every global state of S0, S1a, S3, S3d and S3r on
live C objects (R10) gave no difference. The Go and C equality helpers agree
on every ordered pair tested (R11). The two calibration mutants K4 and K5 are
still detected on S0.

## 2. How to reproduce

From the repository root:

```sh
sh verify/equiv/run.sh          # default, about 30 s, below 1 GB: S0 (R01, R02), K4/K5 (R04),
                                # S1a S1c S2a S3 S3d S3r (R02), R10, R11, coverage
sh verify/equiv/run.sh large    # only S2b, S1b, S2c, one at a time, each through
                                # verify/tools/run_capped.py --mem-gb 8 --time-s 900; about 4 minutes
sh verify/equiv/run.sh report   # no search: table, coverage union and branch census from out/
```

`large` needs the outputs of a default run. `large S2c` (any subset) runs only
the named scenarios. Nothing runs in parallel or in the background.

| Item | Value |
| --- | --- |
| Commit | `06596fb9cdf0b0f6ec3e90125321fb6956b7719b`, branch `yuxuan/part-c-verify`; `go_original/ c0/ c1/ fuzzing/ tests/ results/` clean against it |
| Go | `go version go1.25.1 darwin/arm64` |
| C compiler | `Apple clang version 21.0.0 (clang-2100.4.1.1)` |
| Host | Darwin 27.2.0 arm64, 16 cpus, 64 GB |
| `c1/paxos.c` sha256 | `52a3754dd98d1127a6df75a9008e1c59de77c15a4f1472fcbaae203f96a9bcd1` |
| `c1/paxos.h` sha256 | `cdb8a8e8bd85ebe58379f80d3b18cf28a91807b00a1daf0c8eb128d3ef42a445` |
| `c1/hash.c` sha256 | `8e8b9d35d53ecedd607a7f064bcaae39cb992553aaa4edf378682b0541ce741d` |
| `go_original/pkg/paxos/server.go` sha256 | `93ff4b5aa0c992d9d1480e1c929b7becc8e06ac01d57feee526d3c8331d17e8c` |
| `go_original/pkg/paxos/message.go` sha256 | `5aa2ed03c276511a94ea5ba6be4296d0fe1b712ad8cb635195f7a7dbfc952348` |
| `go_original/pkg/base/state.go` sha256 | `959b53725257cf68bac9920e5f118a272323949862cff812758122d893afc2b2` |

Recorded runs:

| Run | Started (UTC) | Console output | Exit |
| --- | --- | --- | --- |
| default | 2026-11-26 04:23:35 | `out/summary.txt` | 0, 28 s |
| large | 2026-11-26 00:58:43 | `out/summary_large.txt` | 0, 3 min 38 s |
| report | 2026-11-26 04:24:04 | `out/summary_report.txt` | 0, 2 s |

The large run was started once, in the foreground, and was not repeated. The
tool that launched it detached it after 180 s; it kept running alone and
finished normally. It was made with the script as it stood before the `report`
mode and the scenario-subset argument were added; the large code path itself
did not change.

The main commands (`$R` = repository root, `$E` = `$R/verify/equiv`):

```sh
# one Go test binary for every scenario, tests injected by overlay, coverage counters on
printf '{"Replace":{"%s/go_original/pkg/paxos/zz_equiv_s0_test.go":"%s/equiv_s0_test.go","%s/go_original/pkg/paxos/zz_equiv_scen_test.go":"%s/equiv_scen_test.go"}}' "$R" "$E" "$R" "$E" > "$E/build/overlay2.json"
( cd go_original && go test -c -cover -coverpkg=./pkg/paxos -overlay "$E/build/overlay2.json" -o "$E/build/equiv.test" ./pkg/paxos )

# small scenario (directly)
EQUIV_SCENARIO=S1a EQUIV_MODE=full EQUIV_OUT="$E/out/scen/S1a_go.txt" EQUIV_EQ="$E/build/S1a.eq" EQUIV_PATHS="$E/build/S1a.paths" \
  "$E/build/equiv.test" -test.run '^TestEquivScenario$' -test.count=1 -test.timeout=20m -test.coverprofile="$E/out/scen/S1a_cover.out"

# large scenario (capped, one at a time)
python3 verify/tools/run_capped.py --mem-gb 8 --time-s 900 -- \
  env GOMEMLIMIT=6GiB EQUIV_SCENARIO=S2c EQUIV_MODE=lean EQUIV_OUT="$E/out/scen/S2c_go.txt" \
      EQUIV_PROGRESS="$E/out/scen/S2c_progress.txt" EQUIV_EQ="$E/build/S2c.eq" \
  "$E/build/equiv.test" -test.run '^TestEquivScenario$' -test.count=1 -test.timeout=20m -test.coverprofile="$E/out/scen/S2c_cover.out"

# C side, all with the same flags
clang -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -Ic1 \
    c1/paxos.c c1/hash.c verify/equiv/equiv_c.c -o verify/equiv/build/equiv_C1      # also equiv_replay.c, equiv_eq.c
verify/equiv/build/equiv_C1 verify/equiv/out/scen/S1a_go.txt verify/equiv/out/scen/S1a_C1.txt
verify/equiv/build/compare -label S1a -show 3 verify/equiv/out/scen/S1a_go.txt verify/equiv/out/scen/S1a_C1.txt
verify/equiv/build/equiv_replay verify/equiv/build/S1a.paths verify/equiv/out/scen/S1a_C1.txt
verify/equiv/build/equiv_eq verify/equiv/build/S1a.eq
```

## 3. Method

- **Scenarios** are exactly those of `verify/SCENARIOS.md`, on the real
  `base.State`: `HandleMessage(i, true)` delivers, `HandleMessage(i, false)`
  duplicates, `Inherit` + `DeleteMessage` drops, `TriggerNodeTimer` fires a
  timer. Duplicates and drops only for messages with `from != to`. Budgets used
  (timers per node, duplicates, drops) are part of the dedup key. The global
  key is hand-written from all protocol fields of the three nodes plus the
  sorted multiset of pending messages; `Equals` / `Hash` of the code under
  test are never used for it.
- **Two engines** (`equiv_scen_test.go`).
  *Full* (S0 and the six small scenarios): breadth first, exact keys. On every
  step the handler is also called directly and the test fails unless (a) the
  framework step is "receiver becomes successor j, other nodes unchanged,
  network = old, minus the delivered message unless duplicated, plus outbox
  j", (b) the same (state, event) always gives the same text, (c) the compact
  key and the textual key agree on "seen before", (d) the fast encoders equal
  the `fmt` encoders.
  *Lean* (S2b, S1b, S2c): depth first, visited set of 128-bit truncated
  SHA-256 hashes of the compact key, no parent pointers (`State.Prev` is
  cleared), nothing kept beyond the stack; checks (a), (b), (d) only the first
  time a local transition or a canonical text is seen. Records are written
  with one `write` each as they are found, so a killed run would leave whole
  records. On S2a the lean engine gives the same state count, edge count and
  record set as the full engine.
- **Local transition** = canonical state of the handling node, event (timer or
  full message), ordered successors with ordered outboxes. Canonical node
  state: `me np na va agreed n phase max value success responses bits session
  initial timer` (every field of `ServerAttribute` and `Proposer` except the
  fixed `peers`). Canonical message: kind, from, to, session id, all payload
  fields including `N_p`. Values are tagged (`nil`, `s:...`, ...).
- **C evaluator** (`equiv_c.c`): per record, decode, rebuild a `PaxosServer`
  (`paxos_new_server`, then every protocol field overwritten), call the real
  handler from `c1/paxos.c`, print in the same format; the Go successor lines
  are skipped unread. Decode-then-encode of state and event must reproduce the
  input text (round trip).
- **Comparison** (`compare/main.go`), per record: C status `PAXOS_OK`;
  successor sets equal, checked as two inclusions (primary); ordered lists
  equal (secondary).
- **New** (`union/main.go`): a record is new if its (state, event) is in no
  scenario earlier in the order S0, S1a, S1c, S2a, S3, S3d, S3r, S2b, S1b, S2c.
  The tool also fails if one (state, event) has different Go successors in two
  scenarios; that never happened (0 conflicts).

## 4. Per-scenario results (R01, R02)

| Scenario | States | Edges | Pilot (states / edges) | Distinct local transitions | New | Set-equal | Ordered-equal | Mismatches | Search time | Peak RSS | Finished |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| S0 | 883 | 2,842 | 883 / 2,842: match | 211 | 211 | 211 | 211 | 0 | < 0.1 s | 13 MB | yes |
| S1a | 24,676 | 121,270 | 24,676 / 121,270: match | 385 | 174 | 385 | 385 | 0 | 1.3 s | 82 MB | yes |
| S1c | 847 | 2,746 | 847 / 2,746: match | 176 | 176 | 176 | 176 | 0 | < 0.1 s | 14 MB | yes |
| S2a | 152,462 | 796,736 | 152,460 / 796,734: +2 / +2 | 1,484 | 1,224 | 1,484 | 1,484 | 0 | 12.0 s | 511 MB | yes |
| S3 | 23 | 33 | 23 / 33: match | 19 | 0 | 19 | 19 | 0 | < 0.1 s | 6 MB | yes |
| S3d | 37 | 56 | 37 / 56: match | 19 | 0 | 19 | 19 | 0 | < 0.1 s | 6 MB | yes |
| S3r | 1,114 | 2,989 | 1,114 / 2,989: match | 399 | 358 | 399 | 399 | 0 | < 0.1 s | 13 MB | yes |
| S2b | 1,625,357 | 10,412,010 | 1,625,356 / 10,412,009: +1 / +1 | 3,440 | 2,970 | 3,440 | 3,440 | 0 | 24.1 s | 87 MB (run_capped: 0.08 GB) | yes |
| S1b | 2,305,022 | 14,283,573 | 2,305,022 / 14,283,573: match | 5,593 | 4,822 | 5,593 | 5,593 | 0 | 33.5 s | 159 MB (run_capped: 0.16 GB) | yes |
| S2c | 5,149,125 | 31,935,104 | 5,149,125 / 31,935,104: match | 13,384 | 8,927 | 13,384 | 13,384 | 0 | 76.4 s | 312 MB (run_capped: 0.31 GB) | yes |
| **Union** | | | | **18,862** | | 18,862 | 18,862 | **0** | | | |

Notes on the table:

- States include the initial `NewServer` state (for S1c: the S0 terminal
  state); edges include timer, duplicate and drop edges. Time and peak RSS are
  those of the Go search process (`getrusage`); the C evaluator and comparator
  take a few seconds at most. S0 and the six small scenarios ran in full mode,
  the three large ones in lean mode.
- **S2a and S2b differ from the pilot by exactly the forced timer steps.**
  This search counts from the `NewServer` state; S2a has two forced timer
  steps before the first delivery and S2b one, and the measured numbers are
  the pilot numbers plus 2 and plus 1, for states and for edges. The pilot
  code for these two scenarios is not in `verify/reference/`, so "the pilot
  started counting after the forced timers" is an inference from the
  arithmetic, not something read from its source.
- In every scenario: C status `PAXOS_OK` on every record, round trip identical
  on every record, 0 Go successors missing in C, 0 C successors missing in Go,
  ASan + UBSan exit 0 with empty stderr.
- S3 and S3d export the same 19 records (identical files), all already in S0.
  Drops and duplicates add no handler input by themselves; in S1a they make 174
  new (state, event) pairs reachable, among them the only duplicate-response
  records of the whole union (30 ProposeResponse, 24 AcceptResponse).
- State counts of the three lean runs rely on 128-bit hashes. S1b and S2c
  equal the pilot counts exactly and S2a lean equals S2a full, so there is no
  sign of a collision.

### S0 details (unchanged from the first report)

`EQUIV_S0 states=883 edges=2842 max_depth=16 max_pending=5 terminal=1
terminal_all_learned=1 two_successor_deliveries=144`; the unchanged pilot
`zz_pilot3_test.go`, rerun through an overlay, prints the same numbers. 211
distinct local transitions (timer 1, ProposeRequest 27, ProposeResponse 106,
AcceptRequest 20, AcceptResponse 48, DecideRequest 9), 26 with two successors.
The S0-only exporter and the scenario engine write byte-identical exports
(sha256 `61f45852e14aa915f878312d94c80586c34a35ec329e43725f0e0f60156fad6e`).
`/usr/bin/leaks --atExit` on an unsanitized build of the evaluator: 0 leaks; a
build with one free removed on purpose: 211 leaks reported.

## 5. Coverage (Go, measured with `-coverprofile` on the scenario runs)

Statement coverage of `go_original/pkg/paxos/server.go`, union of all ten
scenario runs:

| Function | S0 alone | Union of the ten scenarios |
| --- | --- | --- |
| `MessageHandler` | 90.6% | 100.0% |
| `StartPropose` | 94.4% | 94.4% |
| `TriggerTimer` | 80.0% | 80.0% |
| `copy`, `NewServer`, `NextTimer` | 100% | 100% |
| `Equals`, `Hash` | 0%, 100% | 100%, 100% (`Equals` only through R11; `Hash` through the framework) |

The union of S0 and the six small scenarios already gives 100.0% for
`MessageHandler` (measured in a default run made before the large outputs
existed; it also follows from the table below).

The branches S0 never reached, and the scenarios that execute them:

| Branch (`server.go` lines) | Executed in |
| --- | --- |
| AcceptRequest rejected (129-131) | S3r, S2b, S1b, S2c |
| adopt a previously accepted value, `N_a > N_a_max` (166-169) | S1c, S3r, S2b, S1b, S2c |
| duplicate ProposeResponse from the same peer (205-208) | S1a |
| ProposeResponse with a stale session id (214-217) | S3r, S1b |
| duplicate AcceptResponse from the same peer (268-271) | S1a |
| AcceptResponse with a stale session id (277-280) | S3r, S1b |

All four targets (AcceptRequest rejection, value adoption, duplicate
responses, stale session ids) are now exercised and compared.

Blocks of `server.go` still never executed in any scenario:

- `DPrintf` body (17-19; `Debug` is 0);
- `serverIndex` returning -1 (291; no message from an unknown address);
- `StartPropose` with a nil initial value (296-298; such a timer is not an
  event in these scenarios);
- `TriggerTimer` with a nil timer (369-371; the timer is never nil);
- `Attribute` (379-381), `Copy` (383-385), `Address` (417-419): not called by
  the handlers or by `base.State`.

Branch census, read off the 18,862 exported records themselves
(`classify.awk`; statement coverage cannot show these distinctions):

| Event, branch taken | Records |
| --- | --- |
| timer | 44 |
| ProposeRequest: reply `Ok=true` / `Ok=false` | 600 / 1,322 |
| AcceptRequest: reply `Ok=true` / `Ok=false` | 1,117 / 306 |
| DecideRequest | 779 |
| ProposeResponse counted, `Ok=true`, value adopted: 1 / 2 successors | 63 / 60 |
| ProposeResponse counted, `Ok=true`, no adoption: 1 / 2 successors | 613 / 432 |
| ProposeResponse counted, `Ok=false` | 824 |
| ProposeResponse: duplicate / proposer already in accept / in decide / stale session | 30 / 6,537 / 766 / 2,217 |
| AcceptResponse counted, `Ok=true`: 1 / 2 successors | 972 / 472 |
| AcceptResponse counted, `Ok=false` | 484 |
| AcceptResponse: duplicate / proposer already in decide / stale session | 24 / 224 / 976 |

A negative AcceptResponse counted by a proposer still in the accept phase
occurs only in the large scenarios (0 of the 2,143 records of S0 plus the
small scenarios, 484 of the union).

C-side line coverage was not measured.

## 6. R10: path replay on live C objects

`equiv_replay.c` starts from three `paxos_new_server` nodes and executes
whole paths with only the objects the real handlers returned (nothing is
rebuilt from text along a path), mirroring the network of `state.go` exactly
(append outbox, swap-delete). The Go side exports one breadth-first path to
every global state, the expected state at its end, and the handler events
enabled there.

| Scenario | Paths = states checked | Steps | Longest path | (a) live state = Go state | Enabled events | (b) live successors = evaluator successors | (c) `peer_count == 3 && responses_count == 3` | Handler calls | ASan/UBSan | Leaks |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| S0 | 883 | 9,657 | 16 | 883 / 883 | 2,698 | 2,698 / 2,698 | 34,269 / 34,269 | 12,355 | clean | 0 |
| S1a | 24,676 | 294,200 | 17 | 24,676 / 24,676 | 86,406 | 86,406 / 86,406 | 1,030,656 / 1,030,656 | 365,963 | clean | 0 |
| S3 | 23 | 130 | 11 | 23 / 23 | 29 | 29 / 29 | 528 / 528 | 159 | clean | 0 |
| S3d | 37 | 217 | 11 | 37 / 37 | 38 | 38 / 38 | 873 / 873 | 241 | clean | 0 |
| S3r | 1,114 | 12,704 | 22 | 1,114 / 1,114 | 2,789 | 2,789 / 2,789 | 44,796 / 44,796 | 15,493 | clean | 0 |

- (a) compares the three live nodes and the ordered pending messages with the
  Go text at the end of each path. Every state is the end of exactly one path.
  At every step the message at the step's index is also checked against the
  message Go delivered.
- (b) for every enabled handler event, the successors computed from the live
  node equal, as text, those `equiv_c` computed from a rebuilt node for the
  same (state, event). No (state, event) was missing from the evaluator
  output, and no live node was changed by such a call.
- (c) is checked on all three nodes after every step.
- Every handler status was `PAXOS_OK`. "Leaks" is `/usr/bin/leaks --atExit` on
  an unsanitized build of the same driver.
- S3, S3d and S3r were added because they are cheap; S3r is the only one of
  the five with a second timer on a live node. S1c (root is not a `NewServer`
  state) and S2a and larger (path files of hundreds of MB) were not replayed.
- R10 was not calibrated with a mutant.

## 7. R11: equality helpers

For each scenario, every distinct canonical node state and every distinct
canonical message seen is compared with every other, in both orders, with Go
`(*Server).Equals` / message `Equals` and with C `paxos_server_equals` /
`paxos_message_equals` on objects rebuilt from the canonical text
(`equiv_eq.c`). All pairs, no sampling. Pairs are formed inside one scenario,
not across scenarios.

| Scenario | Node states | Ordered node pairs | Go = C | Equal for both, canonical text differs (fields that differ) | Messages | Ordered message pairs | Go = C | Equal for both, canonical text differs |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| S0 | 45 | 2,025 | 2,025 | 6 (`agreed` 6) | 24 | 576 | 576 | 0 |
| S1a | 53 | 2,809 | 2,809 | 6 (`agreed` 6) | 28 | 784 | 784 | 0 |
| S1c | 36 | 1,296 | 1,296 | 0 | 21 | 441 | 441 | 0 |
| S2a | 204 | 41,616 | 41,616 | 68 (`agreed` 68) | 78 | 6,084 | 6,084 | 0 |
| S3 | 20 | 400 | 400 | 4 (`agreed` 4) | 13 | 169 | 169 | 0 |
| S3d | 20 | 400 | 400 | 4 (`agreed` 4) | 13 | 169 | 169 | 0 |
| S3r | 91 | 8,281 | 8,281 | 70 (`agreed` 42, `session` 32) | 48 | 2,304 | 2,304 | 6 (`n_p` 6) |
| S2b | 310 | 96,100 | 96,100 | 178 (`agreed` 178) | 82 | 6,724 | 6,724 | 18 (`n_p` 18) |
| S1b | 295 | 87,025 | 87,025 | 180 (`agreed` 116, `session` 68) | 94 | 8,836 | 8,836 | 26 (`n_p` 26) |
| S2c | 1,103 | 1,216,609 | 1,216,609 | 656 (`agreed` 656) | 180 | 32,400 | 32,400 | 84 (`n_p` 84) |
| Total | | 1,456,561 | 1,456,561 | | | 58,487 | 58,487 | |

- Go and C agree on every pair; `paxos_server_equals` returned `PAXOS_OK` on
  every pair; every object is equal to itself on both sides; all runs ASan +
  UBSan clean.
- The requested scope was S0 and S1a: there the only blind spot that shows is
  `agreedValue` (6 ordered pairs each); no two messages differ only in `N_p`
  and there is only one session. The other scenarios were added because they
  cost nothing: `SessionId` blindness shows in S3r and S1b, `N_p` blindness of
  ProposeResponse in S3r, S2b, S1b and S2c. Both languages share these blind
  spots, so they are not Go/C differences.
- The fields named are the only canonical fields that differ in those pairs.

## 8. R04: calibration mutants (S0 only, unchanged)

Both mutants are copies of `c1/paxos.c`; `run.sh` checks each differs from the
original exactly by the stored diff. They were written once and not adjusted.
No new mutant was added, and the mutants were not run on the other scenarios.

| Mutant | Change | Set-equal | Mismatching records | Kind of mismatch | Detected |
| --- | --- | --- | --- | --- | --- |
| K4 | `handle_request`, `PAXOS_PROPOSE_REQUEST`: reply `n_p` read after the update | 197 / 211 | 14 | all 14: node states equal, outbox differs (Go `N_p` 0, C 1); exactly the 14 ProposeRequest records with `Ok=true` | yes |
| K5 | `handle_reply`: after `advance_proposer` succeeds, always free `current` and return | 185 / 211 | 26 | all 26: Go 2 successors, C 1; exactly the 26 two-successor records | yes |

First mismatches in full: `out/compare_K4.log`, `out/compare_K5.log`.

## 9. Observations (both sides agree; not equivalence failures)

- In S2a, S2b and S2c both proposers can use ballot number 1 (`N = n_p + 1`
  with no proposer id). In S2a both always do, which is why S2a adds 1,224 new
  records but reaches none of the branches of section 5: no AcceptRequest is
  ever rejected and no value is ever adopted there. The exports contain
  AcceptRequests with the same ballot number and different values: `n=1` with
  `v1` from s1 and `v2` from s2 in S2a and S2c, and `n=2` with both values in
  S2c. Whether that breaks a safety property is a question for the monitor
  experiments, not for this comparison; C1 reproduces the Go behaviour.
- A prepare request can arrive after the accept request of the same round and
  is then rejected.
- `DecideRequest` sets `v_a` without touching `n_a` or `n_p`, so a node can
  answer a prepare request with `Ok=true, N_a=0, V_a="v1"`.

## 10. Scope, limits, and what was not run

- **Only the ten listed scenarios.** Three nodes, at most two values, at most
  two timer firings in total, at most one duplicate and one drop (S1a only).
- **Only Go-reachable states are fed to C.** There is no C counterpart of
  `base.State` exploring on its own. R10 executes C step by step, but along
  paths chosen by the Go search.
- **Lean runs check less per step** than full runs (section 3) and count
  states through 128-bit hashes.
- **R10** covers S0, S1a, S3, S3d, S3r only, and has no mutant calibration.
- **R11** compares pairs inside one scenario only, on rebuilt (not live) C
  objects.
- **Values must be token-safe**: the text format has no escaping; the scenarios
  only contain `nil`, `"v1"` and `"v2"`.
- **Leak freedom** was checked with `/usr/bin/leaks` on unsanitized builds
  (evaluator on S0; replay driver on its five scenarios), not with
  LeakSanitizer, which Apple clang does not provide. The evaluator runs on the
  other nine scenarios and the `equiv_eq` runs were not leak-checked.
- **Not run**: C-side coverage; mutants on any scenario other than S0; any
  other compiler, optimisation level or platform; libFuzzer.
- **Not needed**: no run hit the memory cap or the time limit, so there is no
  partial result. The "did not finish" path of `run.sh` (compare the records
  collected before the stop, labelled partial) was therefore never exercised.

## 11. Files

| Path | Role |
| --- | --- |
| `run.sh` | reproduces everything (`default`, `large`, `report`) |
| `equiv_s0_test.go` | S0-only exploration and export; the canonical encoders |
| `equiv_scen_test.go` | scenario engine (full and lean), path export, equality export |
| `equiv_codec.h` | C canonical codec shared by the three C programs |
| `equiv_c.c` | C evaluator: decode, round trip, real handler, encode |
| `equiv_replay.c` | R10 driver: paths on live C objects |
| `equiv_eq.c` | R11 driver: equality helpers on every ordered pair |
| `compare/main.go` | record-by-record comparator |
| `union/main.go` | new-record counts across scenarios, conflict check |
| `classify.awk` | branch census of an export |
| `mutants/` | K4 and K5 copies of `c1/paxos.c` and their diffs |
| `out/summary.txt`, `out/summary_large.txt`, `out/summary_report.txt` | console output of the recorded runs |
| `out/scen/<S>_go.txt`, `<S>_C1.txt` | exported records and C results per scenario |
| `out/scen/<S>_search.log`, `_c.log`, `_c.stderr.log`, `_compare.log`, `_eq.log`, `_replay.log`, `_replay_leaks.log`, `_cover.out`, `_progress.txt` | per-scenario logs |
| `out/cover_*.out`, `out/cover_*_func.txt`, `out/union_*.log` | coverage union and new-record counts |
| `out/s0_*`, `out/compare_*.log`, `out/c_*.log`, `out/leaks_*.log`, `out/r01_pilot.log`, `out/go_export.log` | S0 and mutant evidence, as before |
| `build/` | binaries, path files (`<S>.paths`, 19 MB for S1a), equality files (`<S>.eq`); ignored by `.gitignore`, regenerated by `run.sh` |
