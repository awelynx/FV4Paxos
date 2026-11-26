#!/bin/sh
# Experiments R03, R04 (K1), R05, R08, R12: explicit-state search of the real Go
# handlers with the independent monitor.
#
# usage (from the repo root):
#   sh verify/monitor/run.sh              self-test, the small scenarios, K1 calibration
#   sh verify/monitor/run.sh large        the above, then S2b, S1b, S2c (capped, one at a time)
#   sh verify/monitor/run.sh only-large   only S2b, S1b, S2c
#   sh verify/monitor/run.sh only-large S2c   only the named large scenario(s)
#
# Scenario definitions and the resource rules: verify/SCENARIOS.md.
# Writes only under verify/monitor/. go_original/ is patched in memory by
# `go test -overlay`, never on disk. Nothing is started in the background and
# no two searches run at the same time.
set -u
MODE=${1:-small}
LARGE=${2:-S2b S1b S2c}
R=$(pwd)
M="$R/verify/monitor"
O="$M/out"
P="$R/go_original/pkg"
[ -f "$R/go_original/go.mod" ] || { echo "run from the repo root"; exit 2; }
mkdir -p "$O"

{
  echo "date: $(date -u '+%Y-%m-%dT%H:%M:%SZ')  mode: $MODE  large scenarios: $LARGE"
  echo "go: $(go version)"
  echo "commit: $(git rev-parse HEAD) ($(git rev-parse --abbrev-ref HEAD))"
  echo "frozen dirs dirty (expect empty): $(git status --porcelain -- go_original c0 c1 fuzzing tests results | tr '\n' ' ')"
  echo "sha256 server.go:           $(shasum -a 256 "$P/paxos/server.go" | cut -d' ' -f1)"
  echo "sha256 server_k1.go:        $(shasum -a 256 "$M/mutants/server_k1.go" | cut -d' ' -f1)"
  echo "sha256 monitor.go:          $(shasum -a 256 "$M/monitor/monitor.go" | cut -d' ' -f1)"
  echo "sha256 search_driver.go:    $(shasum -a 256 "$M/search_driver.go" | cut -d' ' -f1)"
  echo "sha256 monitor_selftest.go: $(shasum -a 256 "$M/monitor_selftest.go" | cut -d' ' -f1)"
} | tee "$O/env_${MODE}_$(echo "$LARGE" | tr -d ' ').txt"

# The monitor is a separate package (paxosmon); the search driver and the
# monitor self-test are test files of package paxos; the K1 overlay
# additionally replaces server.go.
# -vet=off: pkg/paxosmon exists only in the overlay, and `go vet` tries to
# chdir into the (non-existent) directory. Compilation and tests are unaffected.
COMMON="\"$P/paxosmon/monitor.go\":\"$M/monitor/monitor.go\",\"$P/paxos/zz_monitor_search_test.go\":\"$M/search_driver.go\",\"$P/paxos/zz_monitor_selftest_test.go\":\"$M/monitor_selftest.go\""
printf '{"Replace":{%s}}\n' "$COMMON" > "$O/overlay_clean.json"
printf '{"Replace":{%s,"%s":"%s"}}\n' "$COMMON" "$P/paxos/server.go" "$M/mutants/server_k1.go" > "$O/overlay_k1.json"
printf '{"Replace":{"%s":"%s"}}\n' "$P/paxos/translation_trace_test.go" "$R/tests/go_oracle_test.go" > "$O/overlay_replay_clean.json"
printf '{"Replace":{"%s":"%s","%s":"%s"}}\n' "$P/paxos/translation_trace_test.go" "$R/tests/go_oracle_test.go" "$P/paxos/server.go" "$M/mutants/server_k1.go" > "$O/overlay_replay_k1.json"

SUMMARY='(FINISHED|projection|pilot check|cross-check|terminal states|alarm_edges|ALARMS|   alarm |FIRST ALARM|process peak|stopped_early|shortest example|NOT FOUND|^--- |^ok|^FAIL|^exit=|^run_capped)'

small_scenario() {  # $1 = scenario id; small enough to run directly
  echo "== scenario $1 (direct) =="
  ( cd "$R/go_original" && MON_SCENARIOS="$1" go test -vet=off -timeout 30m -overlay "$O/overlay_clean.json" ./pkg/paxos -run '^TestMonitorSearch$' -count=1 -v ) > "$O/scn_$1.log" 2>&1
  echo "exit=$?" >> "$O/scn_$1.log"
  grep -E "$SUMMARY" "$O/scn_$1.log" | cut -c1-260
}

capped() {  # $1 = log name, rest = environment assignments for the test
  log="$O/$1.log"; shift
  ( cd "$R/go_original" && env GOGC=50 GOMEMLIMIT=6GiB "$@" python3 "$R/verify/tools/run_capped.py" --mem-gb 8 --time-s 900 -- \
      go test -vet=off -timeout 30m -overlay "$O/overlay_clean.json" ./pkg/paxos -run '^TestMonitorSearch$' -count=1 -v ) > "$log" 2>&1
  st=$?
  echo "exit=$st" >> "$log"
  case $st in
    124) echo "DID NOT FINISH: time limit (900 s)" >> "$log" ;;
    137) echo "DID NOT FINISH: memory cap (8 GB)" >> "$log" ;;
  esac
  grep -E "$SUMMARY|DID NOT FINISH" "$log" | cut -c1-260
  grep 'progress:' "$log" | tail -1 | cut -c1-200
}

if [ "$MODE" != "only-large" ]; then
  echo "== mutant diff (original vs K1) =="
  diff "$P/paxos/server.go" "$M/mutants/server_k1.go" | tee "$O/k1_mutant.diff"

  echo "== 0. monitor self-test (synthetic observations) and the stale-AcceptRequest test =="
  ( cd "$R/go_original" && go test -vet=off -overlay "$O/overlay_clean.json" ./pkg/paxos -run '^TestMonitor(Self|StaleAcceptRequest)$' -count=1 -v ) > "$O/selftest.log" 2>&1
  echo "exit=$?" >> "$O/selftest.log"; grep -E '^(MON|---|ok|FAIL|exit=)' "$O/selftest.log"

  echo "== 1. unmodified code, small scenarios, one process each =="
  for s in S3 S3d S1c S0 S3r S1a S2a; do small_scenario "$s"; done

  echo "== 2. calibration K1 (R04) on S0: both majority thresholds weakened =="
  ( cd "$R/go_original" && MON_MODE=k1 go test -vet=off -overlay "$O/overlay_k1.json" ./pkg/paxos -run '^TestMonitorSearch$' -count=1 -v ) > "$O/k1.log" 2>&1
  echo "exit=$?" >> "$O/k1.log"; grep -E "$SUMMARY|MON K1" "$O/k1.log" | grep -v 'MON K1   ' | cut -c1-260

  echo "== 3. K1 counterexample as a tests/scenarios.txt fixture =="
  if grep -q '^MON_FIXTURE ' "$O/k1.log"; then
    {
      echo "# K1 counterexample found by verify/monitor (BFS, shortest path to the first alarm)."
      echo "# Valid only on the K1 mutant verify/monitor/mutants/server_k1.go"
      echo "# (both majority thresholds (total/2)+1 weakened to (total/2))."
      echo "# Format: see the header of tests/scenarios.txt."
      echo "init k1 v1 - -"
      sed -n 's/^MON_FIXTURE //p' "$O/k1.log"
      if grep -q '^MON_FIXTURE_PLANNED ' "$O/k1.log"; then
        echo
        echo "# The equally short variant predicted in the experiment plan (everything through s1)."
        echo "init k1_planned v1 - -"
        sed -n 's/^MON_FIXTURE_PLANNED //p' "$O/k1.log"
      fi
    } > "$M/k1_counterexample.txt"
    cat "$M/k1_counterexample.txt"

    echo "-- replay on the K1 mutant with the existing driver tests/go_oracle_test.go --"
    ( cd "$R/go_original" && PAXOS_TRACE_FIXTURE="$M/k1_counterexample.txt" go test -vet=off -overlay "$O/overlay_replay_k1.json" ./pkg/paxos -run '^TestPaxosTranslationTrace$' -count=1 -v ) > "$O/k1_replay_mutant.log" 2>&1
    echo "exit=$?" >> "$O/k1_replay_mutant.log"
    grep '^PAXOS_TRACE' "$O/k1_replay_mutant.log" > "$O/k1_replay_mutant.trace"
    echo "trace lines: $(wc -l < "$O/k1_replay_mutant.trace" | tr -d ' ')  $(tail -1 "$O/k1_replay_mutant.log")"
    echo "phase=decide successor lines in the trace: $(grep -c '^PAXOS_TRACE SUCCESSOR .*phase=decide' "$O/k1_replay_mutant.trace")"

    echo "-- same fixture on the UNMODIFIED code (expected to be rejected: the path does not exist) --"
    ( cd "$R/go_original" && PAXOS_TRACE_FIXTURE="$M/k1_counterexample.txt" go test -vet=off -overlay "$O/overlay_replay_clean.json" ./pkg/paxos -run '^TestPaxosTranslationTrace$' -count=1 -v ) > "$O/k1_replay_clean.log" 2>&1
    echo "exit=$?" >> "$O/k1_replay_clean.log"
    grep -E '^(--- |panic:|FAIL|ok|exit=)' "$O/k1_replay_clean.log" | head -6
    echo "phase=decide lines on unmodified code: $(grep -c '^PAXOS_TRACE .*phase=decide' "$O/k1_replay_clean.log")"
  else
    echo "K1 produced no counterexample; fixture and replay NOT RUN"
  fi
fi

if [ "$MODE" = "large" ] || [ "$MODE" = "only-large" ]; then
  echo "== 4. million-state scenarios: lean search, one at a time, each through verify/tools/run_capped.py (8 GB, 900 s) =="
  for s in $LARGE; do
    echo "== scenario $s (capped, lean) =="
    capped "scn_$s" MON_SCENARIOS="$s"
  done
  echo "== 5. bounded searches with parent indices that stop at the first hit (example paths only) =="
  case " $LARGE " in *" S2b "*)
    echo "-- W7 (value adoption) in S2b --"
    capped "hunt_S2b_adopt" MON_HUNT=S2b:adopt ;;
  esac
  for s in $LARGE; do
    echo "-- a terminal state in which nobody has learned, in $s --"
    # Only when the lean run counted such terminal states: the hunt then stops
    # at the first one. Without any, it would have to keep the whole graph.
    n0=$(sed -n "s/^MON $s\\/with-history terminal states: total=[0-9]* by_number_of_learned_nodes: 0=\\([0-9]*\\) .*/\\1/p" "$O/scn_$s.log")
    if [ -n "$n0" ] && [ "$n0" -gt 0 ]; then
      capped "hunt_${s}_terminal0" MON_HUNT="$s:terminal0"
    else
      echo "terminal states with nobody learned in $s: '${n0:-unknown (run did not finish)}'; hunt NOT RUN"
    fi
  done
fi

echo "== frozen dirs after the run (expect empty) =="
git status --porcelain -- go_original c0 c1 fuzzing tests results
echo "done; logs in verify/monitor/out/"
