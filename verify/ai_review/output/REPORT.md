# Review report: single-decree Paxos core (`paxos.h`, `paxos.c`, `hash.c`)

## Result in brief

- 15 hypotheses raised. **9 confirmed, 6 refuted, 0 not run.**
- No violation of the safety properties Q1, Q2a, Q2b, Q3, Q4, Q5a, Q5b was
  found. Every suspected safety defect (hypotheses 1 to 6) was searched for
  and not exhibited. That is a bounded search, not a proof; the bounds are in
  the section "Shared check E".
- The confirmed hypotheses are all about progress (Q6, Q7, Q8), plus one about
  the state-identity helpers (`paxos_server_equals` versus `paxos_server_hash`)
  that any checker built on this code depends on.

Labels: `confirmed` means a run exhibited exactly what the hypothesis states.
`refuted` means the runs that searched for it did not exhibit it. For the
progress hypotheses a run is a finite prefix (500 to 2000 rounds) of a
schedule; that the schedule can be continued forever is an inference from the
state repeating round after round, and is marked as such.

| # | Property | Hypothesis (short) | Outcome |
| --- | --- | --- | --- |
| 1 | Q2a | Two proposers with the same proposal number get two values accepted under it | refuted |
| 2 | Q2a, Q5b | One proposer reuses its number in a later session with another value and both sessions reach the accept phase | refuted |
| 3 | Q2b, Q4 | The unguarded `agreed_value` assignment lets a learned value change inside the model | refuted |
| 4 | Q3, Q2a | `v_a` written by DecideRequest without `n_a` leads to a nil, unproposed or second chosen value | refuted |
| 5 | Q5a, Q5b | The waiting successor advances on a rejection and sends DecideRequest without a certificate | refuted |
| 6 | Q1 | Some API path has a memory error or undefined behaviour | refuted |
| 7 | Q6 | A timer on a node without a value is an "enabled" event that changes nothing | confirmed |
| 8 | Q7 | A proposer that is K numbers behind needs K failed rounds, because rejections are not used | confirmed |
| 9 | Q7 | Duplicated ProposeRequests make every round of a single proposer fail, with all messages delivered | confirmed |
| 10 | Q7 | If the scheduler always picks the waiting successor, a single proposer with a connected majority never advances | confirmed |
| 11 | Q7 | A node outside the connected majority never learns; DecideRequest is not retransmitted | confirmed |
| 12 | Q8 | Duelling proposers: no learner, nothing dropped, round after round | confirmed |
| 13 | Q8 | Equal proposal numbers: two proposers block each other even when no timer interrupts a round | confirmed |
| 14 | Q8, Q4 | Rounds continue after every node has learned | confirmed |
| 15 | Q2b, Q4, Q6 (checker soundness) | `paxos_server_equals` ignores `agreed_value` and `session_id`; `paxos_server_hash` does not | confirmed |

## How the checks are built

All paths are relative to this `output/` directory. The three source files are
used unmodified from `../input/`.

- `build.sh` builds everything with
  `clang -std=c11 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -Wall -Wextra`.
  The explorer binaries additionally get `-O1`. No other flag is added.
- `tests/harness.h` is a small scheduler used by the directed tests: three
  nodes, an explicit message pool, deliver / deliver-and-keep (duplicate) /
  drop, timer, `send_command`, and a choice between the successors a handler
  returns. Duplicating or dropping a self-addressed message is refused.
- `tests/tNN_*.c` are the directed tests. `run_directed.sh` builds and runs all
  of them; each writes `logs/tNN_*.log`.
- `tests/explore.c` is the shared safety check E described below.
  `run_explorers.sh bfs|rand` runs it; `run_mutants.sh` checks its oracle.
- `tests/t06_q1_api.c` `#include`s `paxos.c` (the brief allows this) so that it
  can wrap `malloc`, `calloc`, `realloc` and `free`.

No log in `logs/` contains an AddressSanitizer or UndefinedBehaviorSanitizer
report. (One sanitizer report did occur during development, in my own helper
in `t05_wait_then_reject.c`, which read a reply field before checking the
message kind. It was a bug in the test, was fixed, and did not involve the
code under review.)

## Shared check E: explorer over the real handlers

`tests/explore.c` keeps a compact copy of the three node states and of the
message pool, rebuilds a `PaxosServer` for the acting node before every step,
calls the real `paxos_trigger_timer`, `paxos_send_command` or
`paxos_message_handler`, and reads the successor(s) back. After every step it
checks, with ghost history it records itself:

- Q2a: at most one value v for which some n has a majority of nodes that
  answered `AcceptRequest(n, v)` with `ok`.
- Q2b: all non-nil `agreed_value` are equal.
- Q3: every value in an AcceptRequest, accepted, held in `v_a`, chosen, sent in
  a DecideRequest or learned is non-nil and was proposed (was the
  `initial_value` of a node whose timer fired, or the value of a
  `send_command`); `n_a != 0` implies `v_a` non-nil.
- Q4: `agreed_value` changes only on DecideRequest delivery, and only from nil.
- Q5a: at the moment a node handles `DecideRequest(v)`, v is already chosen.
- Q5b: when a successor's outbox contains `DecideRequest(v)` and its proposer
  number is b, a majority has accepted (b, v).
- I1 (helper for Q2a): all AcceptRequests with the same n carry the same value.

Scheduler model used for these safety runs:

- A message with sender != receiver stays deliverable forever once sent and can
  be delivered any number of times. This covers delivery, duplication and
  dropping (a dropped message is one that is never delivered).
- A self-addressed message is delivered at most once.
- When a handler returns two successors, both are explored.
- Timer firings and `send_command` calls are bounded by a budget. A timer on a
  node without a value is skipped (hypothesis 7 shows it is a no-op).

Mode letters, named in every run:

- `c` (reply canonicalisation): the fields of a reply that `handle_reply` never
  reads are zeroed (`n_p` in both reply kinds; `n_a` and `v_a` of a
  ProposeResponse with `ok == false`). This rests on reading `handle_reply`
  (paxos.c lines 421 to 473), not on a run.
- `p` (dead-reply pruning): a reply addressed to a proposer that is in a later
  session, or past the phase the reply belongs to, or that has already marked
  the sender in `responses[]`, is removed from the pool. This rule is checked
  by execution in every run that does not use `p`: each delivery of a reply the
  rule calls dead must leave the node unchanged and produce no message,
  otherwise the run aborts. It was checked 121,525,310 times (74,011,360 in
  the random walks, 47,513,950 in `bfs 100 2 0`) and never failed.
- `1` switches duplication off (every message is consumed by its delivery).

### Bounded searches (`bash run_explorers.sh bfs`, log `logs/bfs_runs.log`)

`inits` gives the initial value of s1, s2, s3 (0 = none, 1 = "v1", 2 = "v2").
`cap` is the maximum number of stored states given on the command line.

| Command | inits | timers | cmds | duplication | reductions | states stored | transitions checked | result |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `./build/explore_bfs bfscp 120 2 0 2000000` | 120 | 2 | 0 | on | c, p | 319,007 | 3,786,594 | exhaustive, no violation |
| `./build/explore_bfs bfscp 121 2 0 2000000` | 121 | 2 | 0 | on | c, p | 899,344 | 10,703,523 | exhaustive, no violation |
| `./build/explore_bfs bfscp 100 2 0 2000000` | 100 | 2 | 0 | on | c, p | 18,458 | 208,881 | exhaustive, no violation |
| `./build/explore_bfs bfs 100 2 0 6000000` | 100 | 2 | 0 | on | none | 6,000,000 (cap) | 110,886,313 | truncated; all executions of at most 19 steps covered; no violation |
| `./build/explore_bfs_big bfscp 100 1 1 8000000` | 100 | 1 | 1 | on | c, p | 1,253,000 | 14,878,927 | exhaustive, no violation |
| `./build/explore_bfs_big bfscp 120 1 1 8000000` | 120 | 1 | 1 | on | c, p | 2,113,165 | 25,136,176 | exhaustive, no violation |
| `./build/explore_bfs_big bfscp1 120 3 0 8000000` | 120 | 3 | 0 | off | c, p | 8,000,000 (cap) | 61,533,433 | truncated; all executions of at most 18 steps covered; no violation |
| `./build/explore_bfs_big bfscp 120 3 0 8000000` | 120 | 3 | 0 | on | c, p | 8,000,000 (cap) | 115,318,360 | truncated; all executions of at most 20 steps covered; no violation |

"Exhaustive" means every state reachable within the timer / command budget
under the model and reductions named in the row was generated and every
transition checked. A truncated run stopped storing new states at the cap; it
still checked every transition out of every stored state. The searches do
reach decisions: for example `bfscp 120 2 0` has 257,552 states with a chosen
value, 143,360 with at least one learner and 21,812 in which all three nodes
have learned.

Output of the first and the last row:

```
$ ./build/explore_bfs bfscp 120 2 0 2000000
config inits=120 timers=2 cmds=0 duplication=on reply_canonicalisation=on dead_reply_pruning=on
states=319007 transitions=3786594 distinct_messages=150 max_proposal_n=2
steps_with_two_successors=124914 stutter_steps=1952890
states_with_a_chosen_value=257552 states_with_a_learner=143360 states_with_all_three_learned=21812
deepest_stored_state=26 steps
RESULT: EXHAUSTIVE within the bound, no violation of Q2a Q2b Q3 Q4 Q5a Q5b I1

$ ./build/explore_bfs_big bfscp 120 3 0 8000000
config inits=120 timers=3 cmds=0 duplication=on reply_canonicalisation=on dead_reply_pruning=on
states=8000000 transitions=115318360 distinct_messages=318 max_proposal_n=3
deepest_stored_state=20 steps
state cap first hit while expanding a state at depth 19: every execution of at most 20 steps was generated and checked
RESULT: NO VIOLATION FOUND, BUT SEARCH TRUNCATED (state cap reached)
```

### Random walks (`bash run_explorers.sh rand`, log `logs/rand_walks.log`)

18 runs: six initial configurations (120, 121, 122, 112, 100, 102), three modes
each (`rand` full fidelity with duplication, `randp` with dead-reply pruning,
`rand1` full fidelity without duplication). Per episode: budget of 12 timer
firings and 3 `send_command` calls, at most 800 steps; 20,000 episodes per run.
Command form: `./build/explore_rand <mode> <inits> 12 3 20000 800 <seed>`,
seeds 101 to 118.

Totals, added up by me from the 18 result blocks in the log:

- runs: 18, all with exit status 0, violations: 0
- handler steps: 214,652,700 (rand 96,000,000; randp 96,000,000; rand1 22,652,700)
- steps in which the handler returned two successors: 3,219,968
- episodes: 360,000; with at least one learner: 279,132; with all three learned: 262,196
- largest proposal number reached: 15

One block as printed:

```
$ ./build/explore_rand rand 120 12 3 20000 800 101
config inits=120 timers=12 cmds=3 episodes=20000 steps=800 seed=101 duplication=on reply_canonicalisation=off dead_reply_pruning=off
dead_reply_deliveries_validated=11951401
handler_steps=16000000 steps_with_two_successors=78962 episodes_with_a_learner=9621 episodes_all_learned=7455 max_proposal_n=14 episodes_cut_by_message_table=0
RESULT: RANDOM WALK, no violation of Q2a Q2b Q3 Q4 Q5a Q5b I1
```

The batch was run twice (the second time after the last edit to
`explore.c`); the totals were identical.

### Does the oracle detect anything? (`bash run_mutants.sh`, logs `logs/mutant_*.log`)

Four deliberately broken copies of `paxos.c` are written to `build/mutants/`
(the input file is not touched) and explored with `bfscp 120 2 0`:

```
m1_promise_ge          VIOLATION I1(Q2a): two AcceptRequests with the same n carry different values | RESULT: VIOLATION after 4706 states, 20367 transitions
m2_no_adoption         VIOLATION Q2a: two different values are chosen | RESULT: VIOLATION after 63062 states, 425372 transitions
m3_quorum_minus_one    VIOLATION Q5b: DecideRequest(v) sent in round b without a majority having accepted (b, v) | RESULT: VIOLATION after 441 states, 877 transitions
m4_accept_anything     VIOLATION Q2a: two different values are chosen | RESULT: VIOLATION after 71332 states, 461600 transitions
```

m1 changes the promise test to `>=` (line 349), m2 removes the value adoption
(line 453), m3 lowers the quorum by one (line 459), m4 makes the acceptor
accept unconditionally (line 357). The checks for Q2a, I1 and Q5b are therefore
known to fire. The checks for Q2b, Q3, Q4 and Q5a were not exercised by a
mutant.

## Hypotheses

### 1. Same proposal number on two proposers (Q2a): refuted

- Location: `paxos_start_propose`, paxos.c line 243,
  `new_n = next_int(server->attribute.n_p)`. The number has no node component.
- Suspected defect: s1 (value v1) and s2 (value v2) time out together, both use
  n = 1, both collect a promise quorum, and `AcceptRequest(1, v1)` and
  `AcceptRequest(1, v2)` are both sent, so two values can be chosen.
- Scenario: timer(s1), timer(s2), then the six ProposeRequests in any order,
  then all replies.
- Check: `tests/t01_same_n.c` runs all 720 orders of the six ProposeRequests;
  check E covers every other interleaving within its bounds (invariant I1).
- Outcome: **refuted**.

```
$ ./build/t01_same_n
orders tried=720, both proposers used n=1 in 720 of them
orders where AcceptRequest(1,v1) and AcceptRequest(1,v2) both appear: 0
orders where exactly one proposer reaches the accept phase: 720
orders where neither does: 0
orders that end with at least one learner: 720
RESULT: two different values under the same proposal number: NOT observed
```

  E: no I1 or Q2a violation in any run of the tables above. What stops it in
  the runs: the promise test is strict (`n > n_p`, line 349), so an acceptor
  answers `ok` for a given n once only. The mutant m1 (`>=`) produces the
  violation after 4706 states.

### 2. One proposer, same number, two sessions, two values (Q2a, Q5b): refuted

- Location: `paxos_start_propose` line 243 and `paxos_send_command` lines 280
  to 282. The proposer's number is derived from its own acceptor field `n_p`,
  which moves only when the node's self-addressed ProposeRequest is delivered.
- Suspected defect: s1 sends `AcceptRequest(1, v1)` in session 1, then
  `send_command(s1, v2)` arrives before s1's own ProposeRequest; session 2
  again uses n = 1, now with v2; if session 2 also reached the accept phase
  there would be two values under n = 1.
- Scenario: timer(s1); deliver ProposeRequest to s2 and s3; deliver both
  promises to s1 (take the advancing successor); `send_command(s1, v2)`;
  deliver everything of session 2.
- Check: `tests/t02_reuse_n.c`, plus E with a `send_command` budget.
- Outcome: **refuted**. The reuse of n happens; the second AcceptRequest does not.

```
$ ./build/t02_reuse_n
second promise returned 2 successors; advancing one taken
session 1 sent: AcceptRequest s1->s2 sess=1 n=1 value=v1
s1 acceptor n_p is still 0 (its own ProposeRequest is still in the pool)
session 2 sent: ProposeRequest s1->s2 sess=2 n=1
OBSERVED same n in two sessions of s1 with different intended values: yes
  s1: n_p=1 n_a=0 v_a=nil agreed=nil | proposer n=1 phase=propose value=v2 succ=0 resp=3 sess=2 init=v2
AcceptRequest(1, v2) produced: no
RESULT: n reuse across sessions OBSERVED; conflicting AcceptRequest NOT produced
```

  E: the two exhaustive rows with cmds = 1 (`bfscp 100 1 1`, `bfscp 120 1 1`)
  contain this scenario and all its interleavings; the random walks use up to
  three commands. No I1, Q2a or Q5b violation.

### 3. Unguarded assignment of `agreed_value` (Q2b, Q4): refuted

- Location: `handle_request`, case `PAXOS_DECIDE_REQUEST`, paxos.c line 365:
  `attr->agreed_value = message->data.decide_request.value;` with no test of
  the old value and no test for nil.
- Suspected defect: inside the brief's model a node receives two DecideRequests
  with different values, or one with nil, and its learned value changes or is
  cleared.
- Scenario: any run in which two proposers complete rounds.
- Check: E checks Q4 and Q2b after every step. `tests/t03_decide_overwrite.c`
  shows what the handler does with a second, different DecideRequest; that test
  forges the message and is therefore outside the model.
- Outcome: **refuted** inside the model.

```
$ ./build/t03_decide_overwrite
after a normal round: s3 agreed=v1
[out of model] after a forged DecideRequest(v2): s3 agreed=v2 v_a=v2
[out of model] after a forged DecideRequest(nil): s3 agreed=nil
RESULT: handler-level guard missing (overwrite=yes, clear=yes); this needs a forged message, so it is not a violation inside the model
```

  E: no Q4 or Q2b violation in any run. `tests/t14_post_decision.c` re-decides
  1000 times after the first decision with competing initial values and sees
  only `DecideRequest(v1)`. In these runs Q4 held because no second, different
  DecideRequest was ever produced; the handler adds no protection of its own.

### 4. DecideRequest writes `v_a` but not `n_a` (Q3, Q2a): refuted

- Location: `handle_request` line 366,
  `attr->v_a = message->data.decide_request.value;` (`n_a` and `n_p` are left
  alone); adoption rule in `handle_reply` lines 451 to 453, with `n_a_max`
  starting at 0 (line 268).
- Suspected defect: an acceptor ends up with a pair (`n_a`, `v_a`) that no
  AcceptRequest ever carried; a later proposer adopts from it and a nil,
  unproposed or second value gets accepted or chosen.
- Scenario: s2 gets (1, v2) accepted by s3 only; s1 gets (2, v1) chosen by s1
  and s2; s3 receives `DecideRequest(v1)`; s3 then answers a new prepare.
- Check: `tests/t04_decide_va.c`, plus E (Q3, Q2a after every step).
- Outcome: **refuted**. The inconsistent pair exists; no violation follows.

```
$ ./build/t04_decide_va
s3 after accepting proposal 1: n_a=1 v_a=v2
s3 after DecideRequest(v1): n_a=1 v_a=v1 agreed=v1
s3 now advertises (n_a=1, v_a=v1); proposal 1 only ever carried v2: yes
s3's next promise: ProposeResponse s3->s2 sess=2 ok=1 n_p=1 n_a=1 v_a=v1
node that never accepted, after learning: n_a=0 v_a=v1 agreed=v1
RESULT: phantom (n_a, v_a) pair OBSERVED; non-nil v_a with n_a == 0 OBSERVED
```

  E: no Q3 or Q2a violation in any run.

### 5. Advance triggered by a rejection (Q5a, Q5b): refuted

- Location: `handle_reply` lines 459 to 471. After the quorum the second
  successor (`nodes[1]`) keeps `success_count >= quorum`; the test on line 459
  runs again after the next answer whatever that answer says.
- Suspected defect: a proposer that kept waiting sends AcceptRequest, or
  DecideRequest, on receipt of a rejection, and the DecideRequest goes out
  without a majority having accepted (b, v).
- Scenario: s1 gets two promises, scheduler picks `nodes[1]`; the third answer
  is `ok=false` (duplicated ProposeRequest at s3). s1 gets two accept-oks,
  scheduler picks `nodes[1]`; s2 starts n = 2 and s3 promises it, so s3 refuses
  `AcceptRequest(1, v1)`; that refusal reaches s1.
- Check: `tests/t05_wait_then_reject.c`, plus E (Q5a, Q5b on both successors).
- Outcome: **refuted**. The advance on a rejection happens in both phases, and
  the certificate is there each time.

```
$ ./build/t05_wait_then_reject
2nd promise: 2 successors, waiting one taken; phase=propose succ=2
3rd answer is a rejection: 1 successor, phase=accept, AcceptRequests sent=3
2nd accept-ok: 2 successors, waiting one taken; phase=accept DecideRequests sent=0
3rd answer is a rejection: 1 successor, phase=decide; sent: DecideRequest s1->s1 sess=1 value=v1
nodes that had accepted (1, v1) when the DecideRequest was sent: 2 of 3
RESULT: advance triggered by a rejection: OBSERVED (both phases); DecideRequest without certificate: NOT observed; all learned v1 afterwards: yes
```

  E: no Q5a or Q5b violation in any run; mutant m3 shows the Q5b check fires.

### 6. Memory safety and undefined behaviour (Q1): refuted

- Location: whole API; the places looked at in particular were
  `paxos_server_copy` (lines 95 to 114), `broadcast` (212 to 235), the error
  paths of `paxos_start_propose`, `paxos_trigger_timer`, `handle_request`,
  `advance_proposer` and `handle_reply`, `next_int` (206 to 210), and the
  fixed buffers in hash.c (lines 31 and 171).
- Suspected defects: use after free or double free on an error path (an
  allocation fails, or `me` is not a valid peer index); out-of-bounds access
  with zero peers, a foreign sender or an invalid message kind; signed overflow
  at INT64_MAX.
- Scenario: zero peers; `me` in {-1, 3, INT64_MAX, INT64_MIN}; `n_p`,
  `session_id`, `success_count`, `response_count` at INT64_MAX; reply from an
  address that is not a peer; kinds 0, 6, 99, -1; NULL message and command;
  every value kind and empty strings through equals and hash; 1000 peers; and
  a three-round protocol run repeated once per allocation call with that call
  failing.
- Check: `tests/t06_q1_api.c` (allocator wrapped, balance counted), plus every
  other run in this report, all under ASan and UBSan.
- Outcome: **refuted**.

```
$ ./build/t06_q1_api
zero peers: PANIC statuses, no memory error
me out of range: PANIC statuses, no memory error
n_p = INT64_MAX, timer -> ProposeRequest n=-9223372036854775808 session=-9223372036854775808
  own acceptor answers ok=0, n_p stays 9223372036854775807
  next timer proposes n=-9223372036854775808 again
success_count = INT64_MAX + 1 promise -> successors=1, success_count=-9223372036854775808
reply from unknown / empty address: PANIC, nothing returned
odd kinds / NULL arguments: handled
all value kinds, empty strings, INT64 extremes: hashed and compared
equals(3 peers, 1 peer) = PANIC; equals(1 peer, 3 peers) = OK, equal=1
1000 peers: quorum handling ok, AcceptRequests broadcast at the end=1000
edge cases: live blocks after cleanup = 0
pick mask 0000: 221 allocation sites failed one by one, balance 0 every time
pick mask ffff: 233 allocation sites failed one by one, balance 0 every time
pick mask 5a5a: 227 allocation sites failed one by one, balance 0 every time
pick mask 1234: 227 allocation sites failed one by one, balance 0 every time
RESULT: no sanitizer report, allocation balance 0 in 908 fault-injection runs
```

  LeakSanitizer is not available on this machine; leaks were checked only
  through the allocation counter in this one test.

### 7. Timer on a node without a value is an enabled no-op (Q6): confirmed

- Location: `paxos_trigger_timer` lines 308 to 327 and `paxos_start_propose`
  lines 240 to 242. With a nil `initial_value` `paxos_start_propose` returns
  `PAXOS_OK` without doing anything, and the timer still reports one successor.
- Hypothesis: in a state where no node has a value, each timer is reported as
  an enabled event (`count == 1`, `is_nil == false`) whose successor is the
  same state with an empty outbox. A deadlock check that counts successors
  cannot see that nothing can happen.
- Scenario: three nodes created without a value; timer(s1), timer(s2), timer(s3).
- Check: `tests/t07_timer_stutter.c`.
- Outcome: **confirmed**.

```
$ ./build/t07_timer_stutter
timer(s1): successors=1 is_nil=0 outbox=0 equals=1 same_hash=1 phase='' session=0
timer(s2): successors=1 is_nil=0 outbox=0 equals=1 same_hash=1 phase='' session=0
timer(s3): successors=1 is_nil=0 outbox=0 equals=1 same_hash=1 phase='' session=0
pending messages: 0, nodes that learned: 0
paxos_next_timer(s1) != NULL: 1 (the is_nil branch is never taken through the API)
RESULT: timer on a value-less node is an enabled no-op self-loop: OBSERVED
```

  In that state the only event that changes anything is `paxos_send_command`.
  Whether this breaks Q6 depends on whether the checker treats a self-loop as
  an enabled event and whether `send_command` is always available; I could not
  decide that from the files given. The test only covers the start state with
  no value anywhere.

### 8. Rejections are not used to catch up (Q7): confirmed

- Location: `handle_reply` lines 449 to 457 never read
  `propose_response.n_p` or `accept_response.n_p`; `paxos_start_propose` line
  243 uses the local `n_p + 1`.
- Hypothesis: a proposer whose `n_p` is K below the others' needs exactly K
  failed rounds before a round can succeed, although the first rejection
  already tells it the number to beat.
- Scenario: s2 raises `n_p` on s2 and s3 to K while s1 hears nothing; then only
  s1 times out and every message is delivered.
- Check: `tests/t08_catch_up.c` for K in {0, 1, 5, 50, 500}.
- Outcome: **confirmed**. The delay is finite, so this alone does not break
  "eventually"; it makes the number of timeouts needed grow with K.

```
$ ./build/t08_catch_up
gap=0 -> rounds until the first node learns: 1
gap=1 -> rounds until the first node learns: 2
  gap=5 round 1: s1 proposes n=1, s2 answers ok=0 n_p=5
  gap=5 round 2: s1 proposes n=2, s2 answers ok=0 n_p=5
  gap=5 round 3: s1 proposes n=3, s2 answers ok=0 n_p=5
  gap=5 round 4: s1 proposes n=4, s2 answers ok=0 n_p=5
  gap=5 round 5: s1 proposes n=5, s2 answers ok=0 n_p=5
  gap=5 round 6: s1 proposes n=6, s2 answers ok=1 n_p=5
gap=5 -> rounds until the first node learns: 6
gap=50 -> rounds until the first node learns: 51
gap=500 -> rounds until the first node learns: 501
RESULT: rounds == gap + 1 for every gap: OBSERVED (finite, so Q7 is delayed, not violated)
```

### 9. Duplicated ProposeRequest defeats a single proposer (Q7): confirmed

- Location: `handle_request` line 349 (`n > n_p`: the second copy of the same
  request is answered `ok=false`) together with `handle_reply` lines 443 to 448
  (only the first answer per sender counts, whatever it says).
- Hypothesis: with one proposer, no drops and every message delivered, the
  scheduler can make every round fail by duplicating the ProposeRequest to s2
  and s3 and delivering the `ok=false` answer before the `ok=true` one.
- Scenario, per round: timer(s1); deliver s1's own ProposeRequest; for x in
  {s2, s3}: deliver the ProposeRequest keeping a copy, deliver the copy,
  deliver x's `ok=false` answer; then deliver everything that is left.
- Check: `tests/t09_dup_propose.c`, 1000 rounds, with a control run without
  duplication.
- Outcome: **confirmed** for 1000 rounds. The premise of Q7 as written in the
  brief (one proposer keeps timing out, messages among a majority are
  delivered) holds in this run and no node learns. The state at the end of
  round 1 and of round 1000 differs only in the counters, so I see nothing
  that would stop the schedule from continuing (inference, not run).

```
$ ./build/t09_dup_propose
round 1, replies still pending after the rejections were delivered:
  ProposeResponse s1->s1 sess=1 ok=1 n_p=0 n_a=0 v_a=nil
  ProposeResponse s2->s1 sess=1 ok=1 n_p=0 n_a=0 v_a=nil
  ProposeResponse s3->s1 sess=1 ok=1 n_p=0 n_a=0 v_a=nil
after round 1:
  s1: n_p=1 n_a=0 v_a=nil agreed=nil | proposer n=1 phase=propose value=v1 succ=1 resp=3 sess=1 init=v1
after round 1000:
  s1: n_p=1000 n_a=0 v_a=nil agreed=nil | proposer n=1000 phase=propose value=v1 succ=1 resp=3 sess=1000 init=v1
rounds=1000 dropped=0 delivered=10000 AcceptRequests sent=0 DecideRequests sent=0 learned=0
control without duplication: learned=3 after 1 round
RESULT: single proposer, no drops, all messages delivered, no node learns in 1000 rounds: OBSERVED
```

### 10. The waiting successor can be picked every time (Q7): confirmed

- Location: `handle_reply` lines 459 to 471: when the quorum is reached and one
  answer is missing, `nodes[0]` advances and `nodes[1]` waits.
- Hypothesis: with s3 silent, if the scheduler always picks `nodes[1]`, the
  proposer never sends an AcceptRequest, although s1 and s2 form a connected
  majority and only s1 times out.
- Scenario, per round: timer(s1); deliver everything between s1 and s2, always
  picking the last successor; drop everything to or from s3.
- Check: `tests/t10_wait_branch.c`, 1000 rounds, with a control that picks
  `nodes[0]`.
- Outcome: **confirmed** for 1000 rounds. As written, Q7 needs a fairness
  assumption on the successor choice that the brief does not state.

```
$ ./build/t10_wait_branch
after round 1:
  s1: n_p=1 n_a=0 v_a=nil agreed=nil | proposer n=1 phase=propose value=v1 succ=2 resp=2 sess=1 init=v1
after round 1000:
  s1: n_p=1000 n_a=0 v_a=nil agreed=nil | proposer n=1000 phase=propose value=v1 succ=2 resp=2 sess=1000 init=v1
rounds=1000 steps with two successors=1000 AcceptRequests sent=0 learned=0
control, same schedule but nodes[0] picked: learned=2 after 1 round
RESULT: single proposer, majority {s1,s2} fully connected, waiting successor always picked, no node learns in 1000 rounds: OBSERVED
```

### 11. A node outside the majority does not learn (Q7): confirmed

- Location: `advance_proposer` lines 410 to 413 (DecideRequest is broadcast
  once, when the accept quorum is reached). No other code sends it, and the
  DecideRequest handler (lines 364 to 368) sends no reply.
- Hypothesis: Q7 says all nodes learn, but its premise only guarantees delivery
  among a majority. A node outside that majority never learns, and after it
  becomes reachable it learns only if a proposer runs a complete new round.
- Scenario: timer(s1) with s3 unreachable; 500 more rounds the same way; then
  s3 reachable and one more timer(s1).
- Check: `tests/t11_minority_learner.c`.
- Outcome: **confirmed**.

```
$ ./build/t11_minority_learner
round 1 with s3 unreachable: learned=2, s3 agreed=nil, pending messages=0
after 500 more rounds of the single proposer (majority {s1,s2} always delivered): s3 agreed=nil, DecideRequests sent=1503
s3 reachable again, before any timer: pending messages=0
one more timer on s1 -> full new round (3 new ProposeRequests): s3 agreed=v1
RESULT: node outside the majority never learns while unreachable: OBSERVED; learns only via a whole new round: OBSERVED
```

### 12. Duelling proposers (Q8): confirmed

- Location: `paxos_start_propose` line 243 with `handle_request` lines 349 and 357.
- Hypothesis: two proposers that alternate can go on without a learner while
  every message is delivered and none is dropped or duplicated.
- Scenario, per iteration with proposer A and the other proposer B: timer(A);
  deliver all ProposeRequests and ProposeResponses (A reaches the accept phase);
  deliver B's AcceptRequests from the previous iteration (all refused) and the
  refusals. A and B swap.
- Check: `tests/t12_duel.c`, 2000 iterations.
- Outcome: **confirmed** for 2000 iterations. The pattern is the same in every
  iteration apart from the counters; that it continues forever is an inference.

```
$ ./build/t12_duel
iteration 1 (proposer s1): n=1  n_p on s1/s2/s3 = 1/1/1
iteration 2 (proposer s2): n=2  n_p on s1/s2/s3 = 2/2/2
iteration 3 (proposer s1): n=3  n_p on s1/s2/s3 = 3/3/3
iteration 2000 (proposer s2): n=2000  n_p on s1/s2/s3 = 2000/2000/2000
iterations=2000 dropped=0 delivered=23994 AcceptRequests sent=6000 DecideRequests sent=0 learned=0
RESULT: duelling-proposer livelock for 2000 iterations: OBSERVED
```

### 13. Equal numbers block both proposers (Q8): confirmed

- Location: `paxos_start_propose` line 243 (no node id in n) with
  `handle_request` line 349 (strict test).
- Hypothesis: with s3 unreachable, s1 and s2 that time out together pick the
  same n; each promises to itself first and then refuses the other's equal
  number; neither gets two promises. This repeats every round even though each
  round runs to completion before the next timers and every s1-s2 message is
  delivered. With distinct numbers the higher one would win such a round.
- Scenario, per round: timer(s1), timer(s2); deliver each one's own
  ProposeRequest; deliver everything else between s1 and s2; drop everything to
  or from s3.
- Check: `tests/t13_symmetric.c`, 1000 rounds, with two controls.
- Outcome: **confirmed** for 1000 rounds. It needs the two timers to keep
  firing together and the self-delivery to come first; it does not occur when
  only one proposer times out (control 2) or when s3 answers (control 1).

```
$ ./build/t13_symmetric
after round 1:
  s1: n_p=1 n_a=0 v_a=nil agreed=nil | proposer n=1 phase=propose value=v1 succ=1 resp=2 sess=1 init=v1
  s2: n_p=1 n_a=0 v_a=nil agreed=nil | proposer n=1 phase=propose value=v2 succ=1 resp=2 sess=1 init=v2
after round 1000:
  s1: n_p=1000 n_a=0 v_a=nil agreed=nil | proposer n=1000 phase=propose value=v1 succ=1 resp=2 sess=1000 init=v1
  s2: n_p=1000 n_a=0 v_a=nil agreed=nil | proposer n=1000 phase=propose value=v2 succ=1 resp=2 sess=1000 init=v2
rounds=1000 same n on both proposers in every round=1 AcceptRequests sent=0 learned=0
control 1 (s3 reachable, same order): learned=3 value=v1
control 2 (s3 unreachable, single proposer): learned=2
RESULT: equal-number livelock between two proposers for 1000 rounds: OBSERVED
```

### 14. Rounds continue after the decision (Q8, Q4): confirmed

- Location: `paxos_trigger_timer` lines 319 to 320 (the comment says so) and
  `paxos_start_propose`, which does not look at `agreed_value`.
- Hypothesis: after every node has learned, each timer still starts a full
  round; proposal numbers and session ids keep growing and the system never
  becomes quiet. Q4 must survive these rounds.
- Scenario: timer(s1), run to the end (all learn v1); then 1000 times: timer on
  s1, s2, s3 in turn (s2 and s3 have initial value v2), run to the end.
- Check: `tests/t14_post_decision.c`.
- Outcome: **confirmed**; `agreed_value` did not move.

```
$ ./build/t14_post_decision
all three learned v1; messages sent so far=15
  s1: n_p=1001 n_a=1001 v_a=v1 agreed=v1 | proposer n=1000 phase=decide value=v1 succ=0 resp=0 sess=334 init=v1
  s2: n_p=1001 n_a=1001 v_a=v1 agreed=v1 | proposer n=1001 phase=decide value=v1 succ=0 resp=0 sess=334 init=v2
  s3: n_p=1001 n_a=1001 v_a=v1 agreed=v1 | proposer n=999 phase=decide value=v1 succ=0 resp=0 sess=333 init=v2
extra rounds=1000 rounds in which the timer sent nothing=0 DecideRequests sent=3003 ProposeRequests sent=3003
agreed_value stable on all nodes throughout: 1; a DecideRequest with another value seen: 0
RESULT: rounds continue after the decision (never quiescent): OBSERVED; Q4 held: yes
```

  This is not a livelock in the sense of Q8 (every node has learned). It means
  the number of distinct reachable states is not bounded unless the checker
  bounds the timer, and that a decided state always has an outgoing event.

### 15. `paxos_server_equals` and `paxos_server_hash` disagree (checker soundness for Q2b, Q4, Q6): confirmed

- Location: `paxos_server_equals`, paxos.c lines 541 to 553: `agreed_value`,
  `proposer.session_id` and the peers are not compared. `paxos_server_hash`,
  hash.c lines 140 and 161, includes `agreed_value` and `session_id`.
- Hypothesis: (a) a node that has accepted (n, v) and then learns v is "equal"
  to itself before learning; (b) a proposer after one timer and after two
  timers (same n, different session) are "equal" although they react
  differently to the same message. A checker that identifies states with
  `paxos_server_equals` would merge a learned state with an unlearned one.
- Scenario: (a) full round for v1 with the DecideRequest to s2 held back; copy
  s2; deliver the DecideRequest; compare. (b) timer(s1) twice with nothing
  delivered; compare; deliver the same session-1 promise to both.
- Check: `tests/t15_equals_hash.c`.
- Outcome: **confirmed**.

```
$ ./build/t15_equals_hash
s2 before DecideRequest: agreed=nil v_a=v1 n_a=1
s2 after  DecideRequest: agreed=v1 v_a=v1 n_a=1
paxos_server_equals(before, after) = 1 ; hashes 9805798e55c2b82a vs b93a2ec7635e8244
s1 after 1 timer: n=1 session=1; after 2 timers: n=1 session=2; equals=1; hashes equal=0
same session-1 promise delivered to both: success_count 1 vs 0
ProposeResponse n_p=1 vs n_p=9: equals=1 hashes equal=0
RESULT: equals ignores agreed_value: OBSERVED; equals ignores session_id: OBSERVED
```

  The printed hash values contain the address of the timer object and differ
  from one process to the next (a rerun prints other values); the equal /
  not-equal results do not.
  No property of the node code itself is violated by this. It matters for
  whatever uses these two functions to decide that two states are the same; I
  was not given that code and did not look for it.

## Behaviours that look unusual for Paxos but violate none of the properties here

Each item names the run that shows it.

1. Proposal numbers carry no node id and are `own n_p + 1`. Different proposers
   use the same number (t01, t13) and one proposer can use the same number in
   two sessions with different values (t02). In all runs the strict promise
   test kept two holders of the same number from both reaching the accept phase.
2. A proposer does not promise to itself when it starts. Its own acceptor
   learns of the proposal only through the self-addressed ProposeRequest, so
   `n_p` can lag behind the proposer's own number (t02).
3. A repeated ProposeRequest with the same number is refused (`n > n_p`), while
   a repeated AcceptRequest is accepted again (`n >= n_p`). The first half is
   what hypothesis 9 uses.
4. Replies are matched to a round only by a per-proposer session id and the
   phase. AcceptResponse carries no proposal number and DecideRequest carries
   neither a number nor a certificate.
5. The proposer ignores `n_p` in both reply kinds (t08), and
   `paxos_message_equals` ignores `n_p` of a ProposeResponse while
   `paxos_message_hash` includes it (t15, last line before RESULT).
6. After the quorum there are two successors, and the waiting one advances on
   the next answer even if that answer is a rejection (t05).
7. The DecideRequest handler assigns `agreed_value` unconditionally and also
   overwrites `v_a`, leaving `n_a` and `n_p` unchanged. A node can show a
   non-nil `v_a` with `n_a == 0`, or a pair (`n_a`, `v_a`) that no
   AcceptRequest carried (t03, t04).
8. A proposer does not record its own decision. It learns through its
   self-addressed DecideRequest like everyone else; between sending and
   receiving it, its phase is `decide` and its `agreed_value` is nil
   (t16 line (e)).
9. No DecideResponse is ever sent; the kind exists and is ignored on receipt
   (t16 line (d): `DecideResponse=0`).
10. Timers keep starting rounds after the decision, on every node that has a
    value, with that node's original value as the starting value (t14).
11. A timer on a node without a value returns a successor equal to the current
    state (t07).
12. `paxos_send_command` with a nil value (outside the brief's value domain)
    returns `PAXOS_OK`, sends nothing, leaves the running round alone and sets
    `initial_value` to nil, after which the node's timer does nothing
    (t16 line (a)).
13. At `n_p == INT64_MAX` the next number wraps to INT64_MIN without undefined
    behaviour; the node's own acceptor then refuses it and the next timer
    proposes INT64_MIN again (t06). Not reachable in practice.
14. `paxos_server_copy` does not copy the outbox, although the header comment
    speaks of copies owning independent outboxes (t16 line (b)).
15. `paxos_server_hash` hashes the address of the timer object, so the hash of
    the same state differs between two processes (t16 line (c), two runs).
    `paxos_server_equals(a, b)` with a shorter `responses` array in `a` than in
    `b` returns equal without looking at the extra entries, and returns
    `PAXOS_PANIC` the other way round (t06).

`logs/t16_misc_observations.log`:

```
(a) send_command(s1, nil): new messages=0, initial_value=nil, running round keeps value=v1 phase=propose
    later timer on s1 produces 0 messages (the node no longer retries)
(b) outbox of original=3 messages, outbox of paxos_server_copy()=0
(c) paxos_server_hash of a fresh proposing s1 in this process: 5ab854aa692c25a9 (timer at 0x1041567a0)
(d) full run, messages sent per kind: ProposeRequest=6 ProposeResponse=6 AcceptRequest=3 AcceptResponse=3 DecideRequest=3 DecideResponse=0
(e) s1 has broadcast DecideRequest(v1): proposer phase=decide, its own agreed_value=nil
--- second process:
(c) paxos_server_hash of a fresh proposing s1 in this process: 248fbd6726254d7e (timer at 0x100aea7a0)
```

(The hash values and addresses in line (c) change on every run, so a rerun of
`run_directed.sh` will overwrite the log with different ones.)

## Limits of this review

- Safety results are bounded. The exhaustive searches cover two timer firings,
  or one timer firing plus one command, with duplication. Three timer firings
  were covered only up to 20 steps (18 without duplication) plus whatever the
  remaining stored states reach; beyond that there are only the random walks.
- The exhaustive searches use the two reductions `c` and `p`. `p` was validated
  by execution; `c` rests on reading `handle_reply`. The full-fidelity runs
  (no reduction) are the truncated search `bfs 100 2 0` and the `rand` and
  `rand1` random walks.
- The explorer skips timers on nodes without a value and treats "drop" as
  "never deliver"; both are sound for the safety properties only.
- Liveness (Q7) and livelock (Q8) were examined with hand-built schedules run
  for a fixed number of rounds. Nothing here explores infinite executions or
  checks fairness assumptions. Hypothesis 8 shows a delay, not a violation.
- Whether hypotheses 9, 10 and 11 count as violations of Q7 depends on the
  fairness the owner of the property intends (on duplication, on the choice
  between successors, and on "all nodes" versus "a majority"). The runs show
  the behaviour under the brief's wording; they do not settle the intent.
- No scenario with more than three nodes was run against the protocol
  properties (t06 uses 1000 peers for memory safety only).
- Crash, restart and forged or corrupted messages are outside the brief's
  model and were not examined, except where a test says "out of model".
- Leaks were checked by an allocation counter in one test only.
- Only the files in `../input/` were read. I did not see the scheduler or
  checker that drives this code, so statements about it are conditional.

## Reproduce

```
bash build.sh                 # builds build/explore_* and build/tNN_*
bash run_directed.sh          # logs/tNN_*.log            (about 1 minute)
bash run_mutants.sh           # logs/mutant_*.log         (about 1 minute)
bash run_explorers.sh bfs     # logs/bfs_runs.log         (about 13 minutes, about 3 GB RAM)
bash run_explorers.sh rand    # logs/rand_walks.log       (about 9 minutes)
```
