# Part A 验证记录

## C0 首轮

测试对象为 `paxos-c0`（`c7c6e1c3cc3ce7a5c52aaa467b50ffb1f9109a98`）的核心源码。实验在 Windows x64 执行，Go 参考端为 1.27.3，普通 C 构建用 GCC 15.2.0，sanitizer 和 libFuzzer 构建用 LLVM-MinGW UCRT Clang 23.1.5。

| 验证 | 范围 | 结果 |
| --- | --- | --- |
| 原版 Go | `TestUnit` 和 `TestBfs1` | 均通过。 |
| 严格编译和固定回放 | `-std=c11 -Wall -Wextra -Werror -pedantic`，包括 HW5 `TestBfs1` 的 10 步路径和 `TestBasic2` 的 19 步路径 | 6 个场景、75 步、642 行 Go/C 记录一致。 |
| ASan + UBSan 固定回放 | 用 Clang 对 C 核心和回放程序插桩，重跑上述 6 个场景 | 642 行一致，无 sanitizer 报告。另用刻意越界和有符号溢出的独立探针确认两种运行时都能报告错误。 |
| libFuzzer + ASan + UBSan | 3 个初始种子，随机种子 `1`，100,000 次输入执行；每个输入至多 128 字节、64 步 | 66 秒，平均 1,515 次/秒，峰值 RSS 496 MB。无崩溃、超时、sanitizer 报告或失败输入。 |
| 单文件回放 | 用同一个插桩构建脚本执行 `corpus/bfs1` 一次 | 成功退出。 |

首轮 fuzzing 使用三节点、一次共识、`v1/v2`。合法事件包括投递、远端消息重复投递和丢弃、触发计时器和本地提议。每次运行的待处理队列最多 192 条消息。libFuzzer 的覆盖率计数 `cov` 从 123 增至 131，特征计数 `ft` 从 206 增至 803，结束时语料为 171 个输入、7,379 字节。这些计数来自 libFuzzer 插桩。

```text
#4       INITED cov: 123 ft: 206 corp: 3/90b
#100000  DONE   cov: 131 ft: 803 corp: 171/7379b lim: 128 exec/s: 1515 rss: 496Mb
Done 100000 runs in 66 second(s)
```

原始日志保存在工作区 `.tools\paxos-fuzz\20261107-230046-e876c8f8`。其中 `fuzzer.log` 记录首轮完整输出，`scenarios.log` 记录该轮启动时的 5 个场景，`scenarios-expanded.log` 记录加入 `TestBasic2` 后的 6 个 sanitizer 场景。构建和重放命令见 [fuzz/README.md](fuzz/README.md)。

## 后续迭代

| 版本 | 随机种子 | 运行次数 | 用时 | 最终 `cov` / `ft` | 原始日志目录 |
| --- | ---: | ---: | ---: | ---: | --- |
| C0 | 2 | 150,000 | 67 秒 | 131 / 799 | `20261108-123932-1362655f` |
| C0 | 3 | 150,000 | 72 秒 | 131 / 805 | `20261108-123932-17139bd2` |
| C1 | 4 | 100,000 | 46 秒 | 131 / 804 | `20261108-124832-83d17290` |
| C1 | 5 | 250,000 | 107 秒 | 131 / 805 | `20261108-140709-041b8b34` |
| C1 | 6 | 250,000 | 103 秒 | 131 / 802 | `20261108-140709-32d60025` |

上表目录位于工作区 `.tools\paxos-fuzz` 下。六轮运行均成功退出，失败输入目录为空。C0 的旧快照在重新开始提议后触发 ASan 释放后读取。C1 的拥有式快照通过 GCC 及 ASan/UBSan 回归，固定场景为 6 个、75 步、642 行一致。

C0 语料与 Go 对照得到 534 个输入、10,942 步、266,611 行一致。前四轮保留语料去重后，C1 的 ASan/UBSan 回放得到 693 个输入、14,400 步、354,558 行一致。加入第 5、6 轮保留的文件后，再做 C1 的 ASan/UBSan 回放，得到 1,027 个输入、21,248 步、520,392 行一致。累计 1,000,000 次 libFuzzer 执行发生在 C 端，其中 600,000 次使用 C1。

随机差分轮次使用种子 `6863` 生成 4,096 份按字节去重的输入，跳过 126 个重复候选。全部输入分别在 Go 和 GCC 构建的 C1 执行，96,287 步、3,227,676 行一致。比较耗时 125.69 秒。完整日志和生成参数在工作区 `.tools\paxos-diff\random-4096-d65dc9c6`。

首批证据包位于工作区 `.tools\paxos-fuzz\part-a-evidence-20261108\part-a-evidence.zip`。包中包含 `inputs/`、`manifest.csv`、`logs/` 和 `audit/`。ZIP 的 SHA-256 为 `4003187d99e829bc4429bd19145d78334ba081bde6573c820938c3366b2bc3b6`。

扩展证据包位于 `.tools\paxos-fuzz\part-a-expanded-retained-20261108\expanded-tests-evidence.zip`，SHA-256 为 `2c31b4bc15e614099626bf80cac4b671f2ddba775a5cac5419f1161c65588205`。解压后，用 `c/tests/compare.ps1 -CorpusPath` 指向 `retained/inputs` 或 `random/inputs` 可复跑相应的逐步对照。
