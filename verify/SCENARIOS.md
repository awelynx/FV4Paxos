# Baseline scenarios

Shared, exact definitions for the explicit-state runs. Every scenario uses
nodes `s1,s2,s3` built with `NewServer`, an empty initial network, and the
exact network of `go_original/pkg/base/state.go`:

- deliver: `State.HandleMessage(i, true)`; every returned successor is explored;
- duplicate (only when the scenario allows it, only for messages with
  `from != to`): `State.HandleMessage(i, false)`;
- drop (only when allowed, only for `from != to`): remove the message;
- timer: `State.TriggerNodeTimer`, only for nodes and counts the scenario lists.

Budgets are counted per path and are part of the dedup key. The protocol key is
all protocol fields of the three nodes plus the sorted multiset of pending
messages; never use the code's own `Equals`/`Hash`.

| Id | Initial values | Timer budget | Other events | Pilot size (protocol states, no monitor) |
| --- | --- | --- | --- | --- |
| S0 | v1, nil, nil | s1 once, as the first step | deliveries only | 883 states, 2,842 edges, depth 16 |
| S1a | v1, nil, nil | s1 once, as the first step | plus at most 1 duplicate and at most 1 drop | 24,676 states, 121,270 edges |
| S1b | v1, nil, nil | s1 at most twice, at any time | deliveries only | 2,305,022 states, 14,283,573 edges |
| S1c | v1, nil, nil | start from the unique terminal state of S0, then s1 once | deliveries only | 847 states, 2,746 edges |
| S2a | v1, v2, nil | s1 once then s2 once, as the first two steps | deliveries only | 152,460 states, 796,734 edges |
| S2b | v1, v2, nil | s1 once as the first step; s2 once, enabled only in states where at least two nodes have `n_a == 1` and `v_a == "v1"` | deliveries only | 1,625,356 states, 10,412,009 edges |
| S2c | v1, v2, nil | s1 at most once and s2 at most once, at any time | deliveries only | 5,149,125 states, 31,935,104 edges |
| S3 | v1, nil, nil | s1 once, as the first step | deliveries only, and no message to or from s3 is ever delivered | 23 states, 33 edges |
| S3d | as S3 | as S3 | plus at most 1 drop | 37 states, 56 edges |
| S3r | as S3 | s1 at most twice, at any time | as S3 | 1,114 states, 2,989 edges |

A timer on a node whose initial value is nil is a no-op and is not an event in
these scenarios. The pilot numbers come from throwaway code
(`reference/zz_pilot4_test.go` and a sibling); reproduce them or explain any
difference.

## Resource rules (mandatory)

On 2026-11-25 uncapped parallel solver runs crashed this machine.

- One heavy process at a time. Never start runs in parallel and never leave
  background jobs running.
- S0, S1a, S1c, S2a and the S3 family are small and may be run directly.
- S1b, S2b and S2c (millions of states), and anything else you expect to need
  more than about 1 GB, must be started through
  `python3 verify/tools/run_capped.py --mem-gb 8 --time-s 900 -- <command>`.
  It queues behind any other heavy run, and kills the run at the cap.
- For the million-state scenarios keep memory low: store a compact hash of the
  canonical key in the visited set, do not keep parent pointers or whole states
  beyond the frontier, and rerun with parent pointers only if a violation needs
  a path.
- A run killed by the cap or the time limit is reported as "did not finish"
  with the states reached. Do not raise the cap, and do not retry with a larger
  one.
- CBMC is started only through `verify/tools/cbmc_capped`.
