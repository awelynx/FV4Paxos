# Paxos Go-to-C: Part B (static analysis and bounded model checking)

This is Shurong Zhang's Part B branch, `shurong/part-b-analysis`. It is cut
from `yuxuan/part-c-verify`, which already contains the complete Part A handoff.
The Part B entry point is [`part_b/README.md`](part_b/README.md). It adds a
reproducible Clang Static Analyzer comparison, a Windows resource-capped CBMC
runner, a formal property catalogue, and recorded results. The inherited
`c0/`, `c1/`, `fuzzing/`, `tests/`, `results/`, and `verify/` trees are not
modified.

## Part B: `part_b/`

| Path | Purpose |
| --- | --- |
| `part_b/run_static.ps1` | Analyze C0, C1, the snapshot ownership probes, and selected mutants |
| `part_b/run_cbmc.ps1` | Run smoke tests, handler contracts, mutants, bounded schedules, and decision replays |
| `part_b/static/` | Single-translation-unit ownership probes for the C0/C1 snapshot API |
| `part_b/PROPERTIES.md` | Agreement, validity, stability, ballot/quorum, memory-safety properties, assumptions, and bounds |
| `part_b/results/` | Raw analyzer/CBMC logs and machine-readable summaries |

## Inherited Part C workspace

Yuxuan Lin's experiment branch, `yuxuan/part-c-verify`, is based on Yian Fan's Part A handoff (`yian/part-a-handoff`, `06596fb`) and provides [`verify/`](verify/README.md).

## Part C: `verify/`

Baseline runs on the unmodified code. Each directory's `RESULTS.md` gives the commands, numbers and limits.

| Path | Method | Baseline result |
| --- | --- | --- |
| `verify/equiv/` | Go/C equivalence on every distinct local transition of ten exhaustively explored scenarios | 18,862 transitions, 0 mismatches |
| `verify/monitor/` | Independent protocol monitor with acceptance history | no violation in ten scenarios, up to 6,127,873 states |
| `verify/cbmc/` | CBMC 6.11.0: single-step handler contracts and bounded runs from the initial state | five contracts pass; 1, 2 and (split) 3 steps pass; 3 steps as one formula did not finish at the 8 GB cap |
| `verify/spin/` | SPIN 6.5.2 model checked against the Go state graph | 883 states / 2,842 edges on S0 reproduced; liveness holds only under three stated assumptions; a livelock cycle found and replayed on the Go handlers |
| `verify/ai_review/` | Blind AI review of the C1 sources | 15 hypotheses: 9 confirmed, 6 refuted, no safety violation |
| `verify/tools/` | `run_capped.py`: one heavy run at a time with hard memory and time caps | |

The fault-injection evaluation has not been run yet.

## Part A (inherited, unchanged)

Yian Fan's translation and validation handoff. Read [report.pdf](report.pdf) for methodology, model disclosure, state mapping, the C0 bug, and the C1 repair.

### Files

| Path | Contents |
| --- | --- |
| `go_original/` | Original HW5 Go module and tests, unchanged from baseline `848d787` |
| `c0/` | Initial C core, exactly as frozen at `paxos-c0` (`c7c6e1c`) |
| `c1/` | Repaired C core, exactly as frozen at `paxos-c1` (`b2e0161`) |
| `fuzzing/` | libFuzzer entry point, legal-event scheduler, three seeds, build/run script |
| `tests/` | Go/C replay drivers, snapshot regressions, paired random generator |
| `results/` | Raw run logs, generation parameters, input manifests, replayable hex inputs |

### Recorded results

| Check | Result |
| --- | --- |
| Fixed Go/C1 replay | 6 scenarios, 75 steps, 642 matching trace lines |
| C-only libFuzzer with ASan/UBSan | 1,000,000 executions: 400,000 C0 and 600,000 C1; six successful runs |
| Retained corpus: Go vs sanitized C1 | 1,027 inputs, 21,248 steps, 520,392 matching lines |
| Paired random: Go vs GCC-built C1 | 4,096 inputs, 96,287 steps, 3,227,676 matching lines |
| C0 snapshot lifetime probe | ASan detected heap-use-after-free |
| C1 snapshot regression | Passed with GCC and ASan/UBSan |

The bounded fuzz setup uses three nodes, one consensus instance, two values, and at most 128 bytes / 64 events per input. libFuzzer runs C directly; retained inputs are replayed on both Go and C. The separate random campaign compares every generated input on both implementations. Repeated fuzz executions are possible. Byte-distinct inputs can still produce the same events.

Each byte pair is `(opcode, selector)`. `opcode % 6` selects delivery, remote duplication, remote drop, timeout, propose-v1, or propose-v2, respectively. `(opcode / 6) % 2` selects the second successor when available. The selector indexes eligible queued messages or a node, modulo the number available. A network operation with no eligible message becomes a timeout. A trailing unpaired byte is ignored. See `fuzzing/schedule.c` and the independent Go decoder in `tests/go_corpus_test.go`.

`results/fuzzing/` holds all six fuzz logs. `results/retained/` and `results/random/` each contain the comparison log and `inputs.hex`: one input per line, two hex characters per byte, including blank lines for empty inputs. `inputs.csv` maps each line to its original filename and SHA-256. The retained manifest records input origins; `random/campaign.json` records seed 6863, the 2,048 fresh / 2,048 mutated split, and 126 rejected duplicate candidates. `results/snapshot/` holds the C0 failure and C1 regression logs. These are recorded measurements; tests cover the executions compared, not every possible Paxos execution.

## Run

Run from the repository root in PowerShell with Go and GCC on PATH. Validated toolchains were Go 1.27.3, GCC 15.2.0, and LLVM-MinGW UCRT Clang 23.1.5 on Windows x64. `compare.ps1` accepts `-Go` and `-CC` for explicit compiler paths.

```powershell
# Fixed scenarios, Go snapshot check, and C1 snapshot regression
& .\tests\compare.ps1

# Replay every saved input on Go and C1
& .\tests\compare.ps1 -BatchPath .\results\retained\inputs.hex
& .\tests\compare.ps1 -BatchPath .\results\random\inputs.hex

# Regenerate and compare all 4,096 inputs
& .\tests\run_random.ps1 -Count 4096 -Seed 6863

# C1 libFuzzer + ASan/UBSan; replace the LLVM-MinGW path
& .\fuzzing\run.ps1 -LlvmBin 'C:\path\to\llvm-mingw\bin' -Runs 250000 -Seed 5
```

The saved retained replay used ASan/UBSan; the replay commands above use GCC by default. To instrument replay, put LLVM-MinGW's `bin` on PATH and pass `-CC clang -CFlags @('-fsanitize=address,undefined','-fno-sanitize-recover=undefined','-O1','-g')` to `compare.ps1`. New fuzz and random campaigns write to the ignored `runs/` directory. `-CorpusPath` also accepts raw input files/directories; `fuzzing/run.ps1 -InputFile <file> -LlvmBin <bin>` replays one raw input.

On Linux/macOS with a compatible Clang installation:

```sh
mkdir -p runs/corpus
clang -std=c11 -g -O1 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all c1/paxos.c c1/hash.c fuzzing/schedule.c fuzzing/fuzz.c -o runs/paxos-fuzz
./runs/paxos-fuzz runs/corpus fuzzing/corpus -max_len=128 -runs=250000 -seed=5

# Expected ASan failure in the frozen C0 implementation
clang -std=c11 -g -fsanitize=address c0/paxos.c tests/snapshot_c0.c -o runs/snapshot-c0
./runs/snapshot-c0
```

## Integration

Use `c1/paxos.h`, `c1/paxos.c`, and `c1/hash.c`. A C1 attribute snapshot owns its copied reply bitmap; call `paxos_server_attribute_free()` after use. Peer arrays and address/value bytes remain borrowed and must outlive their uses. C0 has a different snapshot signature, so the default C1 snapshot regression cannot be compiled against C0 unchanged.

Part B can use `fuzzing/schedule.h` to build independent protocol monitors. Part C can reuse the Go baseline, replay drivers, and saved inputs. Keep the translation history and known findings out of the independent AI review context.
