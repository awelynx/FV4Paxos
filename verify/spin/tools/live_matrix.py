#!/usr/bin/env python3
"""R52: run the liveness assumption matrix, strictly one verifier run after the other.

  live_matrix.py RETRIES [--crosscheck]

Assumptions (see RESULTS.md for the exact wording):
  D  weak fairness on delivery            pan -f  (process Net)        [--crosscheck: LTL premise []<> quiet]
  T  the timer eventually fires again     LTL premise []<> !(quiet && !done && left > 0)
  Q  the timer is never premature         model flag -DONLYQUIET (guard: quiet && !done)
  W  advance is eventually taken          LTL premise []<> !(majority reached but still waiting)
Property: <> (learned1 && learned2).  When it fails, the same combination is rerun with the goal
weakened to <> (done || retries exhausted) to tell "stuck with retries left" from "budget ran out".

Every run goes through tools/one.sh (capped wrapper).  A counterexample is first searched with small
depth bounds to get a short trail; "holds" is only reported from the unbounded-depth run.
"""
import itertools
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SPIN = os.path.dirname(HERE)
OUT = os.path.join(SPIN, "out")
DEPTHS = ["24", "36", "52", "100000"]


def run_one(name, sflags, panargs, reuse=None):
    env = dict(os.environ)
    if reuse:
        env["REUSE_FROM"] = reuse
    subprocess.run(["sh", os.path.join(HERE, "one.sh"), name, sflags, ""] + panargs, check=True,
                   stdout=subprocess.DEVNULL, env=env)
    log = open(os.path.join(OUT, name + ".log"), errors="replace").read()
    m = re.search(r"errors: (\d+)", log)
    finished = "run_capped: finished" in log
    truncated = "max search depth too small" in log
    stored = re.search(r"^\s*([\d.e+]+) states, stored", log, re.M)
    trans = re.search(r"^\s*([\d.e+]+) transitions \(", log, re.M)
    depth = re.search(r"depth reached (\d+)", log)
    return dict(errors=int(m.group(1)) if m else None, finished=finished, truncated=truncated,
                stored=stored.group(1) if stored else "?", trans=trans.group(1) if trans else "?",
                depth=depth.group(1) if depth else "?")


def stutter_only(name):
    """True when the cycle of the trail contains no step of the model (only never-claim steps).
    pan extends a path that it cut at the depth bound by stuttering; such a "cycle" is an artefact."""
    steps = [l.split(":") for l in open(os.path.join(SPIN, "build", name, "paxos.pml.trail")).read().split()]
    seen_marker = False
    for st in steps:
        if st[0] == "-1":
            seen_marker = True
        elif seen_marker and st[1] != "0":
            return False
    return True


def verify(name, sflags, fair):
    """Returns (verdict, info, name of the run that decided)."""
    first = None
    for d in DEPTHS:
        n = name if d == DEPTHS[-1] else f"{name}_m{d}"
        r = run_one(n, sflags, ["-a"] + (["-f"] if fair else []) + ["-m" + d], reuse=first)
        first = first or n
        if not r["finished"] or r["errors"] is None:
            return "DID NOT FINISH", r, n
        if r["errors"] > 0:
            if stutter_only(n):
                # the depth bound cut the run and the claim stuttered there: not a counterexample, search deeper
                continue
            return "FAILS", r, n
        if not r["truncated"]:
            return "holds", r, n
    return "DID NOT FINISH", r, n


def classify(name, sflags):
    """Replay the trail and describe the state in which the run stays forever."""
    subprocess.run(["sh", os.path.join(HERE, "replay.sh"), name, sflags], check=True, stdout=subprocess.DEVNULL)
    text = open(os.path.join(OUT, name + ".replay.txt"), errors="replace").read()
    text = re.sub(r"spin: [^\n]*\n", "", text).replace(" ", "").replace("\t", "")
    lines = [l for l in text.split("\n") if "X|" in l]
    cyc = text.find("STARTOFCYCLE")
    in_cycle = sum(1 for l in text[cyc:].split("\n") if "X|" in l) if cyc >= 0 else 0
    timers = sum(1 for l in lines if l.split("|")[3] == "T")
    waits = sum(1 for l in lines if l.split("|")[4] == "1")
    g = lines[-1].split("|")[7]
    nodes, pool, budget = g.split("#")
    s1 = [int(x) for x in nodes.split(";")[0].split(",")]
    s2 = [int(x) for x in nodes.split(";")[1].split(",")]
    left = int(budget.split(",")[0])
    pend = 0
    for x in pool.split(","):
        if x and int(x) != 0:
            m = int(x)
            frm, to = (m >> 21) & 3, (m >> 19) & 3
            if not (frm != to and (frm == 2 or to == 2)):
                pend += 1
    done = s1[4] != 0 and s2[4] != 0
    phase = {0: "-", 1: "propose", 2: "accept", 3: "decide"}[s1[6]]
    stuckmaj = s1[6] in (1, 2) and s1[9] >= 2
    if pend:
        kind = "delivery starved: a deliverable message stays pending forever"
    elif left > 0:
        kind = "the timer never fires again although the network is quiet and retries remain"
        if stuckmaj:
            kind += " (s1 is waiting with a majority)"
    elif stuckmaj:
        kind = "budget ran out while s1 waits with a majority (keep-waiting taken in every round that reached one)"
    else:
        kind = "budget ran out and the last round cannot reach a majority (retries wasted by premature timers)"
    desc = (f"{len(lines)} events ({timers} timers, keep-waiting chosen {waits}x), then idle forever; final: "
            f"deliverable pending={pend}, retries left={left}, s1 phase={phase} succ={s1[9]} resp={s1[10]}, "
            f"learned s1={'yes' if s1[4] else 'no'} s2={'yes' if s2[4] else 'no'}")
    return kind, desc, in_cycle


def main():
    retries = sys.argv[1]
    cross = "--crosscheck" in sys.argv
    rows = []
    for d, t, q, w in itertools.product([0, 1], repeat=4):
        tag = "".join(c for c, on in zip("DTQW", (d, t, q, w)) if on) or "none"
        base = f"-DLIVE -DDUMP -DRETRIES={retries}"
        if cross and d:
            base += " -DPREM_A1"
        if t:
            base += " -DPREM_A2"
        if q:
            base += " -DONLYQUIET"
        if w:
            base += " -DPREM_A3"
        prefix = f"r52{'x' if cross else ''}_r{retries}_{tag}"
        fair = bool(d) and not cross
        verdict, info, decided = verify(prefix, base, fair)
        row = dict(tag=tag, d=d, t=t, q=q, w=w, verdict=verdict, info=info, run=decided, kind="", desc="", exh="")
        if verdict == "FAILS":
            row["kind"], row["desc"], in_cycle = classify(decided, base)
            if in_cycle:
                row["desc"] += f" [cycle contains {in_cycle} protocol events]"
            if not cross:
                v2, info2, decided2 = verify(prefix + "_exh", base + " -DGOAL_EXH", fair)
                row["exh"] = v2 + f" ({decided2})"
        rows.append(row)
        print(f"[{prefix}] {verdict} {row['kind']}", flush=True)
    path = os.path.join(OUT, f"r52{'x' if cross else ''}_matrix_r{retries}.md")
    with open(path, "w") as fh:
        enc = "LTL premise `[]<> quiet`" if cross else "`pan -f`"
        fh.write(f"Retries after the first timer: {retries}. D encoded as {enc}.\n\n")
        fh.write("| D delivery fair | T timer fires again | Q timer never premature | W advance eventually | `<> (learned1 && learned2)` | deciding run | states stored / transitions / depth | why it fails | `<> (done or retries exhausted)` |\n")
        fh.write("| :-: | :-: | :-: | :-: | --- | --- | --- | --- | --- |\n")
        for r in rows:
            yn = lambda b: "yes" if b else "-"
            i = r["info"]
            fh.write(f"| {yn(r['d'])} | {yn(r['t'])} | {yn(r['q'])} | {yn(r['w'])} | **{r['verdict']}** | {r['run']} | "
                     f"{i['stored']} / {i['trans']} / {i['depth']} | {r['kind']}{'. ' if r['kind'] else ''}{r['desc']} | {r['exh']} |\n")
    print("matrix written: " + path)


if __name__ == "__main__":
    main()
