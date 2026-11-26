#!/bin/bash
# Runs the bounded searches and the random walks quoted in REPORT.md.
#   bash run_explorers.sh bfs    -> logs/bfs_runs.log   (about 20 minutes, up to ~3 GB RAM)
#   bash run_explorers.sh rand   -> logs/rand_walks.log (about 10 minutes)
set -uo pipefail
OUT="$(cd "$(dirname "$0")" && pwd)"
cd "$OUT"
run() { echo "\$ $*" >> "$L"; /usr/bin/time -p "$@" >> "$L" 2>&1; echo "exit=$?" >> "$L"; echo >> "$L"; }
if [ "${1:-}" = bfs ]; then
    L=logs/bfs_runs.log; : > "$L"
    run ./build/explore_bfs bfscp 120 2 0 2000000
    run ./build/explore_bfs bfscp 121 2 0 2000000
    run ./build/explore_bfs bfscp 100 2 0 2000000
    run ./build/explore_bfs bfs 100 2 0 6000000
    run ./build/explore_bfs_big bfscp 100 1 1 8000000
    run ./build/explore_bfs_big bfscp 120 1 1 8000000
    run ./build/explore_bfs_big bfscp1 120 3 0 8000000
    run ./build/explore_bfs_big bfscp 120 3 0 8000000
    echo finished >> "$L"
elif [ "${1:-}" = rand ]; then
    L=logs/rand_walks.log; : > "$L"
    seed=100
    for inits in 120 121 122 112 100 102; do
        for mode in rand randp rand1; do
            seed=$((seed + 1))
            run ./build/explore_rand $mode $inits 12 3 20000 800 $seed
        done
    done
    echo finished >> "$L"
else
    echo "usage: run_explorers.sh bfs|rand"; exit 2
fi
