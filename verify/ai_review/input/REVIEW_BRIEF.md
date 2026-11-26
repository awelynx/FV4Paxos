# Review brief

You are reviewing a C implementation of the core of a single-decree Paxos node.
The files in this directory are everything you are given:

- `paxos.h`, `paxos.c`: node state, message handlers, timer and proposal logic.
- `hash.c`: hashing helpers.

## How the code is driven

An external scheduler owns the network and calls the node functions. One call
is one atomic step.

- There are three nodes, `s1`, `s2`, `s3`, one consensus instance, and two
  possible application values, `"v1"` and `"v2"`. A node may start with a
  proposed value or with none.
- The scheduler keeps a pool of pending messages. It may deliver any pending
  message to its destination (`paxos_message_handler`), deliver a message
  while keeping a copy in the pool (duplication), or drop a message.
  Duplication and dropping apply only to messages whose sender and receiver
  differ; a message a node sends to itself is delivered exactly once.
- The scheduler may fire a node's timer at any time (`paxos_trigger_timer`),
  and may submit a new proposal to a node (`paxos_send_command`).
- A handler can return up to two successor node states. The scheduler picks
  one of them; the messages in the chosen successor's outbox are added to the
  pool.
- Messages are never forged or corrupted. Nodes do not crash or lose state.

## Properties the code is supposed to satisfy

| Id | Property | Statement |
| --- | --- | --- |
| Q1 | C safety | No out-of-bounds access, invalid pointer use, use after free, or signed integer overflow. |
| Q2a | Chosen agreement | At most one value is ever chosen. A value v is chosen when a majority of nodes have each accepted the same (proposal number, v) in response to an AcceptRequest. |
| Q2b | Learned agreement | All nodes whose `agreed_value` is set hold the same value. |
| Q3 | Validity | Every accepted, chosen or learned value was proposed by some node, and is not nil. |
| Q4 | Decision stability | Once a node's `agreed_value` is set it never changes and is never cleared. |
| Q5a | Learning certificate | When a node learns v, v has already been chosen. |
| Q5b | Broadcast certificate | When a proposer sends DecideRequest(v) in a round with proposal number b, a majority has accepted (b, v). |
| Q6 | Deadlock freedom | A state that has not reached a decision always has some enabled event. |
| Q7 | Liveness | If eventually only one proposer keeps timing out and messages among a majority are eventually delivered, all nodes eventually learn a value. |
| Q8 | Livelock | Identify whether retries or competing proposers can go on forever without any node learning. |

## What to produce

Write `../output/REPORT.md` with a numbered list of at most 15 hypotheses.
A hypothesis is either a suspected defect or an assertion you believe should
hold and is worth checking. For each one give:

1. The property id it concerns.
2. The exact location in the code (function and line).
3. A concrete scenario: the sequence of scheduler steps that would expose it.
4. An executable check: a small C test under `../output/tests/` that links
   against the three source files here and either demonstrates the problem or
   exercises the assertion. Build with
   `clang -std=c11 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined`.
5. The outcome after you ran the check: `confirmed`, `refuted`, or
   `not run`, with the command and the relevant output.

Also list behaviours that look unusual for Paxos but that you could not show
to violate any property above.

## Rules

- Read only the files in this directory. Do not open any other file or
  directory on this machine, and do not search the web for this code.
- Write only under `../output/`.
- Do not modify the three source files. Tests may include them or link them.
- Report what you actually ran. A claim without a run is `not run`.
