#!/usr/bin/env python3
"""Independent count of the protocol graph explored by pan, and comparison with the Go export.

Input: stdout of a pan built with `spin -a -DDUMP ...` and `cc -DPRINTF ...`.  Every executed
transition prints one line

    X|<global before>|<handling node before>|<event>|<choice>|<outbox>|<handling node after>|<global after>

The global state is printed from the Promela variables themselves (three nodes, the sorted pool,
the timer budget), so the counts below do not depend on SPIN's state vector (process counters,
hash table).  Nothing here reads pan's own statistics.

  conformance.py DUMP [--go EXPORT --iv0 v1 --iv1 -] [--expect-states N --expect-edges M ...]
                      [--root-equals-terminal-of OTHER_DUMP] [--list-terminals]
"""
import argparse
import collections
import sys

PHASE = {0: "", 1: "propose", 2: "accept", 3: "decide"}
VAL = {0: "nil", 1: "s:v1", 2: "s:v2"}
NAME = ["s1", "s2", "s3"]


def go_node(fields, initial):
    me, np_, na, va, agreed, n, phase, mx, value, success, responses, bits, session = fields
    bitstr = "".join("1" if (bits >> i) & 1 else "0" for i in range(3))
    return (
        f"me={me} np={np_} na={na} va={VAL[va]} agreed={VAL[agreed]} n={n} phase={PHASE[phase]} "
        f"max={mx} value={VAL[value]} success={success} responses={responses} bits={bitstr} "
        f"session={session} initial={initial[me]} timer=true"
    )


def go_msg(fields):
    ty, frm, to, sid, n, ok, np_, na, v = fields
    f, t = NAME[frm], NAME[to]
    okb = "true" if ok else "false"
    if ty == 1:
        return f"PRQ {f} {t} {sid} {n}"
    if ty == 2:
        return f"PRS {f} {t} {sid} {okb} {np_} {na} {VAL[v]}"
    if ty == 3:
        return f"ARQ {f} {t} {sid} {n} {VAL[v]}"
    if ty == 4:
        return f"ARS {f} {t} {sid} {okb} {np_}"
    if ty == 5:
        return f"DRQ {f} {t} {sid} {VAL[v]}"
    raise ValueError(fields)


def ints(text):
    return tuple(int(x) for x in text.split(","))


def read_dump(path, local_only=False, passthrough=None):
    """Returns (edges, local, n_lines).  With local_only the lines are streamed and only the
    (node state, event) -> successors relation is kept (use it for large runs, `-` = stdin)."""
    edges = []
    local = collections.defaultdict(set)
    n = 0
    fh = sys.stdin if path == "-" else open(path, errors="replace")
    other = open(passthrough, "a") if passthrough else None
    for line in fh:
        if not line.startswith("X|"):
            if other:
                other.write(line)
            continue
        n += 1
        p = line.strip().split("|")
        g, lpre, ev, choice, out, lpost, g2 = p[1:8]
        outs = tuple(ints(m) for m in out.split("/") if m)
        event = "T" if ev == "T" else ints(ev)
        if local_only:
            local[(ints(lpre), event)].add((ints(lpost), outs))
        else:
            edges.append((g, ints(lpre), event, int(choice), outs, ints(lpost), g2))
    if other:
        other.close()
    return edges, local, n


def read_go(path):
    recs = {}
    state = event = None
    succs = []
    cur = None
    with open(path) as fh:
        for line in fh:
            line = line.rstrip("\n")
            if line.startswith("STATE "):
                state = line[6:]
            elif line.startswith("EVENT "):
                event = line[6:]
            elif line.startswith("SUCC "):
                cur = [line[5:], []]
                succs.append(cur)
            elif line.startswith("MSG ") and cur is not None:
                cur[1].append(line[4:])
            elif line == "END":
                recs[(state, event)] = frozenset((s, tuple(m)) for s, m in succs)
                state = event = cur = None
                succs = []
    return recs


def analyse(edges):
    states = set()
    out_edges = collections.defaultdict(list)
    targets = set()
    for g, lpre, ev, choice, outs, lpost, g2 in edges:
        states.add(g)
        states.add(g2)
        out_edges[g].append((ev, choice, g2))
        targets.add(g2)
    roots = [s for s in states if s not in targets]
    terminals = [s for s in states if s not in out_edges]
    # BFS depth
    depth = {}
    frontier = list(roots)
    for r in roots:
        depth[r] = 0
    while frontier:
        nxt = []
        for s in frontier:
            for _, _, t in out_edges.get(s, ()):
                if t not in depth:
                    depth[t] = depth[s] + 1
                    nxt.append(t)
        frontier = nxt
    per_delivery = collections.Counter()
    for g, lpre, ev, choice, outs, lpost, g2 in edges:
        if ev != "T":
            per_delivery[(g, ev)] += 1
    # NOTE: two identical pending messages would give two lines per successor; not seen in these scenarios
    two = sum(1 for c in per_delivery.values() if c == 2)
    one = sum(1 for c in per_delivery.values() if c == 1)
    other = sum(1 for c in per_delivery.values() if c not in (1, 2))
    local = collections.defaultdict(set)
    for g, lpre, ev, choice, outs, lpost, g2 in edges:
        local[(lpre, ev)].add((lpost, outs))
    return dict(
        states=states, roots=roots, terminals=terminals, depth=depth, two=two, one=one, other=other,
        deliveries=len(per_delivery), local=local,
    )


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dump")
    ap.add_argument("--go")
    ap.add_argument("--iv0", default="v1")
    ap.add_argument("--iv1", default="-")
    ap.add_argument("--expect-states", type=int)
    ap.add_argument("--expect-edges", type=int)
    ap.add_argument("--expect-depth", type=int)
    ap.add_argument("--expect-terminals", type=int)
    ap.add_argument("--expect-two", type=int)
    ap.add_argument("--expect-local", type=int)
    ap.add_argument("--root-equals-terminal-of")
    ap.add_argument("--list-terminals", action="store_true")
    ap.add_argument("--local-only", action="store_true", help="stream; only the local transition relation")
    ap.add_argument("--passthrough", help="append every other input line (pan's own report) to this file")
    args = ap.parse_args()

    edges, local, n_lines = read_dump(args.dump, args.local_only, args.passthrough)
    ok = True

    def check(label, got, want):
        nonlocal ok
        if want is None:
            print(f"{label}: {got}")
        else:
            verdict = "MATCH" if got == want else "MISMATCH"
            ok = ok and got == want
            print(f"{label}: {got} (reference {want}) {verdict}")

    if args.local_only:
        a = dict(local=local)
        check("edges (printed transitions)", n_lines, args.expect_edges)
    else:
        a = analyse(edges)
        check("distinct global states (printed keys)", len(a["states"]), args.expect_states)
        check("edges (printed transitions)", len(edges), args.expect_edges)
        check("max BFS depth from the root", max(a["depth"].values()) if a["depth"] else 0, args.expect_depth)
        print(f"root states (never a target): {len(a['roots'])}")
        check("terminal states (no outgoing edge)", len(a["terminals"]), args.expect_terminals)
        print(f"(global state, delivery) pairs: {a['deliveries']} = {a['one']} with one successor + {a['two']} with two + {a['other']} other")
        check("deliveries with two successors", a["two"], args.expect_two)
    check("distinct (node state, event) local transitions", len(a["local"]), args.expect_local)
    by_kind = collections.Counter("TIMER" if ev == "T" else {1: "PRQ", 2: "PRS", 3: "ARQ", 4: "ARS", 5: "DRQ"}[ev[0]] for (_, ev) in a["local"])
    print("local transitions by event: " + " ".join(f"{k}={v}" for k, v in sorted(by_kind.items())))
    print(f"local transitions with two successors: {sum(1 for v in a['local'].values() if len(v) == 2)}; successors in total: {sum(len(v) for v in a['local'].values())}")
    if args.list_terminals and not args.local_only:
        for t in a["terminals"]:
            print("terminal: " + t)

    if args.root_equals_terminal_of:
        other = analyse(read_dump(args.root_equals_terminal_of)[0])
        # compare node parts and the non-empty pool entries (pool sizes may differ between builds)
        def canon(g):
            nodes, pool, budget = g.split("#")
            return nodes, tuple(x for x in pool.split(",") if x and x != "0")
        same = len(a["roots"]) == 1 and len(other["terminals"]) == 1 and canon(a["roots"][0]) == canon(other["terminals"][0])
        ok = ok and same
        print(f"root state equals the unique terminal state of {args.root_equals_terminal_of}: {same}")

    if args.go:
        initial = [("nil" if v == "-" else "s:" + v) for v in (args.iv0, args.iv1, "-")]
        go = read_go(args.go)
        model = {}
        for (lpre, ev), succs in a["local"].items():
            key = (go_node(lpre, initial), "TIMER" if ev == "T" else "MSG " + go_msg(ev))
            model[key] = frozenset((go_node(lp, initial), tuple(go_msg(m) for m in outs)) for lp, outs in succs)
        only_go = sorted(k for k in go if k not in model)
        only_model = sorted(k for k in model if k not in go)
        differ = sorted(k for k in go if k in model and go[k] != model[k])
        print(f"Go export: {len(go)} records; model: {len(model)} local transitions")
        print(f"records only in Go: {len(only_go)}; only in the model: {len(only_model)}; same (state,event) but different successor set: {len(differ)}")
        for k in (only_go + only_model + differ)[:5]:
            print("  example: ", k)
            print("     go:    ", sorted(go.get(k, [])))
            print("     model: ", sorted(model.get(k, [])))
        same = not only_go and not only_model and not differ
        ok = ok and same
        print("local transition relation identical to the Go export (states, events, successor sets, ordered outboxes): " + str(same))

    print("RESULT: " + ("ALL CHECKS PASSED" if ok else "SOME CHECK FAILED"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
