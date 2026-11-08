# Part A 的 C Paxos

首轮 C 核心是 Git 标签 `paxos-c0`（`c7c6e1c3cc3ce7a5c52aaa467b50ffb1f9109a98`）。修复快照寿命的版本是 `paxos-c1`。[Part A 实验报告](PART_A_REPORT.md) 说明方法和结果，[BEHAVIOR.md](BEHAVIOR.md) 对照 Go 字段和状态转换，[TRANSLATION.md](TRANSLATION.md) 记录移植过程。

## 给验证程序调用的接口

核心由 `paxos.h`、`paxos.c`、`hash.c` 组成，可作为 C11 源文件与调用方一起编译。常用接口如下。

| 操作 | 接口和返回内容 |
| --- | --- |
| 初始化 | `paxos_new_server()` 接收有序成员地址、本机下标和初始候选值。 |
| 节点收到消息 | `paxos_message_handler()` 返回 0 到 2 个后继，按 Go 顺序排列。存在推进和等待两个后继时，推进在前。输入节点保留原状态。 |
| 触发计时器 | `paxos_trigger_timer()` 返回重试后继。计时器为空时，返回带 `is_nil` 标记的空列表。 |
| 本地提议 | `paxos_send_command()` 原地更新节点，通过输出参数交出本步发出的消息。 |
| 读取状态、取消息 | `PaxosServer.attribute` 可用于当前步骤的读取。跨步骤保留状态时，调用 `paxos_server_attribute(server, &snapshot)`，用完后调用 `paxos_server_attribute_free(&snapshot)`。对选中的后继调用 `paxos_handler_response()` 会取出并清空出站列表。 |
| 释放对象 | 用 `paxos_message_list_free()` 释放已取出的列表，用 `paxos_server_free()` 或 `paxos_successors_free()` 释放所持节点。 |

节点和快照借用成员数组及地址和值的字节，调用方应让这些数据一直存活到引用它们的对象和消息都用完。快照独立持有应答标记。后继独立持有应答标记及出站列表。需要长期持有某个后继时，可转移该结构及其所有权，然后将原槽置零再释放其余后继。

初始 fuzzing 的 [调度器](fuzz/schedule.h) 可以单独编译，暴露三个节点、待处理消息队列、合法事件解码和单步接口。其他驱动也可以直接调用核心，用独立队列和断言选择消息与后继。差分观察应逐字段读取状态和消息。Go 的 `Equals` 会省略部分字段，含计时器的原始节点 hash 也依赖进程地址。

## 构建和运行

在仓库根目录用 PowerShell 执行。第一条用 Go 参考端和 GCC 复跑固定场景。第二条使用工作区便携版 LLVM-MinGW，运行 ASan/UBSan 场景回放和 libFuzzer。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\c\tests\compare.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\c\tests\compare.ps1 -CorpusPath .\c\fuzz\corpus
powershell -NoProfile -ExecutionPolicy Bypass -File .\c\fuzz\run.ps1 -Runs 100000 -Seed 1
```

Go 可从工作区的 `.tools\go\bin\go.exe` 或 `PATH` 查找，GCC 默认从 `PATH` 查找。Windows Clang 的目录可用 `-LlvmBin` 指定。种子格式、Linux 构建及失败文件回放见 [fuzz/README.md](fuzz/README.md)。
