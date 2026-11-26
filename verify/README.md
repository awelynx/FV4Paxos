# Part C verification workspace

Branch `yuxuan/part-c-verify`, cut from `yian/part-a-handoff` (`06596fb`).
The plan is `project/paxos-fv-experiment-design-v3.md` in the course folder;
experiment ids (R01, R02, ...) and property ids (Q0, Q1, ...) refer to it.

## Rules for everything under `verify/`

- `go_original/`, `c0/`, `c1/`, `fuzzing/`, `tests/` and `results/` are frozen.
  Never edit them. Mutants are patched copies kept under `verify/`.
- Go code that needs package-internal access is injected with
  `go test -overlay`, the same way `tests/compare.ps1` does. See
  `reference/replay.sh` for a working shell example.
- Each task writes only inside its own subdirectory.
- Every result file states the exact command, tool version and commit, and
  separates what was run from what was only expected.
- Heavy tools (CBMC, ESBMC, KLEE, SPIN, large state searches) run ONE AT A TIME
  and only through `verify/tools/run_capped.py --mem-gb 8 --time-s 600 -- <cmd>`.
  Never start two of them in parallel and never run one without the wrapper:
  on 2026-11-25 six uncapped parallel CBMC runs took about 122 GB on this
  64 GB machine and crashed it.

## Layout

| Directory | Experiments | Tool |
| --- | --- | --- |
| `equiv/` | R01, R02, R04 (K4, K5) | explicit-state search, Go/C local-transition comparison |
| `monitor/` | R03, R04 (K1), R05 | explicit-state search with the independent monitor |
| `cbmc/` | R20, R21, R22 | CBMC 6.11.0 |
| `ai_review/` | R40 | blind AI review |
| `reference/` | | throwaway pilots and the replay script, for reference only |
