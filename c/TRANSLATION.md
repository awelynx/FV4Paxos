# Go → C 移植记录

本记录追溯最初交付的 Paxos C 移植，供 Work Distribution Part A 追踪 C0、C1 和后续验证。Go 基线是 Git 提交 `848d787260c3ac498e53ba023541c846dd774281` 的 `base/pkg/paxos`。其中 `base/` 与最初导入 HW5 的提交 `c2f4c1b64fc83f2c704a20209fc3ce51a33980ed` 一致。Go 行为和 C 数据映射见 [BEHAVIOR.md](BEHAVIOR.md)。

## A1 移植来源和版本

| 版本 | 对应产物 | 版本依据 |
| --- | --- | --- |
| Go 基线 | `base/pkg/paxos/` 及所需的 `base/pkg/base/` 接口 | `848d787260c3ac498e53ba023541c846dd774281`。 |
| C0 | 第一轮已交付的 `c/paxos.h`、`c/paxos.c`、`c/hash.c` | 本地 Git 标签 `paxos-c0`，提交 `c7c6e1c3cc3ce7a5c52aaa467b50ffb1f9109a98`。该提交还固定了当时的行为分析和差分回放。 |
| C1 | 修复观察接口的快照寿命 | 本地 Git 标签 `paxos-c1`。该修复源自实际的 Go/C 观察行为差异。 |

最初的用户指令原文如下。

> 然后你检查一下，需要翻译的部分的go的代码，将这个代码行为完全分析出来，比如state分析。然后分析完将这个go的代码转换为C，要记住，不需要优化，要保证C代码忠实的还原Go代码的所有行为，包括输入输出以及内部的Var等都尽量保证一致，只用翻译proposal中需要的部分

用户同时提供了项目交接说明，其中指定复用 HW5 状态机、按显式事件逐步比较，并保留 AI 输出与人工修改的记录。OpenAI Codex 桌面应用中的 AI 代理直接编写了 C 移植，模型信息可确认到 GPT-6 系列。项目记录没有精确部署标识、逐子任务模型标识、未发表的模型原始输出或全量提示词导出。代码编写依据是原版 Go 源码和逐操作分析。Go、GCC、Clang 和 libFuzzer 用于运行、编译与验证。

### 生成过程和同轮修订

1. Codex 先检查 `server.go`、`message.go`、`timer.go`、`command.go` 和模拟器相关接口，记录默认值、状态转换、多个后继的顺序、计数规则、出站队列及 `Hash`/`Equals` 的行为。
2. Codex 生成 `paxos.h` 作为接口，`paxos.c` 实现节点和消息处理，`hash.c` 实现所支持值域的 hash。首轮交付的 C 表示为 64 位有符号轮次和会话号、有标签的值及消息、显式长度的字节串和数组。网络与事件调度由调用端承接。实现保留 Go 的推进和等待分支、回复中的旧 `N_p`、已学习后仍可触发的计时器，以及 Decide 写入的原行为。
3. 同一轮生成过程中，Codex 加入 `PaxosSuccessors.is_nil`。Go 在计时器禁用时返回 nil 后继切片，在忽略未知消息时返回非 nil 空切片。两者长度同为零，单独保留标记才能在 C 输出中区分。
4. 同一轮生成过程中，Codex 补了消息列表分配的容量检查，使分配大小落在 `size_t` 能表示的范围内。容量超限走 `PAXOS_NO_MEMORY` 路径。这项修改处理 C 内存表示的边界，正常范围内消息及状态的转换规则沿用 Go。

步骤 3、4 是 Codex 在最初交付前进行的修订，已经计入 C0 的范围。Go 原版也能复现的协议行为继续记录在行为基线中。

### C1 的确认和修复

独立复核发现，Go 的 `Attribute()` 返回值含有指向旧应答数组的切片。节点开启新一轮后，持有旧快照的调用方仍可读取它。C0 返回的结构含一个指向活节点应答数组的裸指针，开始新轮会释放这块内存，随后读取旧快照会被 ASan 报告为释放后使用。

Codex 在 `paxos.c` 和 `paxos.h` 增加快照自身的应答数组所有权，保留了 nil 和非 nil 空数组的区别。`paxos_server_attribute(server, &snapshot)` 通过输出参数返回快照和分配状态，调用方用 `paxos_server_attribute_free(&snapshot)` 释放数组。新签名取代了 C0 的结构体直接返回方式。修复是观察接口的内存寿命调整，后续运行结果见 [Part A 报告](PART_A_REPORT.md)。

## A2 第一轮编译和回放证据

原 Go `TestUnit` 和 `TestBfs1` 均通过。`TestBfs1` 在三个节点的配置下找到一条十步路径，终态中有一个节点学到 `"v1"`。该路径及后续计时器与命令操作、重复与过期回复、等待分支、一节点和四节点多数、已有接受值的继承被整理进 `tests/scenarios.txt`。

在仓库根目录运行：

```powershell
& .\c\tests\compare.ps1
```

`compare.ps1` 用 Go test overlay 运行 Go 参考端，并用 `-std=c11 -Wall -Wextra -Werror -pedantic` 编译 C 核心与回放程序。Windows amd64 下使用 Go 1.27.3 和 GCC 15.2.0 复跑的输出为：

```text
Go/C traces match for 5 scenarios, 56 steps and 480 trace lines.
```

该计数包含两种零后继输出的 `EMPTY` 边界对照。比较逐步覆盖可观察的协议字段、实际消息和候选后继。结论限于这些操作记录；ASan/UBSan 的运行依据以对应工具、命令、版本和结果为准，普通编译与回放计数单独保留。

## A3 Fuzzing 记录口径

首轮 libFuzzer 运行的 C 版本、命令、预算和输出见 [RESULTS.md](RESULTS.md)。对触发故障的输入，保存原始字节和重现命令，附上能从输入还原的事件序列，便于区分 C 内存错误、实现行为差异和协议违规。
