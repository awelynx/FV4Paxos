#!/usr/bin/env python3
"""Turn the output of a guided trail replay (`spin -t ... paxos.pml`) into a readable event list.

  pretty.py REPLAY.txt [--fixture CASE OUT.txt --init v1 v2 - [--unroll K]]

Every event of the model prints one line `X|...` (see paxos.pml); the cycle of a lasso starts at
SPIN's `<<<<<START OF CYCLE>>>>>` marker.  In LOCK builds the line carries the cumulative shift
applied by the quotient, and the printed values are the concrete (unshifted) ones.

--fixture writes the same events in the format of tests/scenarios.txt
(`timer <step> <node> <succ>`, `deliver <step> <emitting step> <index> <succ>`), with the cycle
repeated K times, so that the path can be replayed on the real Go code.
"""
import argparse
import sys

NAME = ["s1", "s2", "s3"]
VAL = {0: "nil", 1: "v1", 2: "v2"}
PH = {0: "-", 1: "propose", 2: "accept", 3: "decide"}
TY = {1: "ProposeRequest", 2: "ProposeResponse", 3: "AcceptRequest", 4: "AcceptResponse", 5: "DecideRequest"}


def ints(text):
    return [int(x) for x in text.split(",")]


def owner(m):
    return m[1] if m[0] in (1, 3, 5) else m[2]


def conc_msg(m, off):
    """m = [type, from, to, sid, n, ok, np, na, v] in the shifted frame; off = (b, s0, s1)."""
    ty, frm, to, sid, n, ok, np_, na, v = m
    b = off[0]
    sid += off[1 + owner(m)] if owner(m) < 2 else 0
    if ty in (1, 3):
        n += b
    if ty in (2, 4):
        np_ += b
    if ty == 2 and na > 0:
        na += b
    return [ty, frm, to, sid, n, ok, np_, na, v]


def conc_node(x, off):
    me, np_, na, va, agreed, n, phase, mx, value, success, responses, bits, session = x
    b = off[0]
    np_ += b
    if na > 0:
        na += b
    if phase != 0:
        n += b
    if mx > 0:
        mx += b
    if me < 2:
        session += off[1 + me]
    return [me, np_, na, va, agreed, n, phase, mx, value, success, responses, bits, session]


def msg_text(m):
    ty, frm, to, sid, n, ok, np_, na, v = m
    okt = "ok" if ok else "REJECT"
    if ty == 1:
        body = f"N={n}, sid={sid}"
    elif ty == 2:
        body = f"{okt}, n_p={np_}, n_a={na}, v_a={VAL[v]}, sid={sid}"
    elif ty == 3:
        body = f"N={n}, V={VAL[v]}, sid={sid}"
    elif ty == 4:
        body = f"{okt}, n_p={np_}, sid={sid}"
    else:
        body = f"V={VAL[v]}, sid={sid}"
    return f"{TY[ty]}({body}) {NAME[frm]}->{NAME[to]}"


def node_text(x):
    me, np_, na, va, agreed, n, phase, mx, value, success, responses, bits, session = x
    return (f"{NAME[me]}[n_p={np_} n_a={na} v_a={VAL[va]} agreed={VAL[agreed]} | N={n} phase={PH[phase]} "
            f"V={VAL[value]} succ={success} resp={responses} sid={session}]")


def describe(pre, ev, choice, outs, post):
    if ev == "T":
        return f"TIMER {NAME[pre[0]]}: new round N={post[5]}, sid={post[12]}, V={VAL[post[8]]}; sends ProposeRequest to s1,s2,s3"
    ty = ev[0]
    text = "deliver " + msg_text(ev) + ": "
    if ty == 1:
        text += ("granted" if outs[0][5] else "rejected") + f" (n_p {pre[1]}->{post[1]})"
    elif ty == 3:
        text += ("accepted" if outs[0][5] else "rejected") + f" (n_p {pre[1]}->{post[1]}, n_a {pre[2]}->{post[2]}, v_a={VAL[post[3]]})"
    elif ty == 5:
        text += f"{NAME[pre[0]]} learns {VAL[post[4]]}" + ("" if pre[4] == 0 else f" (had {VAL[pre[4]]})")
    else:
        if post[6] != pre[6]:
            what = "AcceptRequest" if post[6] == 2 else "DecideRequest"
            text += f"majority, ADVANCE to {PH[post[6]]}; sends {what}(V={VAL[post[8]]}) to s1,s2,s3"
        elif choice == 1:
            text += f"majority reached but the KEEP-WAITING successor is taken (succ={post[9]}, resp={post[10]})"
        elif post[10] != pre[10]:
            text += f"counted (succ={post[9]}, resp={post[10]})"
        else:
            text += "ignored (duplicate, other phase or stale session)"
    return text


def parse(path):
    """SPIN's simulator indents every printf and can interrupt a line with its own `spin:` messages."""
    import re
    text = open(path, errors="replace").read()
    text = re.sub(r"spin: [^\n]*assertion violated\n", "@A@", text)
    text = re.sub(r"spin: [^\n]*\n", "", text)
    text = text.replace(" ", "").replace("\t", "")
    events = []          # dicts
    cycle_at = None
    off = (0, 0, 0)
    for line in text.split("\n"):
        if "STARTOFCYCLE" in line:
            cycle_at = len(events)
            continue
        if line == "M":
            events.append(dict(kind="mark", off=off))
            continue
        if "X|" not in line:
            continue
        violated = "@A@" in line
        line = line.replace("@A@", "")
        p = line[line.index("X|"):].split("|")
        pre = ints(p[2])
        ev = "T" if p[3] == "T" else ints(p[3])
        choice = int(p[4])
        outs = [ints(m) for m in p[5].split("/") if m]
        post = ints(p[6])
        new_off = tuple(ints(p[8])) if len(p) > 8 and p[8] else off
        events.append(dict(kind="ev", pre=conc_node(pre, off), ev=ev if ev == "T" else conc_msg(ev, off), choice=choice,
                           outs=[conc_msg(m, off) for m in outs], post=conc_node(post, off), off=off, new_off=new_off,
                           raw_ev=ev, raw_outs=outs, violated=violated))
        off = new_off
    return events, cycle_at, off


def fixture(events, cycle_at, unroll, case, init, out_path):
    """Replay by message identity: (emitting step, index in that step's outbox)."""
    seq = [e for e in events if e["kind"] == "ev"]
    n_prefix = sum(1 for e in events[:cycle_at] if e["kind"] == "ev") if cycle_at is not None else len(seq)
    prefix, cyc = seq[:n_prefix], seq[n_prefix:]
    lines = [f"init {case} " + " ".join(init)]
    pending = {}   # shifted-frame message tuple -> list of (step, index); frame changes are applied below
    step = 0

    def emit(e):
        nonlocal step, pending
        if e["raw_ev"] == "T":
            lines.append(f"timer {step} {e['pre'][0]} 0")
        else:
            key = tuple(e["raw_ev"][:9])
            key = key[:9]
            src = pending[key].pop(0)
            if not pending[key]:
                del pending[key]
            lines.append(f"deliver {step} {src[0]} {src[1]} {e['choice']}")
        for i, m in enumerate(e["raw_outs"]):
            pending.setdefault(tuple(m), []).append((step, i))
        # the quotient shifted the frame after this event: rename the pending keys accordingly
        db = e["new_off"][0] - e["off"][0]
        ds = (e["new_off"][1] - e["off"][1], e["new_off"][2] - e["off"][2])
        if db or ds[0] or ds[1]:
            renamed = {}
            for m, v in pending.items():
                m = list(m)
                o = owner(m)
                if o < 2:
                    m[3] -= ds[o]
                if m[0] in (1, 3):
                    m[4] -= db
                if m[0] in (2, 4):
                    m[6] -= db
                if m[0] == 2 and m[7] > 0:
                    m[7] -= db
                renamed.setdefault(tuple(m), []).extend(v)
            pending = renamed
        step += 1

    for e in prefix:
        emit(e)
    for _ in range(unroll):
        for e in cyc:
            emit(e)
    with open(out_path, "w") as fh:
        fh.write("\n".join(lines) + "\n")
    return step


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("replay")
    ap.add_argument("--fixture", nargs=2, metavar=("CASE", "OUT"))
    ap.add_argument("--init", nargs=3, default=["v1", "-", "-"])
    ap.add_argument("--unroll", type=int, default=3)
    args = ap.parse_args()
    events, cycle_at, off = parse(args.replay)
    n = 0
    for i, e in enumerate(events):
        if i == cycle_at and any(x["kind"] == "ev" for x in events[i:]):
            print("---- START OF CYCLE ----")
        if e["kind"] == "mark":
            print("      (fairness bookkeeping: every message pending here is marked and must be delivered before the next mark)")
            continue
        n += 1
        print(f"{n:3d}. {describe(e['pre'], e['ev'], e['choice'], e['outs'], e['post'])}")
        print(f"       -> {node_text(e['post'])}")
        if e["violated"]:
            print("       *** ASSERTION VIOLATED during this event (the simulator still shows the rest of the step) ***")
    if cycle_at is not None:
        start = events[cycle_at]["off"] if cycle_at < len(events) else off
        in_cycle = sum(1 for e in events[cycle_at:] if e["kind"] == "ev")
        if in_cycle == 0:
            print("---- CYCLE: no protocol event; the run stays in this state forever (only the idle step repeats) ----")
        else:
            print("---- END OF CYCLE (the model state here equals the state at START OF CYCLE) ----")
            if any(e.get("new_off", (0, 0, 0)) != (0, 0, 0) for e in events if e["kind"] == "ev"):
                print(f"concrete values grow by this much per cycle (shift applied by the quotient): ballots +{off[0] - start[0]}, "
                      f"s1 session ids +{off[1] - start[1]}, s2 session ids +{off[2] - start[2]}")
    print(f"events: {n}" + ("" if cycle_at is None else f" (prefix {sum(1 for e in events[:cycle_at] if e['kind'] == 'ev')}, cycle {sum(1 for e in events[cycle_at:] if e['kind'] == 'ev')})"))
    if args.fixture:
        steps = fixture(events, cycle_at, args.unroll, args.fixture[0], args.init, args.fixture[1])
        print(f"fixture written: {args.fixture[1]} ({steps} steps, cycle repeated {args.unroll} times)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
