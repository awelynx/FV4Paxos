#!/bin/sh
# Reproduces every SPIN run of verify/spin from the repository root:
#     sh verify/spin/run.sh            # everything (R50, R51, R52, R53)
#     sh verify/spin/run.sh r50 r53    # only the named groups
#
# Resource rules (verify/SCENARIOS.md): runs are strictly sequential, nothing is started in the
# background, every pan is compiled with -DMEMLIM=4096 and started through
#     python3 verify/tools/run_capped.py --mem-gb 6 --time-s 600 -- ./pan ...
# (both done by tools/one.sh).  A run that hits a limit is reported as "did not finish".
# Writes only under verify/spin/ (build/ and out/).
set -u
cd "$(dirname "$0")/../.." || exit 1
S=verify/spin
ONE="sh $S/tools/one.sh"
REPLAY="sh $S/tools/replay.sh"
CONF="python3 $S/tools/conformance.py"
GO=verify/equiv/out/scen            # Go exports of the sibling task verify/equiv (read only, optional)
groups=${*:-r50 r51 r52 r53}

mkdir -p $S/out $S/build
{
	date -u "+run started %Y-%m-%dT%H:%M:%SZ (groups: $groups)"
	spin -V
	cc --version | head -1
	python3 --version
	uname -srm
	echo "git HEAD: $(git rev-parse HEAD 2>/dev/null) branch: $(git rev-parse --abbrev-ref HEAD 2>/dev/null)"
	echo "frozen directories, git status --porcelain (empty = clean): [$(git status --porcelain -- go_original c0 c1 fuzzing tests results 2>/dev/null)]"
	shasum -a 256 go_original/pkg/paxos/server.go go_original/pkg/paxos/message.go go_original/pkg/base/state.go $S/paxos.pml
	[ -f verify/equiv/out/s0_go.txt ] && shasum -a 256 verify/equiv/out/s0_go.txt
	for f in S0 S1c S3 S2a S3r S1b S2c; do [ -f $GO/${f}_go.txt ] && shasum -a 256 $GO/${f}_go.txt; done
	true
} > $S/out/env.txt 2>&1

goref() {   # prints "--go FILE" when the Go export exists
	if [ -f "$GO/$1_go.txt" ]; then printf -- "--go %s/%s_go.txt" "$GO" "$1"; fi
}

for g in $groups; do
case $g in
r50)
	# ---- R50 conformance: SPIN's own counts ----
	$ONE r50_S0  "-DS0"  "-DSAFETY" -m10000
	$ONE r50_S1C "-DS1C" "-DSAFETY" -m10000
	$ONE r50_S3  "-DS3"  "-DSAFETY" -m10000
	$ONE r50_S2A "-DS2A" "-DSAFETY" -m10000
	$ONE r50_S3R "-DS3R" "-DSAFETY" -m10000
	$ONE r50_S0_K1 "-DS0 -DMAJ=1" "-DSAFETY" -m10000
	SPINOPT="" $ONE r50_S0_spin_default "-DS0" "-DSAFETY" -m10000      # without -o2: `agreed` is hidden by SPIN
	# ---- R50 conformance: independent count from printed states, and the Go local transitions ----
	DUMP=1 $ONE r50_S0_dump  "-DS0 -DDUMP"  "-DSAFETY -DPRINTF" -m10000
	DUMP=1 $ONE r50_S1C_dump "-DS1C -DDUMP" "-DSAFETY -DPRINTF" -m10000
	DUMP=1 $ONE r50_S3_dump  "-DS3 -DDUMP"  "-DSAFETY -DPRINTF" -m10000
	# shellcheck disable=SC2046
	S0GO=$(goref S0); [ -f verify/equiv/out/s0_go.txt ] && S0GO="--go verify/equiv/out/s0_go.txt"
	$CONF $S/build/r50_S0_dump/dump.txt $S0GO --expect-states 883 --expect-edges 2842 \
		--expect-depth 16 --expect-terminals 1 --expect-two 144 --expect-local 211 --list-terminals > $S/out/r50_S0.conf.txt
	# shellcheck disable=SC2046
	$CONF $S/build/r50_S1C_dump/dump.txt $(goref S1c) --expect-states 847 --expect-edges 2746 --expect-depth 16 \
		--expect-terminals 1 --root-equals-terminal-of $S/build/r50_S0_dump/dump.txt --list-terminals > $S/out/r50_S1C.conf.txt
	# shellcheck disable=SC2046
	$CONF $S/build/r50_S3_dump/dump.txt $(goref S3) --expect-states 23 --expect-edges 33 --list-terminals > $S/out/r50_S3.conf.txt
	tail -n 1 $S/out/r50_S0.conf.txt $S/out/r50_S1C.conf.txt $S/out/r50_S3.conf.txt
	STREAM="$(goref S2a) --iv1 v2 --expect-edges 796736 --expect-local 1484" $ONE r50_S2A_local "-DS2A" "-DSAFETY -DPRINTF" -m10000
	STREAM="$(goref S3r) --expect-edges 2989 --expect-local 399" $ONE r50_S3R_local "-DS3R" "-DSAFETY -DPRINTF" -m10000
	# ---- larger conformance points (extras; capped like everything else) ----
	$ONE r50_S1B "-DS1B" "-DSAFETY" -m10000
	$ONE r50_S2C "-DS2C" "-DSAFETY" -m10000
	STREAM="$(goref S1b) --expect-edges 14283573 --expect-local 5593" $ONE r50_S1B_local "-DS1B" "-DSAFETY -DPRINTF" -m10000
	STREAM="$(goref S2c) --iv1 v2 --expect-edges 31935104 --expect-local 13384" $ONE r50_S2C_local "-DS2C" "-DSAFETY -DPRINTF" -m10000
	;;
r51)
	# ---- R51 safety with history variables (-DHIST), all six assertions ----
	$ONE r51_S0_all  "-DS0 -DHIST"  "-DSAFETY" -m10000
	$ONE r51_S1C_all "-DS1C -DHIST" "-DSAFETY" -m10000
	$ONE r51_S2A_all "-DS2A -DHIST" "-DSAFETY" -m10000
	# extra scenarios, not asked for: retries (S3r, S1b) and two proposers timing out at any time (S2c)
	$ONE r51_S3R_all "-DS3R -DHIST" "-DSAFETY" -m10000
	$ONE r51_S1B_all "-DS1B -DHIST" "-DSAFETY" -m10000
	$ONE r51_S2C_all "-DS2C -DHIST" "-DSAFETY" -m10000
	# ---- the checks can fail: majority threshold 2 -> 1 (mutant K1) on S0, one property per run, all errors counted ----
	for p in 1 2 3 4 5 6; do
		$ONE r51_S0_K1_p$p "-DS0 -DHIST -DMAJ=1 -DPROPSEL=$p" "-DSAFETY" -m10000 -c0
	done
	# shortest counterexamples (iterative shortening; BFS is refused by pan for models with hidden variables)
	for p in 6 5; do
		$ONE r51_S0_K1_p${p}_shortest "-DS0 -DHIST -DMAJ=1 -DPROPSEL=$p" "-DSAFETY -DREACH" -i -m10000
		$REPLAY r51_S0_K1_p${p}_shortest "-DS0 -DHIST -DMAJ=1 -DPROPSEL=$p"
	done
	;;
r52)
	# ---- R52 liveness matrix: 16 assumption combinations per call, strictly sequential ----
	# (each failing row is also replayed: out/<deciding run>.trace.txt)
	python3 $S/tools/live_matrix.py 2
	python3 $S/tools/live_matrix.py 3
	python3 $S/tools/live_matrix.py 2 --crosscheck      # D as the LTL premise []<> quiet instead of pan -f
	# the waiting successor removed from the model (-DNOWAIT), delivery fairness only (pan -f)
	for r in 2 3; do
		$ONE r52_r${r}_DQ_nowait "-DLIVE -DDUMP -DRETRIES=$r -DONLYQUIET -DNOWAIT" "" -a -f -m100000
		$ONE r52_r${r}_D_nowait  "-DLIVE -DDUMP -DRETRIES=$r -DNOWAIT" "" -a -f -m100000
		$REPLAY r52_r${r}_D_nowait "-DLIVE -DDUMP -DRETRIES=$r -DNOWAIT" > /dev/null
	done
	# two counterexamples replayed on the real Go handlers (the idle cycle has no protocol event)
	for n in r52_r2_D_m24 r52_r2_DT_m52; do
		[ -f $S/out/$n.replay.txt ] && sh $S/tools/go_replay.sh $n $n 0 v1 - -
	done
	;;
r53)
	. $S/tools/r53.sh
	;;
*)
	echo "unknown group $g"
	;;
esac
done

date -u "+run finished %Y-%m-%dT%H:%M:%SZ" >> $S/out/env.txt
python3 $S/tools/summary.py > $S/out/summary.md
echo "summary: $S/out/summary.md"
