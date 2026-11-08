# 用 libFuzzer 运行 C Paxos

`fuzz.c` 提供 `LLVMFuzzerTestOneInput`。`schedule.h` 暴露三节点的调度状态、按输入解码合法事件和执行单步的接口。初始状态与 HW5 的 `TestBfs1` 相同，`s1` 的初值是 `v1`，`s2` 和 `s3` 的初值是 `nil`。本地命令可以让任意节点提出 `v1` 或 `v2`。整个运行使用同一次共识。

## 输入和事件

每两字节表示一步，分别是操作码和选择器。每个输入最多执行 64 步，末尾不成对的字节会被忽略。操作码对 6 取余后决定事件类型。

| 余数 | 操作 |
| --- | --- |
| 0 | 送达一条待处理消息，并消费这次发送 |
| 1 | 送达一条远程消息，并保留这次发送供后续重复送达 |
| 2 | 丢弃一条远程消息 |
| 3 | 触发节点计时器 |
| 4 | 在节点上提出 `v1` |
| 5 | 在节点上提出 `v2` |

选择器对候选数量取余。网络事件按当前队列顺序选择一条实际发送的消息，消息内容由协议核心产生。没有符合条件的消息时，改为触发由同一选择器选中的计时器。本地消息只能正常送达。队列按 HW5 的顺序先追加输出，再用最后一项替换被消费的消息。内容相同的两次发送仍是独立的队列项。若协议返回两个后继，操作码除以 6 的整数商为奇数时选第二个，为偶数时选第一个。只有一个后继时直接采用它。

检查覆盖队列、消息地址、出站消息的提取、节点状态的存储和应答计数。协议安全性质的检查属于独立实验。

## Windows PowerShell 构建和重放

从仓库根目录运行。脚本默认使用工作区 `.tools\llvm-mingw-20261104-ucrt-x86_64\bin`，可通过 `-LlvmBin` 指定已安装的 [LLVM-MinGW UCRT x64](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261104) 工具链目录。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\c\fuzz\run.ps1 -Runs 100000 -Seed 1
powershell -NoProfile -ExecutionPolicy Bypass -File .\c\fuzz\run.ps1 -InputFile .\c\fuzz\corpus\bfs1
```

Windows GNU 目标使用显式的 Clang 覆盖率插桩和 libFuzzer 运行库。脚本以 ASan 和 UBSan 构建核心和调度器，并在正常运行前用相同 sanitizer 编译配置回放固定场景。每轮创建新的 `.tools\paxos-fuzz\<运行号>` 目录，保存日志、生成语料和失败输入。失败时，将第二条命令的输入文件改为该轮 `artifacts` 目录里的文件。一次运行的实测结果见 [RESULTS.md](../RESULTS.md)。

## Linux 构建和重放

在仓库根目录使用带 libFuzzer、ASan 和 UBSan 运行库的 Clang。以下为 Bash 构建示例，生成物放在仓库外。需要独立的初轮结果时，每次使用新的语料目录。

```bash
mkdir -p ../.tools/fuzz-run/corpus
clang -std=c11 -O1 -g -fno-omit-frame-pointer \
  -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all \
  c/paxos.c c/hash.c c/fuzz/schedule.c c/fuzz/fuzz.c \
  -o ../.tools/fuzz-run/paxos_fuzz
../.tools/fuzz-run/paxos_fuzz ../.tools/fuzz-run/corpus c/fuzz/corpus \
  -max_len=128 -runs=10000 -seed=1 -artifact_prefix=../.tools/fuzz-run/
```

libFuzzer 将新增输入写入第一个语料目录。单文件参数按原顺序重放。将下面的文件路径换成一次运行产生的失败输入即可复现。

```bash
../.tools/fuzz-run/paxos_fuzz c/fuzz/corpus/bfs1
```

| 初始输入 | 步数 | 场景 |
| --- | ---: | --- |
| `bfs1` | 10 | 重放 HW5 的已捕获路径，`s2` 学到 `v1` |
| `competing` | 20 | 两个提议者、消息重复和丢弃、过期应答、等齐后进入 Accept |
| `postdecision` | 15 | 在 `bfs1` 路径之后送达决定、触发计时器、再次提议 |
