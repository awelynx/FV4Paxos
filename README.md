# Paxos 项目 Part A 交接

这里是 Yian Fan 的 Go 到 C 移植、场景测试、fuzzing 和 Go/C 行为对照成果。

**先看 [两页英文报告](交接资料/Part-A-Report.pdf)。** 报告说明方法、模型信息、C0 的问题、C1 的修复及实测结果。

## 文件入口

| 路径 | 内容 | 谁需要 |
| --- | --- | --- |
| base/pkg/paxos/ | HW5 的 Go 原版 Paxos 和已有测试 | Yuxuan、需要核对原版行为的组员 |
| base/pkg/base/ | Go 的节点、消息和计时器模拟器 | 对照测试和模型搭建 |
| c/paxos.h、c/paxos.c、c/hash.c | C1 的接口、协议核心和哈希 | Shurong、Yuxuan |
| c/tests/ | 同一输入分别运行 Go/C 的脚本及回归用例 | Yuxuan、所有复跑者 |
| c/fuzz/ | 合法事件调度器、libFuzzer 入口及三个初始种子 | Shurong、Yuxuan |
| 交接资料/ | 英文报告、实测日志和完整回放输入 | 教授、所有组员 |
| backup/ | 原仓库中保留的 HW2–HW4 课程备份 | 早期课程代码参考 |

更详细的方法与记录在 [中文实验报告](c/PART_A_REPORT.md)、[行为分析](c/BEHAVIOR.md)、[移植记录](c/TRANSLATION.md) 和 [结果记录](c/RESULTS.md)。

## 先跑一次

在仓库根目录打开 PowerShell，确认 Go 和 GCC 在 PATH 中，运行下面的命令。

~~~powershell
& .\c\tests\compare.ps1
~~~

预期结果是 6 个场景、75 步、642 行 Go/C 记录一致，以及快照回归通过。可用 -Go 和 -CC 指定可执行文件路径。

下面的命令重新生成并比较全部 4,096 个随机输入。

~~~powershell
& .\c\tests\run_random.ps1 -Count 4096 -Seed 6863
~~~

复跑已保存的输入时，先解压 [扩展实验与输入](交接资料/测试证据/扩展实验与输入.zip)，再将其中的 retained/inputs 或 random/inputs 路径交给 compare.ps1 -CorpusPath。构建 sanitizer 和 libFuzzer 的命令见 [fuzzing 说明](c/fuzz/README.md)。

## C0、C1 与交接

- paxos-c0 标签固定最初的 C 版本，提交 c7c6e1c。
- paxos-c1 标签固定快照所有权修复，提交 b2e0161。当前工作树使用该核心和后续测试脚本。
- 上面的命令默认验证 C1。C0 的快照接口与 C1 不同，不能直接替换后沿用当前快照回归测试。
- Shurong 可以从 C1 接口及事件调度器接入静态分析和 CBMC，另行定义独立的协议断言。
- Yuxuan 可以使用 Go 原版、回放脚本和归档输入继续做差分与反例回放。独立 AI 审查的上下文应只包含约定的代码和规格。

C1 的状态快照拥有自己的应答数组，使用后调用 paxos_server_attribute_free()。成员地址和提议值字节由调用方保持存活。

## 结果范围

六轮 libFuzzer 共执行 1,000,000 次 C 端输入。Go/C1 对照通过 1,027 份保留语料和另行生成的全部 4,096 份随机输入。主要配置为三节点、一次共识、两个候选值，每个输入至多 64 步。逐步一致性结论覆盖已比较的输入。

移植由 OpenAI Codex 的 GPT-6 系列代理直接编写，精确部署标识未记录。GCC、Clang、Go 工具链和 libFuzzer 用于构建及验证。
