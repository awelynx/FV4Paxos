#!/usr/bin/env bash
# verify/cbmc/run.sh -- reproduces every CBMC run of experiments R20, R21, R22.
#
#   verify/cbmc/run.sh                     all groups, one run after another
#   verify/cbmc/run.sh r20 r21             selected groups
#   verify/cbmc/run.sh r22_split_k2        a single run, by name
#
# Groups: r20  r21  r22  r22-sliced  r22-literal  r22-extra  r22-prefix  r22-first
#         r23a  r23b  r24  r25   (single-step contracts, capped at 4 GB / 300 s)
# Environment:
#   CBMC   cbmc binary                         (default: cbmc)
#   LIMIT  wall-clock limit per run in seconds (default: 600)
#   MEM_GB hard memory cap per run in GB       (default: 8)
#
# Every cbmc process is started through verify/tools/run_capped.py: one run at
# a time on this machine, killed when its process group exceeds MEM_GB or LIMIT.
# Never call cbmc for these harnesses without that wrapper, and never start two
# copies of this script in parallel (the wrapper would queue them anyway).
#   OUT    output directory                    (default: verify/cbmc/logs)
#
# Per run NAME it writes  OUT/NAME.cmd (the exact command), OUT/NAME.log
# (cbmc stdout+stderr), OUT/NAME.time (/usr/bin/time -l) and appends one line
# to OUT/summary.tsv.  A run that hits the limit is recorded as
# "DID-NOT-FINISH", never as a pass.  Nothing outside OUT is written.

set -u
cd "$(dirname "$0")/../.." || exit 1

CBMC=${CBMC:-cbmc}
LIMIT=${LIMIT:-600}
OUT=${OUT:-verify/cbmc/logs}
mkdir -p "$OUT"

MEM_GB=${MEM_GB:-8}
CAPPED=(python3 verify/tools/run_capped.py --mem-gb "$MEM_GB" --time-s "$LIMIT" --)

SUMMARY="$OUT/summary.tsv"
if [ ! -s "$SUMMARY" ]; then
    printf 'run\tverdict\texpected\texit\twall_s\tmax_rss_MB\tprogram_steps\tvariables\tclauses\tdetail\n' > "$SUMMARY"
fi

# ---------------------------------------------------------------- options ---
# Q1 checks.  Most are on by default in CBMC 6; they are spelled out so the
# command line says what was checked.  --memory-leak-check, --memory-cleanup-check
# and --pointer-overflow-check are not defaults.
CHECKS=(--bounds-check --pointer-check --pointer-primitive-check --pointer-overflow-check
        --signed-overflow-check --div-by-zero-check --undefined-shift-check
        --memory-leak-check --memory-cleanup-check --unwinding-assertions)
COMMON=(--drop-unused-functions --verbosity 8)
MAYFAIL=(--malloc-may-fail --malloc-fail-null)   # CBMC 6 default, made explicit
NOFAIL=(--no-malloc-may-fail)

SELECT=("$@")
[ ${#SELECT[@]} -eq 0 ] && SELECT=(all)

wanted() { # wanted GROUP NAME
    local s
    for s in "${SELECT[@]}"; do
        [ "$s" = all ] || [ "$s" = "$1" ] || [ "$s" = "$2" ] && return 0
    done
    return 1
}

# run GROUP NAME EXPECTED cbmc-args...
#   EXPECTED: PASS | FAIL | COVER | INFO | ANY   (only used to flag surprises)
run() {
    local group=$1 name=$2 expected=$3
    shift 3
    wanted "$group" "$name" || return 0

    local log="$OUT/$name.log" tm="$OUT/$name.time"
    { printf '%q ' "$CBMC" "$@"; printf '\n'; } > "$OUT/$name.cmd"
    printf '%-28s ' "$name"

    local start=$SECONDS rc
    : > "$tm"
    if [ "$(uname)" = Darwin ]; then
        "${CAPPED[@]}" /usr/bin/time -l -o "$tm" "$CBMC" "$@" > "$log" 2>&1
        rc=$?
    else
        "${CAPPED[@]}" "$CBMC" "$@" > "$log" 2>&1
        rc=$?
    fi

    local wall rss
    wall=$(awk '/ real /{print $1; exit}' "$tm")
    [ -z "$wall" ] && wall=$((SECONDS - start))
    rss=$(awk '/maximum resident set size/{printf "%.0f", $1/1048576; exit}' "$tm")
    # a killed run leaves no time file: fall back to the wrapper's polled peak
    [ -z "$rss" ] && rss=$(sed -n 's/^run_capped: .* peak_rss=\([0-9.]*\)GB.*/\1/p' "$log" | awk '{printf "%.0f", $1*1024}')
    [ -z "$rss" ] && rss=NA

    local steps vars clauses
    steps=$(sed -n 's/^size of program expression: \([0-9]*\) steps.*/\1/p' "$log" | tail -1)
    vars=$(sed -n 's/^\([0-9]*\) variables, \([0-9]*\) clauses.*/\1/p' "$log" | tail -1)
    clauses=$(sed -n 's/^\([0-9]*\) variables, \([0-9]*\) clauses.*/\2/p' "$log" | tail -1)

    local verdict detail=""
    if [ "$rc" -eq 137 ]; then
        verdict="MEMORY-LIMIT"
        detail="killed at the ${MEM_GB} GB memory cap; last phase: $(grep -E '^(Starting Bounded|converting SSA|Running propositional|Runtime|Passing problem)' "$log" | tail -1)"
    elif [ "$rc" -eq 124 ]; then
        verdict="DID-NOT-FINISH"
        detail="killed at the ${LIMIT}s limit; last phase: $(grep -E '^(Starting Bounded|converting SSA|Running propositional|Runtime|Passing problem)' "$log" | tail -1)"
    elif grep -q '^VERIFICATION SUCCESSFUL' "$log"; then
        verdict="PASS"
        detail=$(grep -E '^\*\* [0-9]+ of [0-9]+ failed' "$log" | tail -1)
    elif grep -q '^VERIFICATION FAILED' "$log"; then
        verdict="FAIL"
        detail="$(grep -E '^\*\* [0-9]+ of [0-9]+ failed' "$log" | tail -1) :: $(grep -E ': FAILURE$' "$log" | tr '\n' ';')"
    elif grep -q -E '^\*\* [0-9]+ of [0-9]+ covered' "$log"; then
        verdict="COVER"
        detail=$(grep -E '^\*\* [0-9]+ of [0-9]+ covered' "$log" | tail -1)
    elif [ "$rc" -eq 0 ] && [ "$expected" = INFO ]; then
        verdict="INFO"
    else
        verdict="ERROR"
        detail="exit $rc: $(grep -v '^$' "$log" | tail -1)"
    fi

    local flag=""
    [ "$expected" != ANY ] && [ "$expected" != "$verdict" ] && flag="   <-- expected $expected"
    printf '%-15s %8ss %7s MB  %s%s\n' "$verdict" "$wall" "$rss" "${detail:0:150}" "$flag"
    printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$name" "$verdict" "$expected" "$rc" "$wall" "$rss" \
        "${steps:-NA}" "${vars:-NA}" "${clauses:-NA}" "$detail" >> "$SUMMARY"
}

# ------------------------------------------------------------------- R20 ---
run r20 r20_version INFO --version
run r20 r20_smoke_pass PASS verify/cbmc/r20_smoke.c
run r20 r20_smoke_fail FAIL -DSMOKE_FAIL verify/cbmc/r20_smoke.c --trace

# ------------------------------------------------------------------- R21 ---
R21_ORIG=(-I c1 verify/cbmc/r21_prepare.c c1/paxos.c)
R21_K4=(-I c1 verify/cbmc/r21_prepare.c verify/cbmc/mutants/k4_paxos.c)

run r21 r21_show_loops INFO "${R21_ORIG[@]}" --drop-unused-functions --show-loops
run r21 r21_show_properties INFO "${R21_ORIG[@]}" "${CHECKS[@]}" "${MAYFAIL[@]}" --drop-unused-functions --show-properties

# the contract; allocation may fail (PAXOS_NO_MEMORY allowed, must not leak)
run r21 r21_orig_mayfail PASS "${R21_ORIG[@]}" "${CHECKS[@]}" "${MAYFAIL[@]}" "${COMMON[@]}"
# the contract; allocation cannot fail, so the status must be PAXOS_OK
run r21 r21_orig_nofail PASS -DR21_NO_ALLOC_FAIL "${R21_ORIG[@]}" "${CHECKS[@]}" "${NOFAIL[@]}" "${COMMON[@]}"

# non-vacuity (a): reachability goals, assertion coverage, location and branch coverage
run r21 r21_cover_goals COVER -DR21_COVER "${R21_ORIG[@]}" "${MAYFAIL[@]}" --drop-unused-functions --cover cover
run r21 r21_cover_assertions COVER "${R21_ORIG[@]}" --no-standard-checks "${MAYFAIL[@]}" --drop-unused-functions --cover assertion
run r21 r21_cover_location COVER "${R21_ORIG[@]}" "${MAYFAIL[@]}" --drop-unused-functions --cover location
run r21 r21_cover_branch COVER "${R21_ORIG[@]}" "${MAYFAIL[@]}" --drop-unused-functions --cover branch

# non-vacuity (c): the K4 mutant must be rejected
run r21 r21_k4_mutant FAIL "${R21_K4[@]}" "${CHECKS[@]}" "${MAYFAIL[@]}" "${COMMON[@]}" --compact-trace
run r21 r21_k4_mutant_nofail FAIL -DR21_NO_ALLOC_FAIL "${R21_K4[@]}" "${CHECKS[@]}" "${NOFAIL[@]}" "${COMMON[@]}"

# ------------------------------------------------------------------- R22 ---
# r22 GROUP NAME EXPECTED K SCHED SPLIT ALLOC extra-cbmc-args...
#   SCHED: orig  = fuzzing/schedule.{c,h}, pool of 192 messages
#          small = verify/cbmc/sched_small copy, PAXOS_SCHEDULE_STEPS = K, pool of 3*K
#   SPLIT: 0 = literal mirror of fuzz.c, 1 = case split over the event,
#          2 = case split over the event and pending_count (see r22_schedule.c)
#   ALLOC: nofail | mayfail
r22() {
    local group=$1 name=$2 expected=$3 k=$4 sched=$5 split=$6 alloc=$7
    shift 7
    local pool=$((3 * k + 1))          # loops over the pending pool: at most 3*K iterations
    local harness=$((3 * k + 1))       # loops of r22_step: at most max(6, 3*(K-1)) iterations
    [ "$harness" -lt 7 ] && harness=7
    local unwindset="paxos_schedule_decode.0:$pool,paxos_schedule_decode.1:$pool,paxos_schedule_consistent.2:$pool,main.0:$((k + 1))"
    local args=(-DR22_STEPS="$k" -DR22_SPLIT="$split")
    if [ "$split" != 0 ]; then
        unwindset="$unwindset,r22_step.0:$harness,r22_step.1:$harness,r22_step.2:$harness,r22_step.3:$harness"
    fi
    if [ "$sched" = orig ]; then
        args+=(-I fuzzing verify/cbmc/r22_schedule.c fuzzing/schedule.c c1/paxos.c)
    else
        args+=(-DR22_SCHEDULE_STEPS="$k" -I c1 -I verify/cbmc/sched_small
               verify/cbmc/r22_schedule.c verify/cbmc/sched_small/schedule.c c1/paxos.c)
    fi
    if [ "$alloc" = mayfail ]; then
        args+=("${MAYFAIL[@]}")
    else
        args+=("${NOFAIL[@]}")
    fi
    # every other loop iterates at most 3 times (3 nodes, 3 peers, 3 messages,
    # 2-byte addresses, 2-character values), hence --unwind 4
    run "$group" "$name" "$expected" "${args[@]}" "${COMMON[@]}" --object-bits 16 \
        --unwind 4 --unwindset "$unwindset" "$@"
}

FAST=(--slice-formula --symex-cache-dereferences)

run r22 r22_show_loops INFO -DR22_STEPS=2 -DR22_SPLIT=2 -DR22_SCHEDULE_STEPS=2 \
    -I c1 -I verify/cbmc/sched_small verify/cbmc/r22_schedule.c verify/cbmc/sched_small/schedule.c c1/paxos.c \
    --drop-unused-functions --show-loops

# main series: reduced pool, case split, allocation cannot fail, all checks
r22 r22 r22_split_k1 ANY 1 small 1 nofail "${CHECKS[@]}"
r22 r22 r22_split_k2 ANY 2 small 1 nofail "${CHECKS[@]}"
r22 r22 r22_split_k3 ANY 3 small 1 nofail "${CHECKS[@]}"
r22 r22 r22_split_k4 ANY 4 small 1 nofail "${CHECKS[@]}"
r22 r22 r22_split_k6 ANY 6 small 1 nofail "${CHECKS[@]}"

# same series with formula slicing and the symex dereference cache
r22 r22-sliced r22_sliced_k1 ANY 1 small 1 nofail "${CHECKS[@]}" "${FAST[@]}"
r22 r22-sliced r22_sliced_k2 ANY 2 small 1 nofail "${CHECKS[@]}" "${FAST[@]}"
r22 r22-sliced r22_sliced_k3 ANY 3 small 1 nofail "${CHECKS[@]}" "${FAST[@]}"
r22 r22-sliced r22_sliced_k4 ANY 4 small 1 nofail "${CHECKS[@]}" "${FAST[@]}"
r22 r22-sliced r22_sliced_k6 ANY 6 small 1 nofail "${CHECKS[@]}" "${FAST[@]}"

# K = 2 and K = 3 again with the additional split over pending_count
r22 r22-sliced r22_count_k2 ANY 2 small 2 nofail "${CHECKS[@]}" "${FAST[@]}"
r22 r22-sliced r22_count_k3 ANY 3 small 2 nofail "${CHECKS[@]}" "${FAST[@]}"

# the literal mirror of fuzz.c (no case split): what was tried first
r22 r22-literal r22_literal_orig_k2 ANY 2 orig 0 nofail "${CHECKS[@]}"
r22 r22-literal r22_literal_small_k1 ANY 1 small 0 nofail "${CHECKS[@]}"
r22 r22-literal r22_literal_small_k2 ANY 2 small 0 nofail "${CHECKS[@]}"

# extras
#  - original 192-message scheduler with the case split
r22 r22-extra r22_orig_split_k1 ANY 1 orig 1 nofail "${CHECKS[@]}"
r22 r22-extra r22_orig_split_k2 ANY 2 orig 1 nofail "${CHECKS[@]}"
#  - CBMC's default allocation model (malloc may return NULL) against the
#    fuzz.c checks: expected to fail on PAXOS_NO_MEMORY
r22 r22-extra r22_mayfail_k1 FAIL 1 small 1 mayfail "${CHECKS[@]}"
#    the two counterexamples, one property each, with a compact trace
r22 r22-extra r22_mayfail_k1_trace_init FAIL 1 small 1 mayfail "${CHECKS[@]}" --compact-trace --property main.assertion.1
r22 r22-extra r22_mayfail_k1_trace_step FAIL 1 small 1 mayfail "${CHECKS[@]}" --compact-trace --property main.assertion.3
#  - malloc may fail and PAXOS_NO_MEMORY is an accepted outcome
r22 r22-extra r22_nomem_k1 ANY 1 small 1 mayfail -DR22_ALLOW_NO_MEMORY "${CHECKS[@]}"
r22 r22-extra r22_nomem_k2 ANY 2 small 1 mayfail -DR22_ALLOW_NO_MEMORY "${CHECKS[@]}" "${FAST[@]}"
#  - reachability goals after the last step (cannot be combined with unwinding assertions)
r22 r22-extra r22_cover_k2 COVER 2 small 1 nofail -DR22_COVER --no-unwinding-assertions --cover cover
#  - the unwinding bounds are not slack: one less and an unwinding assertion fails
#      K = 1 with --unwind 3 instead of 4
run r22-extra r22_unwind_probe_k1 FAIL -DR22_STEPS=1 -DR22_SPLIT=1 -DR22_SCHEDULE_STEPS=1 \
    -I c1 -I verify/cbmc/sched_small verify/cbmc/r22_schedule.c verify/cbmc/sched_small/schedule.c c1/paxos.c \
    "${NOFAIL[@]}" "${COMMON[@]}" --object-bits 16 --unwind 3 \
    --unwindset paxos_schedule_decode.0:4,paxos_schedule_decode.1:4,paxos_schedule_consistent.2:4,main.0:2,r22_step.0:7,r22_step.1:7,r22_step.2:7,r22_step.3:7 \
    "${CHECKS[@]}"
#      K = 2 with the pending-pool loops bounded by 3*K = 6 instead of 3*K + 1 = 7
run r22-extra r22_unwind_probe_k2 FAIL -DR22_STEPS=2 -DR22_SPLIT=1 -DR22_SCHEDULE_STEPS=2 \
    -I c1 -I verify/cbmc/sched_small verify/cbmc/r22_schedule.c verify/cbmc/sched_small/schedule.c c1/paxos.c \
    "${NOFAIL[@]}" "${COMMON[@]}" --object-bits 16 --unwind 4 \
    --unwindset paxos_schedule_decode.0:6,paxos_schedule_decode.1:6,paxos_schedule_consistent.2:6,main.0:3,r22_step.0:7,r22_step.1:7,r22_step.2:7,r22_step.3:7 \
    "${CHECKS[@]}" "${FAST[@]}"

# ------------------------------------------------------------ R22 prefix ---
# Not in the experiment plan.  The first m steps replay the fixed 12-step
# decision schedule of r22_schedule.c (constants, no nondeterminism); only the
# last f steps are nondeterministic.  K = m + f.
#  - the 12-step schedule alone, literal harness
r22 r22-prefix r22p_replay12 ANY 12 small 0 nofail -DR22_PREFIX_LEN=12 "${CHECKS[@]}"
r22 r22-prefix r22p_replay12_cover COVER 12 small 0 nofail -DR22_PREFIX_LEN=12 -DR22_COVER --no-unwinding-assertions --cover cover
#  - every prefix followed by one nondeterministic step
for m in 1 2 3 4 5 6 7 8 9 10 11 12; do
    r22 r22-prefix "r22p_m$(printf %02d "$m")_f1" ANY $((m + 1)) small 1 nofail -DR22_PREFIX_LEN="$m" "${CHECKS[@]}"
done
#  - three prefixes followed by two nondeterministic steps
r22 r22-prefix r22p_m03_f2 ANY 5 small 1 nofail -DR22_PREFIX_LEN=3 "${CHECKS[@]}" "${FAST[@]}"
r22 r22-prefix r22p_m05_f2 ANY 7 small 1 nofail -DR22_PREFIX_LEN=5 "${CHECKS[@]}" "${FAST[@]}"
r22 r22-prefix r22p_m09_f2 ANY 11 small 1 nofail -DR22_PREFIX_LEN=9 "${CHECKS[@]}" "${FAST[@]}"

# ------------------------------------------------- R22, K = 3 by first event ---
# From the initial state the pool is empty, so paxos_schedule_decode can only
# return a timeout or a proposal on one of the three nodes: 9 events.  The run
# r22f_cases checks that claim for every (opcode, selector).  Each of the 9 runs
# below fixes the first step to one of them and leaves steps 2 and 3
# nondeterministic; together they cover every 3-step execution.
run r22-first r22f_cases PASS -I c1 -I verify/cbmc/sched_small -DR22_SCHEDULE_STEPS=1 \
    verify/cbmc/r22_first_cases.c verify/cbmc/sched_small/schedule.c c1/paxos.c \
    "${NOFAIL[@]}" "${COMMON[@]}" --object-bits 16 --unwind 4 "${CHECKS[@]}"
for first in "3 1" "3 2" "3 0" "4 0" "5 0" "4 1" "5 1" "4 2" "5 2"; do
    set -- $first
    r22 r22-first "r22f_op$1_n$2_f2" ANY 3 small 1 nofail -DR22_PREFIX_LEN=1 \
        -DR22_P0_OP="$1" -DR22_P0_SEL="$2" "${CHECKS[@]}" "${FAST[@]}"
done

# ------------------------------------- R23a, R23b, R24, R25: single-step contracts ---
# One handler call on an arbitrary pre-state (verify/cbmc/contract.h), like R21.
# These runs use the limits of verify/tools/cbmc_capped (4 GB, 300 s) whatever
# MEM_GB and LIMIT say.
run1() {
    local MEM_GB=4 LIMIT=300
    local CAPPED=(python3 verify/tools/run_capped.py --mem-gb 4 --time-s 300 --)
    run "$@"
}

# contract GROUP NAME HARNESS extra-defines...
#   NAME_mayfail  allocation may fail: PAXOS_NO_MEMORY allowed, must not leak
#   NAME_nofail   allocation cannot fail: PAXOS_NO_MEMORY must not occur
#   NAME_cover    reachability goals of the harness
contract() {
    local group=$1 name=$2 harness=$3
    shift 3
    run1 "$group" "${name}_mayfail" PASS "$@" -I c1 "verify/cbmc/$harness" c1/paxos.c \
        "${CHECKS[@]}" "${MAYFAIL[@]}" "${COMMON[@]}" --unwind 4
    run1 "$group" "${name}_nofail" PASS "$@" -DCONTRACT_NO_ALLOC_FAIL -I c1 "verify/cbmc/$harness" c1/paxos.c \
        "${CHECKS[@]}" "${NOFAIL[@]}" "${COMMON[@]}" --unwind 4
    run1 "$group" "${name}_cover" COVER "$@" -DCONTRACT_COVER -I c1 "verify/cbmc/$harness" c1/paxos.c \
        "${MAYFAIL[@]}" --drop-unused-functions --unwind 4 --no-unwinding-assertions --cover cover
}

# mutant GROUP NAME HARNESS MUTANT extra-defines...   (must FAIL)
mutant() {
    local group=$1 name=$2 harness=$3 mutant=$4
    shift 4
    run1 "$group" "$name" FAIL "$@" -I c1 "verify/cbmc/$harness" "verify/cbmc/mutants/$mutant.c" \
        "${CHECKS[@]}" "${MAYFAIL[@]}" "${COMMON[@]}" --unwind 4
}

# R23a: acceptor, PAXOS_ACCEPT_REQUEST
contract r23a r23a_accept r23a_accept.c
mutant r23a r23a_mut_strict r23a_accept.c m23a_strict
mutant r23a r23a_mut_reply_after r23a_accept.c m23a_reply_after

# R23b: PAXOS_DECIDE_REQUEST
contract r23b r23b_decide r23b_decide.c
mutant r23b r23b_mut_no_va r23b_decide.c m23b_no_va

# R24: proposer, PAXOS_PROPOSE_RESPONSE and PAXOS_ACCEPT_RESPONSE
#   the contract in the form the code has, arbitrary counters
contract r24 r24_reply r24_reply.c
#   plus the plain-language clauses N1..N3, with the counter invariants I1, I2 assumed
contract r24 r24_reply_inv r24_reply.c -DR24_INVARIANTS -DR24_NARRATIVE
#   the plain-language clauses WITHOUT the invariants: expected to fail
run1 r24 r24_narrative_noinv FAIL -DR24_NARRATIVE -I c1 verify/cbmc/r24_reply.c c1/paxos.c \
    "${CHECKS[@]}" "${MAYFAIL[@]}" "${COMMON[@]}" --unwind 4 --compact-trace
mutant r24 r24_mut_no_dedupe r24_reply.c m24_no_dedupe
mutant r24 r24_mut_adopt_ge r24_reply.c m24_adopt_ge
mutant r24 r24_mut_majority r24_reply.c m24_majority
mutant r24 r24_mut_majority_inv r24_reply.c m24_majority -DR24_INVARIANTS -DR24_NARRATIVE

# R25: paxos_start_propose (in place) and paxos_trigger_timer
contract r25 r25_start r25_propose.c
contract r25 r25_trigger r25_propose.c -DR25_TRIGGER
mutant r25 r25_mut_same_n_start r25_propose.c m25_same_n
mutant r25 r25_mut_same_n_trigger r25_propose.c m25_same_n -DR25_TRIGGER
mutant r25 r25_mut_keep_n_a_max r25_propose.c m25_keep_n_a_max
mutant r25 r25_mut_trigger_in_place r25_propose.c m25_trigger_in_place -DR25_TRIGGER

echo "summary: $SUMMARY"
