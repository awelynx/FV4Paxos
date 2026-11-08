# Part A 首轮验证结果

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

随机阶段检查 C 运行时和调度器的表示约束。Go/C 一致性结论限于固定回放的 75 步。按已确认的版本规则，C1 等确认并复现移植差异后建立。
