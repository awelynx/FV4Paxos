#!/bin/bash
# Builds every check under tests/ into build/. Run from anywhere:
#   bash build.sh            # build everything
#   bash build.sh t07_...    # build one directed test
set -euo pipefail
OUT="$(cd "$(dirname "$0")" && pwd)"
IN="$OUT/../input"
FLAGS=(-std=c11 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -Wall -Wextra)
mkdir -p "$OUT/build"

build_explorers() {
    # -O1 is added only to the explorer binaries, for speed.
    clang "${FLAGS[@]}" -O1 -DMSGCAP=256 -DMAXN=7 -I "$IN" \
        "$OUT/tests/explore.c" "$IN/paxos.c" "$IN/hash.c" -o "$OUT/build/explore_bfs"
    clang "${FLAGS[@]}" -O1 -DMSGCAP=1024 -DMAXN=7 -I "$IN" \
        "$OUT/tests/explore.c" "$IN/paxos.c" "$IN/hash.c" -o "$OUT/build/explore_bfs_big"
    clang "${FLAGS[@]}" -O1 -DMSGCAP=4096 -DMAXN=40 -DSELFCAP=128 -I "$IN" \
        "$OUT/tests/explore.c" "$IN/paxos.c" "$IN/hash.c" -o "$OUT/build/explore_rand"
}

build_test() {
    local name="$1"
    if grep -q 'INCLUDES_PAXOS_C' "$OUT/tests/$name.c"; then
        # the test #includes paxos.c itself (to wrap the allocator)
        clang "${FLAGS[@]}" -I "$IN" "$OUT/tests/$name.c" "$IN/hash.c" -o "$OUT/build/$name"
    else
        clang "${FLAGS[@]}" -I "$IN" "$OUT/tests/$name.c" "$IN/paxos.c" "$IN/hash.c" \
            -o "$OUT/build/$name"
    fi
}

if [ $# -ge 1 ]; then
    if [ "$1" = explorers ]; then build_explorers; else build_test "$1"; fi
    exit 0
fi
build_explorers
for src in "$OUT"/tests/t*.c; do
    build_test "$(basename "$src" .c)"
done
echo "build ok"
