#!/usr/bin/env python3
"""Compare a trail of the Promela model with a replay of the same events on the real Go handlers.

  go_replay_check.py REPLAY.txt GO_LOG UNROLL

REPLAY.txt: `spin -t` output of the model (see pretty.py).  GO_LOG: output of
tests/go_oracle_test.go (TestPaxosTranslationTrace) on the fixture written by `pretty.py --fixture`.
For every step the handling node's state after the step, as printed by Go, must equal the model's
state (shifted back to concrete ballots / session ids; for the k-th repetition of the cycle the
per-cycle shift is added k times).
"""
import re
import sys

sys.path.insert(0, __import__("os").path.dirname(__file__))
import pretty  # noqa: E402

PH = {"": 0, "propose": 1, "accept": 2, "decide": 3}
VAL = {"nil": 0, "s:v1": 1, "s:v2": 2}


def go_node(line):
    f = dict(kv.split("=", 1) for kv in line.split() if "=" in kv)
    bits = sum(1 << i for i, c in enumerate(f["bits"]) if c == "1")
    return [int(f["me"]), int(f["np"]), int(f["na"]), VAL[f["va"]], VAL[f["agreed"]], int(f["n"]), PH[f["phase"]],
            int(f["max"]), VAL[f["value"]], int(f["success"]), int(f["responses"]), bits, int(f["session"])]


def main():
    replay, golog, unroll = sys.argv[1], sys.argv[2], int(sys.argv[3])
    events, cycle_at, off = pretty.parse(replay)
    evs = [e for e in events if e["kind"] == "ev"]
    n_prefix = sum(1 for e in events[:cycle_at] if e["kind"] == "ev") if cycle_at is not None else len(evs)
    start = events[cycle_at]["off"] if cycle_at is not None and cycle_at < len(events) else off
    delta = tuple(a - b for a, b in zip(off, start))
    expected = [e["post"] for e in evs[:n_prefix]]
    for k in range(unroll):
        shift = tuple(k * d for d in delta)
        expected += [pretty.conc_node(e["post"], shift) for e in evs[n_prefix:]]

    text = open(golog, errors="replace").read()
    steps = re.split(r"^PAXOS_TRACE STEP ", text, flags=re.M)[1:]
    got = []
    learned = 0
    for st in steps:
        head = st.split("\n", 1)[0].split()
        branch = int(head[-1])
        succ = re.findall(r"^PAXOS_TRACE SUCCESSOR (.*)$", st, flags=re.M)
        if len(succ) <= branch:
            got.append(None)
            continue
        node = go_node(succ[branch])
        learned += node[4] != 0
        got.append(node)
    ok = bool(re.search(r"^ok\s", text, flags=re.M)) and not re.search(r"^(FAIL|panic)", text, flags=re.M)
    mism = [i for i, (a, b) in enumerate(zip(expected, got)) if a != b]
    print(f"model steps expected: {len(expected)} (prefix {n_prefix} + {unroll} x cycle {len(evs) - n_prefix}); Go steps replayed: {len(got)}")
    print(f"go test verdict line present ('ok'): {ok}")
    print(f"steps whose Go successor state differs from the model: {len(mism)}" + (f" (first at step {mism[0]}: model {expected[mism[0]]} go {got[mism[0]]})" if mism else ""))
    print(f"Go successor states with agreedValue != nil: {learned}")
    if cycle_at is not None:
        print(f"per-cycle shift taken from the model: ballots +{delta[0]}, s1 sessions +{delta[1]}, s2 sessions +{delta[2]}")
    good = ok and not mism and len(expected) == len(got) and learned == 0
    print("RESULT: " + ("path reproduced on the Go handlers for all replayed steps, nobody learned" if good else "MISMATCH"))
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
