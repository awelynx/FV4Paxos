# Part B experiment report

The Part B branch is based on Part C commit `a73e7e8`, which includes Part A's
frozen C0 (`c7c6e1c`) and C1 (`b2e0161`). We used the shared scheduler
semantics, the reduced-pool translation of that scheduler, and Part C's
single-handler contracts and mutations. The new monitor checks the learned
values around transitions of the shared scheduler.

## Clang Static Analyzer

Windows x64, LLVM-MinGW 20261117 with Clang 23.1.6, C11, checker groups
`core,unix,security,deadcode`. See [raw output and counts](results/static/summary.tsv).

| Target | API advisories | Use-after-free |
| --- | ---: | ---: |
| C0 core and hash | 5 | 0 |
| C1 core and hash | 6 | 0 |
| C0 snapshot probe | 3 | 1 |
| C1 snapshot probe | 4 | 0 |
| Each of the six protocol mutants | 4 | 0 |

The C0 snapshot is a shallow copy of the server's response bitmap. The
single-translation-unit probe exposes the lifetime violation to the analyzer.
Its `unix.Malloc` path identifies the allocation, the server's release and
the later read through the snapshot. The C1 probe uses the owned copy and its
matching cleanup API. Part A independently recorded the same ownership
problem on a restart scenario under ASan and tested the C1 fix with its
snapshot regression.

All other diagnostics came from
`security.insecureAPI.DeprecatedOrUnsafeBufferHandling` on calls to
`memcpy`, `memset`, and `snprintf`. The extra C1 advisory is on the
snapshot deep copy. These diagnostics identify APIs for review. In the
bounded model, the response copies use the corresponding allocated element
count, and the formatted writes in the hash use the destination size. The
diagnostics establish no additional defect under the exercised assumptions.
The existing C1 snapshot regression also passed locally when compiled with
`-std=c11 -Wall -Wextra -Werror`.

## CBMC

Windows x64, CBMC 6.11.0, with the LLVM-MinGW preprocessor and standard
function declarations for CBMC's built-in C library models. The runner
serializes CBMC processes and records wall time and peak CBMC working set.
Each experiment has a 4 GiB threshold and a 120-second limit.

See [the run matrix](results/cbmc/summary.tsv) for verdicts and resource
measurements. The neighboring command and output files contain the exact
arguments, property IDs, and counterexample traces.

Both smoke verdicts matched expectations. All five C1 baseline contracts
passed, and all six labeled mutants triggered their intended contract
assertions.

| Experiment | C0 | C1 |
| --- | --- | --- |
| K=1, nondeterministic from initialization | PASS, 0/1447 failed, 6.88 s, 109.0 MiB | PASS, 0/1447 failed, 9.78 s, 110.1 MiB |
| K=2, single formula | TIME-LIMIT, 120.59 s, 3443.4 MiB | TIME-LIMIT, 120.53 s, 3131.8 MiB |
| K=2, split by first event | PASS, 9/9 partitions, 237.35 s summed, 218.3 MiB max | PASS, 9/9 partitions, 248.68 s summed, 218.4 MiB max |
| 12-event decision replay | PASS, 0/1404 failed, 32.89 s, 144.4 MiB | PASS, 0/1404 failed, 36.26 s, 142.7 MiB |

Both single-formula K=2 runs reached propositional reduction before the
wall-clock limit. The partition check and all 18 smaller runs passed on the
same machine under the same per-process limits. See the
[split run matrix](results/cbmc-split-k2/summary.tsv). The sums include solver
runs for each target. The separate partition check took 1.70 s and 17.7 MiB.
The optional allocation-failure baseline and post-decision groups were
outside this local campaign.

### How to interpret the evidence

- The smoke tests verify that the installed solver can both prove and refute
  assertions.
- The handler contracts use abstract pre-states described in Part C's
  [CBMC report](../verify/cbmc/RESULTS.md). For example, the reply contract's
  stronger quorum clauses use the bitmap/count invariants. A state admitted
  after dropping those invariants may be impossible to reach from
  initialization.
- The two initial-state bounds test scheduler consistency and C memory safety
  under successful allocation. The inherited Part C reachability analysis
  finds that a learned decision is unreachable at K=2. Part B's 12-event
  replay checks P1–P3 on a schedule that learns v1 at all three nodes. Fixed
  replay covers that schedule only.
- Part C previously completed K=3 by splitting the first event into nine
  cases under its macOS resource limits. Its monolithic K=3 reached its memory
  threshold. Those runs are recorded in the inherited
  [capped summary](../verify/cbmc/logs_capped/summary.tsv).
- These experiments cover a single three-node instance with two offered
  values. They do not establish unbounded safety, liveness, or equivalence to
  Go. The bounded CBMC schedule analysis excludes the hash and snapshot APIs.

### Counterexample classification

| Experiment | Violated expectation | Classification |
| --- | --- | --- |
| Clang C0 snapshot | Bitmap is still readable after its owner releases it | Confirmed C0 ownership defect |
| K4 | Prepare reply reports the acceptor's pre-state promise | Deliberate reply-format mutation |
| Strict accept | A request equal to the current promise is eligible for acceptance | Deliberate ballot-boundary mutation |
| Decide without v_a | A Decide update copies the value to both observed fields | Deliberate state-update mutation |
| Majority | Advance and wait successors obey the majority conditions | Deliberate quorum mutation |
| No deduplication | A duplicate reply leaves the proposer and its output unchanged | Deliberate reply-count mutation |
| Same ballot | Starting a round selects the next ballot and broadcasts it | Deliberate ballot mutation |
| C1 reply contract without counter invariants (Part C reference run) | Reply-count and waiting clauses fail for an inconsistent starting state | Model-domain counterexample |

Part A's snapshot defect concerns API ownership. The mutant failures show
that the local protocol assertions distinguish the selected behaviors.
