#!/bin/bash
# Sanity check of the explorer's oracle: four deliberately broken COPIES of
# paxos.c are written to build/mutants/ (the input file is not touched) and
# the explorer must report a violation for each of them.
set -uo pipefail
OUT="$(cd "$(dirname "$0")" && pwd)"
IN="$OUT/../input"
M="$OUT/build/mutants"
mkdir -p "$M" "$OUT/logs"
sed 's/if (message->data.propose_request.n > attr->n_p) {/if (message->data.propose_request.n >= attr->n_p) {/' "$IN/paxos.c" > "$M/m1_promise_ge.c"
sed 's/^            proposer->value = message->data.propose_response.v_a;$/            ;/' "$IN/paxos.c" > "$M/m2_no_adoption.c"
sed 's|if (proposer->success_count >= (PaxosInt)(total / 2) + 1) {|if (proposer->success_count >= (PaxosInt)(total / 2)) {|' "$IN/paxos.c" > "$M/m3_quorum_minus_one.c"
sed 's/if (message->data.accept_request.n >= attr->n_p) {/if (true) {/' "$IN/paxos.c" > "$M/m4_accept_anything.c"
for m in m1_promise_ge m2_no_adoption m3_quorum_minus_one m4_accept_anything; do
    if cmp -s "$IN/paxos.c" "$M/$m.c"; then echo "$m: mutation did not apply"; exit 1; fi
    clang -std=c11 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -O1 \
        -DMSGCAP=256 -DMAXN=7 -I "$IN" "$OUT/tests/explore.c" "$M/$m.c" "$IN/hash.c" \
        -o "$M/explore_$m" || exit 1
    "$M/explore_$m" bfscp 120 2 0 1500000 > "$OUT/logs/mutant_$m.log" 2>&1
    echo "exit=$?" >> "$OUT/logs/mutant_$m.log"
    printf '%-22s %s | %s\n' "$m" "$(head -1 "$OUT/logs/mutant_$m.log")" "$(grep '^RESULT' "$OUT/logs/mutant_$m.log")"
done
