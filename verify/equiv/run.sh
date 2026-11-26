#!/bin/sh
# Reproduces the equiv experiments. Run from the repository root.
#
#   sh verify/equiv/run.sh           default: R01, R02 on S0, R04 (K4, K5),
#                                    R02 on the small scenarios S1a S1c S2a S3
#                                    S3d S3r, R10 path replay, R11 equality
#                                    helpers, Go coverage. About 30 s,
#                                    below 1 GB.
#   sh verify/equiv/run.sh large     ONLY the million-state scenarios S2b, S1b,
#                                    S2c, one at a time, each through
#                                    verify/tools/run_capped.py (8 GB, 900 s).
#                                    Needs the outputs of a default run.
#                                    About four minutes. Scenario names may
#                                    follow to run a subset, for example
#                                    "large S2c"; the summary of a subset goes
#                                    to out/summary_large_<names>.txt.
#   sh verify/equiv/run.sh report    no search at all: rebuilds the table, the
#                                    coverage union and the handler-branch
#                                    census from the outputs already in out/.
#
# Nothing here runs in parallel or in the background. Writes only under
# verify/equiv/: binaries and bulky scratch files in build/, evidence in out/.
# go_original/, c0/, c1/, fuzzing/, tests/ and results/ are never modified:
# the Go tests are injected with `go test -overlay`, the mutants are copies.
#
# Exit status: 0 if every check passed, 1 otherwise.
set -eu

MODE=${1:-default}
case "$MODE" in
    default|large|report) ;;
    *) echo "usage: sh verify/equiv/run.sh [large [S2b] [S1b] [S2c] | report]" >&2; exit 2 ;;
esac
[ "$#" -gt 0 ] && shift
SUBSET=""
for a in "$@"; do
    case "$MODE:$a" in
        large:S2b|large:S1b|large:S2c) SUBSET="$SUBSET $a" ;;
        *) echo "unexpected argument: $a" >&2; exit 2 ;;
    esac
done

R=$(cd "$(dirname "$0")/../.." && pwd)
cd "$R"
E="$R/verify/equiv"
B="$E/build"
O="$E/out"
SC="$O/scen"
mkdir -p "$B" "$O" "$SC"

CFLAGS="-std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -Ic1"
PLAIN_CFLAGS="-std=c11 -Wall -Wextra -Werror -g -Ic1"
REFERENCE="EQUIV_S0 states=883 edges=2842 max_depth=16 max_pending=5 terminal=1 terminal_all_learned=1 two_successor_deliveries=144"
SMALL="S1a S1c S2a S3 S3d S3r"
LARGE="S2b S1b S2c"
ORDER="S0 $SMALL $LARGE"       # order in which scenarios count as "already compared"
REPLAY="S0 S1a S3 S3d S3r"     # R10: scenarios whose every state gets a replayed path

if [ "$MODE" = default ]; then
    S="$O/summary.txt"
    for f in "$O"/*.log "$O"/*.txt "$O"/*.out; do
        case "$f" in *large*) ;; *) rm -f "$f" ;; esac   # keep the results of a large run
    done
    for s in S0 $SMALL; do rm -f "$SC/${s}_"*; done
elif [ "$MODE" = large ]; then
    S="$O/summary_large.txt"
    if [ -n "$SUBSET" ]; then
        S="$O/summary_large$(printf '%s' "$SUBSET" | tr ' ' '_').txt"
        RUN_LARGE=$SUBSET
    else
        RUN_LARGE=$LARGE
    fi
    for s in $RUN_LARGE; do rm -f "$SC/${s}_"*; done
else
    S="$O/summary_report.txt"
fi
: > "$S"
say() { printf '%s\n' "$*" | tee -a "$S"; }
FAILED=0
bad() { say "FAIL: $*"; FAILED=1; }

# field <name> <file>: value of name=... on the EQUIV_SCN line of a log.
field() { sed -n "s/^EQUIV_SCN .* $1=\([^ ]*\).*/\1/p" "$2" | tail -1; }

# ---------------------------------------------------------------- environment
say "== environment ($MODE run)"
say "date: $(date -u '+%Y-%m-%dT%H:%M:%SZ')"
say "host: $(uname -srm), $(sysctl -n hw.ncpu) cpus, $(( $(sysctl -n hw.memsize) / 1073741824 )) GB"
say "go: $(go version)"
say "clang: $(clang --version | head -1)"
say "commit: $(git rev-parse HEAD) ($(git rev-parse --abbrev-ref HEAD))"
if [ -z "$(git status --porcelain -- go_original c0 c1 fuzzing tests results)" ]; then
    say "frozen directories: clean against the commit"
else
    bad "frozen directories differ from the commit"
fi
for f in go_original/pkg/paxos/server.go go_original/pkg/paxos/message.go \
         go_original/pkg/base/state.go c1/paxos.c c1/paxos.h c1/hash.c; do
    say "sha256 $(shasum -a 256 "$f")"
done

# ------------------------------------------------------------------ builders
printf '{"Replace":{"%s/go_original/pkg/paxos/zz_equiv_s0_test.go":"%s/equiv_s0_test.go"}}' \
    "$R" "$E" > "$B/overlay.json"
printf '{"Replace":{"%s/go_original/pkg/paxos/zz_equiv_s0_test.go":"%s/equiv_s0_test.go","%s/go_original/pkg/paxos/zz_equiv_scen_test.go":"%s/equiv_scen_test.go"}}' \
    "$R" "$E" "$R" "$E" > "$B/overlay2.json"
go build -o "$B/compare" "$E/compare/main.go"
go build -o "$B/union" "$E/union/main.go"
# One test binary for every scenario run, with coverage counters for package paxos.
( cd go_original && go test -c -cover -coverpkg=./pkg/paxos -overlay "$B/overlay2.json" \
    -o "$B/equiv.test" ./pkg/paxos ) > "$O/go_build_$MODE.log" 2>&1 || bad "building the Go test binary failed"
# shellcheck disable=SC2086
clang $CFLAGS c1/paxos.c c1/hash.c verify/equiv/equiv_c.c -o "$B/equiv_C1"
# shellcheck disable=SC2086
clang $CFLAGS c1/paxos.c c1/hash.c verify/equiv/equiv_replay.c -o "$B/equiv_replay"
# shellcheck disable=SC2086
clang $CFLAGS c1/paxos.c c1/hash.c verify/equiv/equiv_eq.c -o "$B/equiv_eq"

# run_variant <label> <paxos.c> : (S0 only) build the C harness against one
# paxos.c, run it on the S0 export, compare. Sets CMP_STATUS.
run_variant() {
    label=$1
    source=$2
    # shellcheck disable=SC2086
    clang $CFLAGS "$source" c1/hash.c verify/equiv/equiv_c.c -o "$B/equiv_$label"
    c_status=0
    UBSAN_OPTIONS=print_stacktrace=1 "$B/equiv_$label" "$O/s0_go.txt" "$O/s0_$label.txt" \
        > "$O/c_$label.log" 2> "$O/c_$label.stderr.log" || c_status=$?
    say "$(cat "$O/c_$label.log")"
    if [ "$c_status" -ne 0 ]; then
        bad "$label: C harness exit status $c_status (see out/c_$label.stderr.log)"
    fi
    if [ -s "$O/c_$label.stderr.log" ]; then
        bad "$label: C harness wrote to stderr (sanitizer report or round-trip failure)"
    else
        say "$label: ASan/UBSan run clean (exit $c_status, empty stderr)"
    fi
    CMP_STATUS=0
    "$B/compare" -label "$label" -show 3 "$O/s0_go.txt" "$O/s0_$label.txt" > "$O/compare_$label.log" 2>&1 \
        || CMP_STATUS=$?
    grep '^COMPARE' "$O/compare_$label.log" | tee -a "$S" || true
    if [ "$CMP_STATUS" -gt 1 ]; then
        bad "$label: comparator could not run (status $CMP_STATUS, see out/compare_$label.log)"
    fi
}

# pilot <scenario>: prints "states edges offset" where offset is the number of
# forced timer steps before the first delivery. The pilots for S2a and S2b
# started counting after those steps; this search counts from the NewServer
# state, so it must find offset more states and offset more edges.
pilot() {
    case "$1" in
        S0)  echo "883 2842 0" ;;
        S1a) echo "24676 121270 0" ;;
        S1b) echo "2305022 14283573 0" ;;
        S1c) echo "847 2746 0" ;;
        S2a) echo "152460 796734 2" ;;
        S2b) echo "1625356 10412009 1" ;;
        S2c) echo "5149125 31935104 0" ;;
        S3)  echo "23 33 0" ;;
        S3d) echo "37 56 0" ;;
        S3r) echo "1114 2989 0" ;;
    esac
}

check_pilot() {
    s=$1
    log="$SC/${s}_search.log"
    # shellcheck disable=SC2046
    set -- $(pilot "$s")
    states=$(field states "$log"); edges=$(field edges "$log")
    if [ "$states" = "$(( $1 + $3 ))" ] && [ "$edges" = "$(( $2 + $3 ))" ]; then
        if [ "$3" -eq 0 ]; then
            say "$s pilot numbers ($1 states, $2 edges): MATCH"
        else
            say "$s pilot numbers ($1 states, $2 edges): measured $states and $edges = pilot + $3, the $3 forced timer step(s) before the first delivery"
        fi
    else
        bad "$s: measured $states states, $edges edges; pilot $1 and $2 (expected offset $3)"
    fi
}

# evaluate <scenario> <partial|complete>: C evaluator (ASan + UBSan) on the
# exported local transitions, then the comparison, then R11 on the equality
# export if there is one.
evaluate() {
    s=$1
    c_status=0
    UBSAN_OPTIONS=print_stacktrace=1 "$B/equiv_C1" "$SC/${s}_go.txt" "$SC/${s}_C1.txt" \
        > "$SC/${s}_c.log" 2> "$SC/${s}_c.stderr.log" || c_status=$?
    say "$(cat "$SC/${s}_c.log")"
    if [ "$c_status" -ne 0 ] || [ -s "$SC/${s}_c.stderr.log" ]; then
        bad "$s: C evaluator exit $c_status or non-empty stderr (see out/scen/${s}_c.stderr.log)"
    else
        say "$s: C evaluator ASan/UBSan clean (exit 0, empty stderr)"
    fi
    cmp_status=0
    "$B/compare" -label "$s" -show 3 "$SC/${s}_go.txt" "$SC/${s}_C1.txt" > "$SC/${s}_compare.log" 2>&1 \
        || cmp_status=$?
    grep '^COMPARE' "$SC/${s}_compare.log" | tee -a "$S" || true
    if [ "$cmp_status" -eq 0 ]; then
        say "$s verdict ($2 export): successor sets equal on every exported record"
    else
        bad "$s: Go and C1 differ or the comparator failed (status $cmp_status, see out/scen/${s}_compare.log)"
    fi
    if [ -s "$B/${s}.eq" ]; then
        eq_status=0
        "$B/equiv_eq" "$B/${s}.eq" > "$SC/${s}_eq.log" 2> "$SC/${s}_eq.stderr.log" || eq_status=$?
        sed "s/^/R11 $s: /" "$SC/${s}_eq.log" | tee -a "$S"
        if [ "$eq_status" -ne 0 ] || [ -s "$SC/${s}_eq.stderr.log" ]; then
            bad "$s: R11 equality helpers disagree or the run was not clean (status $eq_status)"
        fi
    fi
}

# table: one row per scenario that has an export, in the fixed order.
table() {
    args=""
    for s in $ORDER; do
        [ -s "$SC/${s}_go.txt" ] && args="$args $s=${s}_go.txt"
    done
    union_status=0
    # shellcheck disable=SC2086
    ( cd "$SC" && "$B/union" $args ) > "$O/union_$MODE.log" 2>&1 || union_status=$?
    [ "$union_status" -eq 0 ] || bad "union: the same (state, event) has different Go successors in two scenarios"
    say ""
    say "== table (new = local transitions not in any scenario above it)"
    say "| Scenario | States | Edges | Distinct local transitions | New | Set-equal | Ordered-equal | Mismatches | Search time (s) | Peak RSS (MB) | Finished |"
    say "| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |"
    for s in $ORDER; do
        [ -s "$SC/${s}_go.txt" ] || continue
        log="$SC/${s}_search.log"
        if grep -q '^EQUIV_SCN .* finished=true' "$log"; then src="$log"; fin=yes; else src="$SC/${s}_progress.txt"; fin="NO (partial)"; fi
        cmpline=$(grep '^COMPARE label=' "$SC/${s}_compare.log" || true)
        get() { printf '%s\n' "$cmpline" | sed -n "s/.* $1=\([^ ]*\).*/\1/p"; }
        new=$(sed -n "s/^UNION label=$s records=[0-9]* new=\([0-9]*\) .*/\1/p" "$O/union_$MODE.log")
        say "| $s | $(field states "$src") | $(field edges "$src") | $(get records) | $new | $(get set_equal) | $(get ordered_equal) | $(get mismatching_records) | $(field seconds "$src") | $(field maxrss_mb "$src") | $fin |"
    done
    say "$(grep '^UNION_TOTAL' "$O/union_$MODE.log")"
}

# coverage: merge every coverage profile present and report server.go.
coverage() {
    profiles=""
    names=""
    for s in $ORDER; do
        if [ -s "$SC/${s}_cover.out" ]; then profiles="$profiles ${s}_cover.out"; names="$names $s"; fi
    done
    # shellcheck disable=SC2086
    { echo "mode: set"; ( cd "$SC" && cat $profiles ) | grep -v '^mode:' | \
        awk '{k=$1" "$2; if (!(k in c) || $3 > c[k]) c[k]=$3} END {for (k in c) print k, c[k]}' | sort; } \
        > "$O/cover_$MODE.out"
    ( cd go_original && go tool cover -func="$O/cover_$MODE.out" ) > "$O/cover_${MODE}_func.txt" 2>&1 || true
    say ""
    say "== Go statement coverage of server.go, union of:$names"
    grep 'server.go' "$O/cover_${MODE}_func.txt" | sed 's/^/  /' | tee -a "$S"
    say "server.go blocks never executed (file:start,end statements count):"
    grep 'server.go' "$O/cover_$MODE.out" | awk '$NF==0' | sed 's/^/  /' | tee -a "$S"
    say "handler branches that S0 alone never reached, and the scenarios that execute them:"
    for b in "129.9,131.4 AcceptRequest-rejected" "166.46,169.6 adopt-accepted-value" \
             "205.9,208.4 duplicate-ProposeResponse" "214.61,217.3 stale-session-ProposeResponse" \
             "268.9,271.4 duplicate-AcceptResponse" "277.60,280.3 stale-session-AcceptResponse" \
             "296.41,298.3 StartPropose-nil-initial-value" "369.27,371.3 TriggerTimer-nil-timer" \
             "291.2,291.11 serverIndex-miss"; do
        block=${b%% *}; what=${b#* }
        hit=""
        for s in $ORDER; do
            [ -s "$SC/${s}_cover.out" ] || continue
            if grep -F "server.go:$block " "$SC/${s}_cover.out" | awk '$NF>0 {f=1} END {exit !f}'; then hit="$hit $s"; fi
        done
        say "  server.go:$block $what:${hit:- NEVER}"
    done
}

# census: which handler branch each distinct local transition of the union
# takes, read off the exported records themselves (classify.awk). Statement
# coverage cannot show, for instance, a negative reply that is counted.
census() {
    args=""
    for s in $ORDER; do
        [ -s "$SC/${s}_go.txt" ] && args="$args $s=${s}_go.txt"
    done
    # shellcheck disable=SC2086
    ( cd "$SC" && "$B/union" -write "$B/union_$MODE.txt" $args ) > /dev/null 2>&1 || bad "union failed"
    say ""
    say "== handler-branch census of the union of local transitions (records per branch)"
    awk -f "$E/classify.awk" "$B/union_$MODE.txt" | sort -k2 | sed 's/^/  /' | tee -a "$S"
}

if [ "$MODE" = report ]; then
# =============================================================== report only
[ -s "$SC/S0_go.txt" ] || { echo "nothing to report: run 'sh verify/equiv/run.sh' first" >&2; exit 2; }
table
census
coverage

elif [ "$MODE" = default ]; then
# ============================================================== default run

# ------------------------------------------------------------- R01: the pilot
say ""
say "== R01a: rerun of the reference pilot (verify/reference/zz_pilot3_test.go)"
printf '{"Replace":{"%s/go_original/pkg/paxos/zz_pilot2_test.go":"%s/verify/reference/zz_pilot2_test.go","%s/go_original/pkg/paxos/zz_pilot3_test.go":"%s/verify/reference/zz_pilot3_test.go"}}' \
    "$R" "$R" "$R" "$R" > "$B/overlay_pilot.json"
( cd go_original && go test -overlay "$B/overlay_pilot.json" ./pkg/paxos \
    -run '^TestPilotS0$' -count=1 -v ) > "$O/r01_pilot.log" 2>&1 || bad "pilot test failed"
say "$(grep '^PILOT3 ' "$O/r01_pilot.log" || echo 'no PILOT3 line')"

# ------------------------------------------- R01 + R02: explore S0 and export
say ""
say "== R01/R02: S0 exploration and export of local transitions (Go)"
( cd go_original && EQUIV_OUT="$O/s0_go.txt" go test -overlay "$B/overlay.json" ./pkg/paxos \
    -run '^TestEquivS0Export$' -count=1 -v ) > "$O/go_export.log" 2>&1 || bad "Go export test failed"
grep '^EQUIV_S0' "$O/go_export.log" | tee -a "$S" || true
if grep -qxF "$REFERENCE" "$O/go_export.log"; then
    say "R01 reference numbers: MATCH"
else
    bad "R01 reference numbers differ; expected: $REFERENCE"
fi

# Second run: must write the identical file. Also records statement coverage
# of the Go package under S0 alone.
( cd go_original && EQUIV_OUT="$B/s0_go_second.txt" go test -overlay "$B/overlay.json" ./pkg/paxos \
    -run '^TestEquivS0Export$' -count=1 -coverprofile="$O/s0_go_cover.out" ) > "$O/go_cover.log" 2>&1 \
    || bad "second Go export run failed"
if cmp -s "$O/s0_go.txt" "$B/s0_go_second.txt"; then
    say "export is identical on a second run: yes"
else
    bad "export differs between two runs"
fi
say "export: $(grep -c '^REC ' "$O/s0_go.txt") records, sha256 $(shasum -a 256 "$O/s0_go.txt" | cut -d' ' -f1)"
( cd go_original && go tool cover -func="$O/s0_go_cover.out" ) > "$O/s0_go_cover_func.txt" 2>&1 || true
say "Go statement coverage under S0 alone: MessageHandler $(awk '$2=="MessageHandler"{print $3}' "$O/s0_go_cover_func.txt"), TriggerTimer $(awk '$2=="TriggerTimer"{print $3}' "$O/s0_go_cover_func.txt"), StartPropose $(awk '$2=="StartPropose"{print $3}' "$O/s0_go_cover_func.txt")"

# ------------------------------------------------------ R02: unmodified C1
say ""
say "== R02: Go vs unmodified c1/paxos.c on S0"
run_variant C1 c1/paxos.c
if [ "$CMP_STATUS" -eq 0 ]; then
    say "R02 verdict: successor sets equal on every exported record"
else
    bad "R02: Go and C1 differ (see out/compare_C1.log)"
fi

# Leak check. LeakSanitizer is not available on macOS, so the same harness is
# built without sanitizers and run under /usr/bin/leaks. The self-test build
# skips one free per record and must be reported as leaking.
HAVE_LEAKS=no
if command -v leaks > /dev/null 2>&1; then
    HAVE_LEAKS=yes
    # shellcheck disable=SC2086
    clang $PLAIN_CFLAGS c1/paxos.c c1/hash.c verify/equiv/equiv_c.c -o "$B/equiv_C1_plain"
    leak_status=0
    leaks --atExit -- "$B/equiv_C1_plain" "$O/s0_go.txt" "$B/s0_C1_plain.txt" > "$O/leaks_C1.log" 2>&1 \
        || leak_status=$?
    say "leaks (plain build): $(grep 'leaks for' "$O/leaks_C1.log" | sed 's/^Process [0-9]*: //') (exit $leak_status)"
    [ "$leak_status" -eq 0 ] || bad "leak check failed"
    cmp -s "$B/s0_C1_plain.txt" "$O/s0_C1.txt" || bad "plain and sanitized builds print different output"
    # shellcheck disable=SC2086
    clang $PLAIN_CFLAGS -DEQUIV_LEAK_SELFTEST c1/paxos.c c1/hash.c verify/equiv/equiv_c.c -o "$B/equiv_C1_leaky"
    leak_status=0
    leaks --atExit -- "$B/equiv_C1_leaky" "$O/s0_go.txt" "$B/s0_C1_leaky.txt" > "$O/leaks_selftest.log" 2>&1 \
        || leak_status=$?
    say "leaks self-test (one free removed on purpose): $(grep 'leaks for' "$O/leaks_selftest.log" | sed 's/^Process [0-9]*: //') (exit $leak_status)"
    [ "$leak_status" -eq 1 ] || bad "leak self-test did not report a leak"
else
    say "leaks: SKIPPED (tool not found); leak freedom was not checked"
fi

# ------------------------------------------------------------ R04: mutants
for K in K4 K5; do
    say ""
    say "== R04 calibration: mutant $K (verify/equiv/mutants/paxos_$K.c), S0 only"
    if diff -u c1/paxos.c "$E/mutants/paxos_$K.c" | sed '1,2d' | cmp -s - "$E/mutants/$K.diff"; then
        say "$K: mutant differs from c1/paxos.c exactly by mutants/$K.diff"
    else
        bad "$K: mutant does not match mutants/$K.diff"
    fi
    run_variant "$K" "verify/equiv/mutants/paxos_$K.c"
    if [ "$CMP_STATUS" -eq 1 ]; then
        say "$K verdict: DETECTED (first mismatches in out/compare_$K.log)"
    else
        bad "$K: mutant NOT detected by the comparison"
    fi
done

# --------------------------------- R02 on the small scenarios (and S0 again)
# Full mode: breadth first, exact keys, every cross-check on every step.
for s in S0 $SMALL; do
    say ""
    say "== R02 scenario $s (full mode, run directly)"
    paths=""
    case " $REPLAY " in *" $s "*) paths="$B/${s}.paths" ;; esac
    rm -f "$B/${s}.eq" "$B/${s}.paths"
    EQUIV_SCENARIO=$s EQUIV_MODE=full EQUIV_OUT="$SC/${s}_go.txt" EQUIV_EQ="$B/${s}.eq" EQUIV_PATHS="$paths" \
        "$B/equiv.test" -test.run '^TestEquivScenario$' -test.count=1 -test.timeout=20m \
        -test.coverprofile="$SC/${s}_cover.out" > "$SC/${s}_search.log" 2>&1 || bad "$s: Go search failed (see out/scen/${s}_search.log)"
    grep '^EQUIV_' "$SC/${s}_search.log" | tee -a "$S" || true
    check_pilot "$s"
    evaluate "$s" complete
done
if cmp -s "$SC/S0_go.txt" "$O/s0_go.txt"; then
    say ""
    say "S0: the scenario engine writes the same export, byte for byte, as the S0-only exporter"
else
    bad "S0: the scenario engine and the S0-only exporter write different exports"
fi

# The lean engine (depth first, hashed visited set), used for the large
# scenarios, must give the same counts and the same records on S2a.
say ""
say "== lean engine cross-check on S2a"
EQUIV_SCENARIO=S2a EQUIV_MODE=lean EQUIV_OUT="$B/S2a_lean_go.txt" \
    "$B/equiv.test" -test.run '^TestEquivScenario$' -test.count=1 -test.timeout=20m \
    > "$O/lean_check.log" 2>&1 || bad "lean S2a run failed"
grep '^EQUIV_SCN' "$O/lean_check.log" | tee -a "$S" || true
if [ "$(field states "$O/lean_check.log")" = "$(field states "$SC/S2a_search.log")" ] && \
   [ "$(field edges "$O/lean_check.log")" = "$(field edges "$SC/S2a_search.log")" ] && \
   "$B/union" -sameset "full=$SC/S2a_go.txt" "lean=$B/S2a_lean_go.txt" > "$O/lean_check_union.log" 2>&1; then
    say "lean engine: same states, edges and record set as the full engine on S2a"
else
    bad "lean engine differs from the full engine on S2a"
fi

# ------------------------------------------------ R10: replay on live objects
say ""
say "== R10: path replay on live C objects (one path to every global state)"
# shellcheck disable=SC2086
[ "$HAVE_LEAKS" = yes ] && clang $PLAIN_CFLAGS c1/paxos.c c1/hash.c verify/equiv/equiv_replay.c -o "$B/equiv_replay_plain"
for s in $REPLAY; do
    r_status=0
    UBSAN_OPTIONS=print_stacktrace=1 "$B/equiv_replay" "$B/${s}.paths" "$SC/${s}_C1.txt" \
        > "$SC/${s}_replay.log" 2> "$SC/${s}_replay.stderr.log" || r_status=$?
    say "R10 $s: $(grep '^EQUIV_PATHS' "$SC/${s}_search.log") path file $(wc -c < "$B/${s}.paths" | tr -d ' ') bytes, sha256 $(shasum -a 256 "$B/${s}.paths" | cut -c1-16)"
    sed "s/^/R10 $s: /" "$SC/${s}_replay.log" | tee -a "$S"
    if [ "$r_status" -ne 0 ] || [ -s "$SC/${s}_replay.stderr.log" ]; then
        bad "R10 $s: difference found or run not clean (status $r_status, see out/scen/${s}_replay.stderr.log)"
    else
        say "R10 $s: no difference; ASan/UBSan clean (exit 0, empty stderr)"
    fi
    if [ "$HAVE_LEAKS" = yes ]; then
        leak_status=0
        leaks --atExit -- "$B/equiv_replay_plain" "$B/${s}.paths" "$SC/${s}_C1.txt" > "$SC/${s}_replay_leaks.log" 2>&1 \
            || leak_status=$?
        say "R10 $s: leaks (plain build): $(grep 'leaks for' "$SC/${s}_replay_leaks.log" | sed 's/^Process [0-9]*: //') (exit $leak_status)"
        [ "$leak_status" -eq 0 ] || bad "R10 $s: leak check failed"
    fi
done

table
coverage

else
# ================================================================ large run
for s in S0 $SMALL; do
    [ -s "$SC/${s}_go.txt" ] || { echo "run 'sh verify/equiv/run.sh' first: out/scen/${s}_go.txt is missing" >&2; exit 2; }
done
for s in $RUN_LARGE; do
    say ""
    say "== R02 scenario $s (lean mode, through verify/tools/run_capped.py --mem-gb 8 --time-s 900)"
    rm -f "$B/${s}.eq"
    run_status=0
    python3 verify/tools/run_capped.py --mem-gb 8 --time-s 900 -- \
        env GOMEMLIMIT=6GiB EQUIV_SCENARIO="$s" EQUIV_MODE=lean EQUIV_OUT="$SC/${s}_go.txt" \
            EQUIV_PROGRESS="$SC/${s}_progress.txt" EQUIV_EQ="$B/${s}.eq" \
        "$B/equiv.test" -test.run '^TestEquivScenario$' -test.count=1 -test.timeout=20m \
        -test.coverprofile="$SC/${s}_cover.out" > "$SC/${s}_search.log" 2>&1 || run_status=$?
    grep -E '^EQUIV_|^run_capped' "$SC/${s}_search.log" | tee -a "$S" || true
    if [ "$run_status" -eq 0 ] && grep -q '^EQUIV_SCN .* finished=true' "$SC/${s}_search.log"; then
        check_pilot "$s"
        evaluate "$s" complete
    else
        # Not a failed check: the rule is to report it and keep what was collected.
        say "$s: DID NOT FINISH (run_capped status $run_status). Last progress line:"
        say "$(cat "$SC/${s}_progress.txt" 2>/dev/null || echo 'no progress line was written')"
        if [ -s "$SC/${s}_go.txt" ]; then
            say "$s: comparing the $(grep -c '^REC ' "$SC/${s}_go.txt") local transitions collected before the stop (PARTIAL)"
            evaluate "$s" partial
        fi
    fi
done
table
coverage
fi

say ""
if [ "$FAILED" -eq 0 ]; then
    say "ALL CHECKS PASSED"
else
    say "SOME CHECKS FAILED"
fi
exit "$FAILED"
