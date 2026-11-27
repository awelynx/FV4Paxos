# Part B Property Specification

## Model and finite bounds

- Three fixed peers: `s1`, `s2`, `s3`.
- One Paxos consensus instance.
- The two offered values are `v1` and `v2`. Nil denotes absence of a value.
  Node `s1` begins with `v1` as its initial offer.
- Legal external steps are message delivery, duplication, drop, timeout, and
  proposal of `v1` or `v2`.
- K is the number of external steps. K=1 and K=2 explore nondeterministic
  schedules from initialization. The monitored replay fixes the first 12 steps
  to reach a decision. Its optional K=13 extension leaves step 13 free.
- The split K=2 campaign covers the nine kind/node pairs available from an
  empty queue. The first-step partition check establishes those pairs. The
  successor selector has no effect on a proposal, and a successful timeout
  produces one successor. Each partition keeps the second event fully
  nondeterministic.
- Loops over peers, addresses, values, and bounded message pools use explicit
  unwind assertions. A run passes only when those assertions also pass.

## Assumptions

1. Peer addresses are distinct, immutable, and outlive all borrowed uses.
2. `me` is in `[0, peer_count)` and `peer_count == 3` for protocol checks.
3. Caller-owned outputs are initially empty and do not alias inputs.
4. Input states satisfy the constructor/API representation invariants unless a
   harness explicitly explores arbitrary counters.
5. The default baseline contracts and bounded schedules use successful
   allocation. The mutant runs and optional `alloc-failure` contracts model
   allocation failures explicitly.
6. Network delivery is nondeterministic but only legal events produced by the
   shared schedule decoder are admitted.

## Safety properties

| ID | Property | Enforcement |
| --- | --- | --- |
| P1 | Agreement: two non-nil learned values in one instance are equal | Part B monitor compares the learned values after each replayed transition |
| P2 | Validity: a learned value has already been offered | Part B monitor tracks offers, including the initial v1 |
| P3 | Decision stability: a node retains any value it has learned | Part B monitor compares states before and after each transition |
| P4 | Promise monotonicity: `n_p` never decreases | R21 prepare and R23a accept contracts |
| P5 | Accepted-pair correctness: `n_a`/`v_a` change together only on a legal accept | R23a contract |
| P6 | Quorum correctness: a proposer advances only after a deduplicated majority | R24 reply contract and majority/deduplication mutants |
| P7 | Highest accepted value adoption: prepare replies select the value with maximal `n_a` | R24 contract and `m24_adopt_ge` mutant |
| P8 | Fresh ballots: a new round uses the next ballot and resets round-local counters | R25 contract and ballot mutants |
| P9 | Input immutability and successor ownership | all single-handler contracts |
| P10 | C memory safety: valid bounds/pointers, no use-after-free/double-free/leak, no signed overflow, divide-by-zero, or undefined shift | Clang ownership probes plus CBMC built-in checks |

## Harness mapping

| Harness | Scope |
| --- | --- |
| `part_b/static/c0_snapshot.c` | exposes the C0 shallow-snapshot use-after-free |
| `part_b/static/c1_snapshot.c` | checks the C1 owned snapshot and matching free API |
| `verify/cbmc/r21_prepare.c` | prepare request, promise monotonicity, reply format |
| `verify/cbmc/r23a_accept.c` | accept request and accepted-pair update |
| `verify/cbmc/r23b_decide.c` | decision update for a supplied message, including an artificial conflicting message |
| `verify/cbmc/r24_reply.c` | deduplication, quorum transition, highest accepted value |
| `verify/cbmc/r25_propose.c` | proposal start/timer and fresh ballot state |
| `verify/cbmc/r22_schedule.c` | K-step legal schedules and structural consistency from the initial state |
| `part_b/monitor_schedule.c` | P1–P3 and explicit assertion that all nodes learn v1 by the end of the fixed prefix |

## Required CBMC checks

Every protocol verification run enables bounds, pointer, pointer primitive, pointer
overflow, signed overflow, divide-by-zero, undefined-shift, memory leak,
memory cleanup, and unwinding-assertion checks. Mutants are expected to fail a
named protocol assertion; an expected failure demonstrates harness sensitivity
for the changed behavior. The single-step contracts check local preconditions
and postconditions over their specified pre-state domains. R23b allows a
synthetic conflicting Decide input, so it cannot establish P3 globally.
