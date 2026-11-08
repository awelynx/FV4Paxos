# HW5 Go Paxos 的行为基线

本说明以 Git 提交 `848d787260c3ac498e53ba023541c846dd774281` 的 `base/pkg/paxos` 为准。该实现把一台机器的 proposer、acceptor 和 learner 放在一个 `Server` 里，管理一次共识。模拟器在 `base/pkg/base`，消息交付和计时器触发是显式事件。`backup/src/paxos` 是另一套实现。

## 节点状态与初始值

| 字段 | `NewServer` 初值 | 用途 |
| --- | --- | --- |
| `peers`、`me` | 构造参数 | 有序成员地址列表和本机下标。`Address()` 返回 `peers[me]`。 |
| `n_p` | `0` | 本节点承诺的轮次下限。 |
| `n_a`、`v_a` | `0`、`nil` | 上次接受的轮次和值。收到 Decide 也会写 `v_a`。 |
| `agreedValue` | `nil` | 本节点已学习的值。 |
| `proposer.N`、`Phase`、`SessionId` | `0`、`""`、`0` | 本机发起的轮次、当前阶段和本机会话计数。阶段依次为 `propose`、`accept`、`decide`。 |
| `proposer.N_a_max`、`V` | `0`、`nil` | 当前 Prepare 阶段见过的最大已接受轮次和本轮打算提交的值。 |
| `proposer.InitialValue` | 构造参数 `proposedValue` | 每次开始新轮时恢复的候选值，可为 `nil`。 |
| `proposer.SuccessCount`、`ResponseCount`、`Responses` | `0`、`0`、长度为 `len(peers)` 的全 `false` 数组 | 当前阶段的成功回复数、不同发送者的回复数和去重标记。 |
| `timeout` | 非 `nil` 的空 `TimeoutTimer` | 是否有可触发的计时器。`RemainingTime()` 为 `0`，`Wait()` 无状态变化。 |
| `CoreNode.Response` | `nil` | 本次操作产生的出站消息，和协议字段分开保存。 |

`copy()` 复制协议字段，共用成员列表和计时器指针。它新建长度为 `len(peers)` 的 `Responses`，逐项复制原标记，未填的尾部为 `false`。若手动构造的原数组长于成员列表，复制时会越界。`interface{}` 的赋值保留动态值和类型。副本的 `CoreNode.Response` 为 nil。`MessageHandler()` 和 `TriggerTimer()` 在副本上构造后继，每个后继有自己的出站消息。`CoreNode.HandlerResponse()` 取走出站消息并把该列表置为 nil。`Attribute()` 返回 `ServerAttribute` 的值，其中切片和指针仍沿用原引用。

## 消息字段

所有消息都有 `From()` 和 `To()`。每次广播都按 `peers` 顺序逐个发送，包括本机地址。单播回复的发送者为原请求的 `To()`，接收者为原请求的 `From()`。

| Go 类型 | 地址之外的字段 | 来源与用途 |
| --- | --- | --- |
| `ProposeRequest` | `N`, `SessionId` | 开始新轮时广播，作用为 Prepare。 |
| `ProposeResponse` | `Ok`, `N_p`, `N_a`, `V_a`, `SessionId` | 回复 Prepare。`N_p`、`N_a`、`V_a` 是处理请求前的快照，`SessionId` 来自原请求。 |
| `AcceptRequest` | `N`, `V`, `SessionId` | 获得 Prepare 多数后广播。 |
| `AcceptResponse` | `Ok`, `N_p`, `SessionId` | 回复 Accept。`N_p` 是处理请求前的快照，`SessionId` 来自原请求。 |
| `DecideRequest` | `V`, `SessionId` | 获得 Accept 多数后广播。该消息没有轮次字段。 |
| `DecideResponse` | `Ok`, `SessionId` | 源码声明了此类型及其 hash/equality 方法。协议处理器收到它时产生零个后继。 |

## 本地操作

### `StartPropose()`

1. 如果 `InitialValue == nil`，立即返回。
2. 取 `N = n_p + 1`，`SessionId = SessionId + 1`，阶段设为 `propose`。每台机器独立计算这两个编号，因此不同 proposer 可以使用相同的 `N` 和 `SessionId`。
3. 将 `V` 恢复为 `InitialValue`，清零 `N_a_max`、两个计数和所有回复标记。
4. 广播 `ProposeRequest`，追加到当前 `Response`。发起动作只改 proposer 字段。承诺 `n_p` 要等节点处理相应请求才可能更新。

### `SendCommand(state, command)`

只有动态类型为 `ProposeCommand` 的值会被处理。它直接修改调用者的 `InitialValue`，调用 `StartPropose()`，再用 `HandlerResponse()` 把出站消息转交给 `state.Receive()`。`ProposeCommand{Value: nil}` 会清空 `InitialValue`，随后 `StartPropose()` 提前返回。这个入口直接修改当前节点，并通过 `Receive()` 更新网络部分的 hash。若该节点已经注册在 `State` 里，节点部分的缓存 hash 不会随这次修改重算。

### `NextTimer()` 和 `TriggerTimer()`

`NextTimer()` 把 `timeout` 作为 `base.Timer` 返回。即使指针为 nil，Go 接口仍有动态类型 `*TimeoutTimer`。模拟器通过 `base.IsNil()` 检查指针。若 `timeout == nil`，`TriggerTimer()` 产生零个后继。否则复制节点并在副本上调用 `StartPropose()`，产生一个后继。`InitialValue == nil` 时这个后继没有新的协议动作或出站消息。若 `InitialValue` 有值，即使 `agreedValue` 已设置也会开始新轮。判断以实际实现为准。

## 收到消息后的转换

| 输入 | 条件 | 后继状态变化 | 出站 |
| --- | --- | --- | --- |
| `ProposeRequest` | `N > n_p` | `n_p = N` | `ProposeResponse(Ok=true)`，携带更新前的 `N_p`、`N_a`、`V_a`。 |
| `ProposeRequest` | `N <= n_p` | 无协议字段变化 | `ProposeResponse(Ok=false)`，携带原 `N_p`、`N_a`、`V_a`。 |
| `AcceptRequest` | `N >= n_p` | `n_p = N`、`n_a = N`、`v_a = V` | `AcceptResponse(Ok=true)`，携带更新前的 `N_p`。 |
| `AcceptRequest` | `N < n_p` | 无协议字段变化 | `AcceptResponse(Ok=false)`，携带原 `N_p`。 |
| `DecideRequest` | 所有收到的此类请求 | `agreedValue = V`、`v_a = V`。`n_p`、`n_a`、proposer 和计时器保留当前值。 | 无。 |

上表每项都有一个后继。Prepare 和 Accept 请求用本节点的承诺轮次判断，`SessionId` 只被回显。Decide 请求的处理不检查会话、轮次、旧决定或多数证据。相同轮次的第二条 Accept 请求也可满足 `N >= n_p` 并重写 `v_a`。这些都是需要先保留在行为基线、再用合法操作验证的转换。

### 处理 `ProposeResponse` 或 `AcceptResponse`

1. 只在回复类型匹配当前阶段且 `SessionId` 相同的情况下计数。错阶段或错会话均返回一个无协议字段变化、无出站消息的副本。
2. 用 `serverIndex(From())` 在 `peers` 中查找发送者。该发送者已计数时返回一个无变化的副本。第一次回复使 `ResponseCount` 加一并设置标记，`Ok == true` 再使 `SuccessCount` 加一。拒绝同样占用该发送者在当前阶段的标记。
3. 对成功的 `ProposeResponse`，只有 `N_a > N_a_max` 才更新 `N_a_max` 和 `V = V_a`。相同轮次保留先前选中的值。两类回复都携带 `N_p`，proposer 的计数、选值和重试代码均不读取它。
4. 多数门槛是 `len(Responses)/2 + 1`，按整数除法计算。未达多数时只返回一个等待后继，它保留累计计数和标记，即使所有回复都已到齐。
5. 新回复使成功数达到或保持在多数时，后继 `0` 进入下一阶段，清零两个计数和标记，保留本轮的 `N`、`SessionId`、`N_a_max`、`V` 和 `InitialValue`。从 `propose` 进入 `accept` 时广播 `AcceptRequest`，从 `accept` 进入 `decide` 时广播 `DecideRequest`。如果 `ResponseCount != len(Responses)`，再返回后继 `1`，继续停在当前阶段等待，保留刚计入的回复且不发送消息。

进入 proposer 的 `decide` 阶段只产生广播。学习发生在某个节点收到 `DecideRequest` 时，包含 proposer 收到发往自己的那条广播。未知消息类型产生零个后继。阶段和会话匹配时，成员列表之外的回复发送者会让 `serverIndex()` 返回 `-1`，Go 随后在读取 `Responses[-1]` 时 panic。

## 模拟器的操作和边界

- `State.Receive()` 将出站消息追加到网络；`UpdateNode()` 替换目标节点并取走后继的出站消息。`State.HandleMessage(index, true)` 为每个节点后继分别复制全局状态、放入出站消息，再消费原输入。消费使用末尾元素覆盖被删位置，所以网络数组下标会变化。`HandleMessage(index, false)` 在网络中保留原输入，以便之后再次交付。后继数组保留处理器返回的分支顺序。
- `NextStates()` 为每条待交付消息枚举下一步，最后按节点加入顺序枚举计时器。自发自收的消息只枚举正常交付。其他消息先判断目的地是否存在及接收方阻断列表是否包含发送者，不能到达时生成移除输入的对应事件；可以到达时，按配置额外枚举丢包、正常交付或保留输入的重复交付。`RandomNextState()` 从网络消息和有计时器的节点中抽取动作，其消息处理统一走可达性及丢包、重复选项，即使发送者与接收者相同。
- 一条可复用的轨迹可记录 `timer(node)`，或记录待处理消息的完整字段、重复消息的标识、是否消费和所选后继。`FindPath()` 可从场景的终态还原事件序列。`Event` 只存事件类型和消息或计时器，要区分推进、等待分支还需检查路径上的后继状态。
- 输入域需固定成员地址列表、有效的本机下标和每个回复发送者在成员列表中的身份。Go 的轮次及会话使用有符号 `int`，位宽由平台决定。Go 的有符号溢出语义和 C 的有符号溢出语义不同，跨语言用例的轮次与会话范围应显式注明。
- `nil` 接口值、整数 `0`、空字符串、带类型的 nil 指针是不同情形。`StartPropose()` 用直接的 `== nil` 判断接口值。`Server.Equals()` 和含值的消息比较依赖 Go 接口相等语义，同一动态类型的 slice/map/function 等不可比较值可能导致 panic。记录首批回放所选值域和空值表示。

## Hash、相等和差分观察

`base.Hash(prefix, value)` 使用 Go 的 `fnv.New64()`（FNV-1，64 位），先写入前缀，再写入 `fmt.Sprintf("%v", value)`。`Server.Hash()` 用 `paxos` 前缀及整个 `ServerAttribute`。消息按类型使用 `propose-request`、`propose-response`、`accept-request`、`accept-response`、`decide-request` 或 `decide-response` 前缀及解引用后的完整消息结构。`State` 维护节点和网络消息 hash 的无符号累加值，对两者的 8 字节大端表示依次执行 FNV-1。`State.Equals()` 先检查数量和这两项累加值，再按地址比较节点，按消息 hash 稳定排序后逐项比较网络。

`Server.Equals()` 比较 `me`、`n_p`、`n_a`、`v_a`、计时器是否为 nil，以及 proposer 的 `N`、`Phase`、`N_a_max`、`V`、`InitialValue`、两个计数和 `Responses` 标记。它省略了 `peers`、`agreedValue`、`SessionId` 和出站队列。`ProposeResponse.Equals()` 省略 `N_p`。对应的 Go hash 仍包含这些结构体字段，`CoreNode.Response` 除外。Go 的原始 hash 值还依赖 Go 的格式化表示。跨语言逐步对比应比较完整的规范化协议字段、决定值、分支和实际出站消息，保留消息重复次数。

`State.Send()` 和直接追加到 `State.Network` 的代码都绕过了 `Receive()` 的 hash 更新。部分测试用直接追加的方式设置初始网络。比较轨迹时可读实际待交付消息，记录传递了哪个消息及其全部有效字段。

## 对照已有测试

- `TestUnit` 手工交付各阶段的消息并检查后继。它的 `startServers` 辅助函数直接构造节点，计时器为 nil。其消息和节点断言依赖上述 `Equals()`，因此对比时仍要独立检查 `N_p`、`agreedValue` 和 `SessionId` 等字段。
- `TestBfs1` 使用三个节点，`s1` 提议 `"v1"`，`s2`、`s3` 的初始候选为 nil。在禁用丢包和重复交付的配置下，从深度 `0` 查找到深度 `10`，要求至少一个节点学习到值，成功时打印路径。运行入口为 `base` 目录中的 `go test ./pkg/paxos -run '^TestBfs1$' -count=1 -v`。
- `TestBasic` 和 `TestBasic2` 用随机漫步，成功时打印路径。`TestBasic2` 在 `s1` 的 `"v1"` 之外给 `s2` 初始值 `"v2"`。这两个测试的函数会在随机搜索未成功时直接结束。协议分析应单独核对具体路径、决定和步数范围。

本次运行中，`TestUnit` 和 `TestBfs1` 通过。下表是 `TestBfs1` 输出的一条实际路径。所有消息的 `SessionId` 均为 `1`，含 `N` 的请求的 `N` 均为 `1`，含提议值的 Accept/Decide 请求的值均为 `"v1"`。每次交付都消费原消息。

| 步 | 动作 | 关键观察 |
| --- | --- | --- |
| 1 | 触发 `s1` 的 timer | `s1` 发出三个 `ProposeRequest`。 |
| 2 | `ProposeRequest` `s1 → s1` | `s1.n_p = 1`，回复 `Ok=true, N_p=0`。 |
| 3 | `ProposeResponse` `s1 → s1` | `s1` 记一个成功回复。 |
| 4 | `ProposeRequest` `s1 → s3` | `s3.n_p = 1`，回复 `Ok=true, N_p=0`。 |
| 5 | `ProposeResponse` `s3 → s1` | 取后继 `0`，进入 `accept` 并广播。 |
| 6 | `AcceptRequest` `s1 → s2` | `s2` 接受 `"v1"`，回复 `Ok=true, N_p=0`。 |
| 7 | `AcceptResponse` `s2 → s1` | `s1` 记一个成功回复。 |
| 8 | `AcceptRequest` `s1 → s3` | `s3` 接受 `"v1"`，回复 `Ok=true, N_p=1`。 |
| 9 | `AcceptResponse` `s3 → s1` | 取后继 `0`，进入 `decide` 并广播。 |
| 10 | `DecideRequest` `s1 → s2` | `s2.agreedValue = "v1"`。 |

## C 版的接口和取值范围

`paxos.h` 的 `PaxosServer` 保留出站队列和 `ServerAttribute` 的区分。节点、成员列表、proposer 的各项计数和标记、已接受值、决定值及计时器都可直接观察。消息的标签、地址和会话号是共同字段，各消息独有的字段放在对应的 union 成员中。

| Go 表示 | C 表示 |
| --- | --- |
| amd64 平台的 `int` | `int64_t`。递增在最大值处显式回绕，保持 Go 的运算结果。 |
| `string` 和 `base.Address` | 长度加字节指针，按字节比较。作为提议值时分别保留动态类型标签。 |
| 值字段的 `interface{}` | `PaxosValue` 支持 nil、string、base.Address、int 和 bool，覆盖 HW5 场景用到的值。空字符串、整数 0、false 和 nil 各自独立。Go 的其他动态类型、带类型的 nil 和不可比较值在这个 C 接口的值域之外。 |
| proposer 的阶段字符串 | `PaxosPhase` 的四种状态对应空串、`propose`、`accept` 和 `decide`。 |
| 节点和消息切片 | 显式长度。成员数组和地址、值的字节由调用方持有，节点各自拥有回复标记和出站队列。 |

`paxos_message_handler()` 和 `paxos_trigger_timer()` 返回按 Go 顺序排列的后继。调用方选中后继，用 `paxos_handler_response()` 取出它的出站队列，然后将消息交给外部模拟器。通过 `paxos_send_command()` 发起提议时，输出参数中的消息列表承担 Go 调用 `State.Receive()` 的交接作用。调用方负责释放取出的消息列表和用完的节点。源实现的越界索引由 `PAXOS_PANIC` 状态报告，分配失败由 `PAXOS_NO_MEMORY` 报告。

C 端复现了支持值域的消息 hash 和节点 hash 的字段及格式。计时器存在时，节点 hash 含当前进程的指针地址。差分回放比较计时器是否存在，节点的其余可观察字段逐项比较。

C1 的 `paxos_server_attribute(server, &snapshot)` 返回持有独立应答数组的快照，供调用方跨步骤读取。调用方保留成员地址和提议值字节的存储，最后用 `paxos_server_attribute_free()` 释放快照自己的数组。

`PaxosSuccessors.is_nil` 区分禁用计时器时的 nil 后继列表和忽略未知消息时的非 nil 空列表。

从仓库根目录运行下面的 PowerShell 命令。它用同一份操作记录执行 Go 原版和 C 版，逐步比较所有候选后继及它们的出站消息，并报告第一处差异。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\c\tests\compare.ps1
```
