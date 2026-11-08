# Go/C 差分重放

在仓库根目录打开 PowerShell。默认使用工作区的 Go SDK 和 PATH 中的 GCC，也可以传入 `-Go`、`-CC` 和 `-CFlags`。

```powershell
.\c\tests\compare.ps1
.\c\tests\compare.ps1 -CorpusPath .\c\fuzz\corpus
.\c\tests\compare.ps1 -CorpusPath .\c\fuzz\corpus\bfs1
```

默认命令执行 `scenarios.txt` 中的固定场景和 `snapshot.c` 中的快照回归测试。`-CorpusPath` 接收文件或目录，可用逗号传入多条路径。目录中的文件会逐个运行。每个输入使用 libFuzzer 的同一编码，最多执行 64 个两字节指令，忽略落单的字节。

语料模式用 C 调度器执行 C 侧。Go 侧独立解码并调用 HW5 的消息、计时器和本地命令入口。每一步逐行比较实际操作、输入消息、有序后继及其出站消息、三个节点的状态和完整的有序网络队列。比较保留重复消息及出现次序。节点哈希计算把进程相关的计时器指针归一为 `nil`，同时单独比较计时器是否存在。

发现差异时，脚本会打印原始输入路径、从零开始的步号和 Go、C 两侧的第一条差异。把该输入单独传给 `-CorpusPath` 即可重放。

## 批量随机差分

```powershell
.\c\tests\run_random.ps1 -Count 4096 -Seed 6863
```

脚本生成并逐个对比全部输入。约一半是 1–64 步的新字节序列，另一半来自三个初始种子，各随机做 1–6 次替换、插入、删除或交换操作。生成器按原始字节排除重复输入，同一随机种子、数量和初始种子内容可以重建这批文件。每次运行保存 `inputs`、`campaign.json` 和 `replay.log` 到工作区的 `.tools\paxos-diff`。将该次运行的 `inputs` 路径传给 `-CorpusPath` 可重新比较全部输入。
