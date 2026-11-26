#!/usr/bin/env python3
"""Print one markdown table row per out/*.log (pan report + wrapper verdict). Reads logs only.

Columns: the model flags (scenario and variant), the compile flags, the pan arguments (property
mode: -a = acceptance cycles of the ltl claim, -f = weak fairness, -mN = depth bound), then what
pan and the capped wrapper reported.
"""
import glob
import os
import re
import sys


def grab(pattern, text, default=""):
    m = re.search(pattern, text, re.M)
    return m.group(1) if m else default


def main():
    here = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "out")
    names = sys.argv[1:] or sorted(os.path.basename(p)[:-4] for p in glob.glob(os.path.join(here, "*.log")))
    print("| Run | model flags (`spin -o2 -a ...`) | cc flags (plus `-O2 -w -DMEMLIM=4096 -DNOREDUCE`) | pan args | errors | states stored | transitions | depth reached | pan time (s) | pan memory (MB) | wrapper wall / peak RSS | finished |")
    print("| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | --- | --- |")
    for n in names:
        path = os.path.join(here, n + ".log")
        t = open(path, errors="replace").read()
        if "# generate:" not in t:
            continue          # not a pan run (e.g. the Go replay logs)
        sflags = grab(r"^# generate: spin \S* ?-a (.*) paxos\.pml$", t, "?")
        cflags = grab(r"^# compile:  cc -O2 -w -DMEMLIM=4096 -DNOREDUCE ?(.*) -o pan pan\.c$", t, "")
        pargs = grab(r"-- \./pan (.*)$", t, "")
        errors = grab(r"errors: (\d+)", t, "?")
        stored = grab(r"^\s*([\d.e+]+) states, stored", t, "?")
        trans = grab(r"^\s*([\d.e+]+) transitions \(", t, "?")
        depth = grab(r"depth reached (\d+)", t, "?")
        el = grab(r"pan: elapsed time ([\d.e+-]+) seconds", t, "<0.01")
        mem = grab(r"^\s*([\d.]+)\s+total actual memory usage", t, "?")
        wall = grab(r"run_capped: \S+ wall=([\d.]+s)", t, "?")
        rss = grab(r"peak_rss=([\d.]+GB)", t, "?")
        verdict = grab(r"run_capped: (\S+) wall", t, "?")
        fin = "yes" if verdict == "finished" else f"NO ({verdict})"
        if "search depth too small" in t:
            fin += " (depth-bounded search, not exhaustive)"
        if "reached -DMEMLIM bound" in t or "out of memory" in t:
            fin = "NO: did not finish (pan reached -DMEMLIM=4096)"
        if errors == "?" and verdict == "finished":
            fin = "no pan report"
        if "-o2" not in t.split("\n")[1]:
            sflags += " (spin without -o2)"
        print(f"| {n} | `{sflags}` | `{cflags}` | `{pargs}` | {errors} | {stored} | {trans} | {depth} | {el} | {mem} | {wall} / {rss} | {fin} |")


if __name__ == "__main__":
    main()
