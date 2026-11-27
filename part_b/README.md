# Part B - Static Analysis and Bounded Model Checking

This directory is the Part B deliverable. It reuses the frozen Part A C0/C1
implementations and the CBMC harnesses and protocol mutants already present on
the Part C branch. It does not alter those shared artifacts.

## Reused inputs

- `c0/` and `c1/`: the initial and repaired Go-to-C translations from Part A.
- `fuzzing/schedule.{c,h}`: the legal three-node, one-instance, two-value event
  decoder from Part A.
- `verify/cbmc/`: the single-handler contracts, bounded schedule harnesses, and
  labeled mutants from Part C.
- `verify/cbmc/logs_capped/summary.tsv`: independent CBMC 6.11.0 reference
  results used for cross-checking this branch's reruns.

## Run static analysis

Use LLVM-MinGW Clang with the Static Analyzer enabled. New logs and
`summary.tsv` go to `runs/part-b/static/` by default. The recorded run is in
`results/static/`.

```powershell
& .\part_b\run_static.ps1 -Clang C:\path\to\llvm-mingw\bin\clang.exe
```

The two ownership probes include the implementation and the API scenario in a
single translation unit. This is deliberate: the command-line Clang analyzer
does not link call graphs across separately analyzed `.c` files.

## Run bounded verification

The Windows runner starts one CBMC process at a time through
`part_b/run_capped.ps1`. The wrapper serializes heavy runs with a named mutex,
polls memory, imposes a wall-clock limit, and kills the process tree if either
limit is exceeded.

```powershell
& .\part_b\run_cbmc.ps1 `
    -CBMC C:\path\to\cbmc.exe `
    -GCCBin C:\path\to\llvm-mingw\bin
```

Default runs cover:

- a CBMC prove/refute smoke test;
- C1 handler contracts for prepare, accept, decide, reply counting, and
  proposal start;
- representative labeled mutants and their counterexample traces;
- C0 and C1 legal schedules from the initial state at K=1 and K=2;
- the same 12-event decision replay for C0 and C1 with a Part B monitor.

Use `-Groups` to select groups. The optional `alloc-failure` group reruns the
C1 contracts with allocation failures enabled and checks the effect of allowing
inconsistent reply counters. The `post-decision` group explores one arbitrary
legal event after replaying the fixed 12-event prefix on C1.
The `split-k2` group checks the initial event partition and then runs one
formula per first event, with the second step free. This makes K=2 exploration
possible in smaller independent solver runs.

The defaults are a 4 GiB CBMC working-set threshold and 120 seconds per run.
New runs go to `runs/part-b/cbmc/`. The directory includes exact arguments,
stdout, stderr, elapsed time and peak CBMC working set. A fresh output
directory keeps prior evidence intact.

The Windows CBMC package defaults to invoking MSVC. This runner selects
`--gcc` and uses LLVM-MinGW's GCC-compatible driver. The two headers in
`cbmc_include/` declare standard C functions using their standard signatures
to avoid unsupported UCRT extensions. CBMC supplies the allocation and string
library models. The Clang run uses the real toolchain headers.

## Interpretation

Read `PROPERTIES.md` before interpreting a result. A PASS means only that CBMC
found no violation for that harness under its explicit assumptions and finite
bounds. Static analyzer warnings about `memcpy`, `memset`, or `snprintf` are
portability/security advisories, not by themselves confirmed memory defects.

The rerun results and limitations are recorded in `RESULTS.md` after the raw
logs have been generated.
