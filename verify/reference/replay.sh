#!/bin/sh
# usage: replay.sh <fixture> <tag>   (run from repo root)
set -e
R=$(pwd); FX=$1; TAG=$2
printf '{"Replace":{"%s/go_original/pkg/paxos/translation_trace_test.go":"%s/tests/go_oracle_test.go"}}' "$R" "$R" > runs/overlay.json
( cd go_original && PAXOS_TRACE_FIXTURE="$FX" go test -overlay "$R/runs/overlay.json" ./pkg/paxos -run '^TestPaxosTranslationTrace$' -count=1 -v ) | grep '^PAXOS_TRACE' > "runs/$TAG.go.trace"
clang -std=c11 -Wall -Wextra -Werror -pedantic -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -Ic1 c1/paxos.c c1/hash.c tests/trace_format.c tests/trace.c -o runs/trace
PAXOS_TRACE_FIXTURE="$FX" ./runs/trace "$FX" | grep '^PAXOS_TRACE' > "runs/$TAG.c.trace"
echo "$TAG: go_lines=$(wc -l < runs/$TAG.go.trace) c_lines=$(wc -l < runs/$TAG.c.trace) $(cmp -s runs/$TAG.go.trace runs/$TAG.c.trace && echo IDENTICAL || echo DIFFER) sha=$(shasum -a 256 runs/$TAG.go.trace | cut -c1-16)"
