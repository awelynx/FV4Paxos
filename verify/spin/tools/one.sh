#!/bin/sh
# One verifier run: generate, compile with the memory limit, run through the capped wrapper.
#   one.sh NAME "SPIN_DEFINES" "CC_DEFINES" [pan arguments...]
# spin -o2 = "do not hide write-only variables": without it SPIN 6.5.2 drops `agreed` (written, never
# read by the handlers) from the state vector.
# Environment:
#   SPINOPT   options for spin before -a (default: -o2)
#   REUSE_FROM=NAME  reuse the pan binary of an earlier run with the same generate/compile commands
#   DUMP=1    pan was built with -DPRINTF: keep its per-transition lines in build/NAME/dump.txt
#   STREAM="args"  pan was built with -DPRINTF: pipe its output straight into
#             tools/conformance.py - --local-only $STREAM  (paths relative to the repo root; report in
#             out/NAME.conf.txt, nothing kept on disk)
# Writes: build/NAME/ (pan sources, binary, trail), out/NAME.log (commands, pan report, wrapper verdict).
# Never run two of these at the same time; the wrapper also serialises heavy runs machine-wide.
set -u
SPINOPT=${SPINOPT--o2}
HERE=$(cd "$(dirname "$0")/.." && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
name=$1
sflags=$2
cflags=$3
shift 3
B="$HERE/build/$name"
log="$HERE/out/$name.log"
mkdir -p "$B" "$HERE/out"
rm -f "$B"/pan "$B"/pan.? "$B"/*.trail "$B"/dump.txt "$B"/_spin_nvr.tmp
cp "$HERE/paxos.pml" "$B/paxos.pml"
{
	echo "# run: $name"
	echo "# generate: spin $SPINOPT -a $sflags paxos.pml"
	echo "# compile:  cc -O2 -w -DMEMLIM=4096 -DNOREDUCE $cflags -o pan pan.c"
	echo "# execute:  python3 verify/tools/run_capped.py --mem-gb 6 --time-s 600 -- ./pan $*"
} > "$log"
if [ -n "${REUSE_FROM:-}" ] && [ -x "$HERE/build/$REUSE_FROM/pan" ]; then
	# same generate and compile commands as run $REUSE_FROM: reuse its binary instead of recompiling
	cp "$HERE/build/$REUSE_FROM/pan" "$B/pan"
	echo "# binary reused from run $REUSE_FROM (identical generate/compile commands)" >> "$log"
else
	# shellcheck disable=SC2086
	( cd "$B" && spin $SPINOPT -a $sflags paxos.pml ) >> "$log" 2>&1 || { echo "# spin failed" >> "$log"; cat "$log"; exit 2; }
	# shellcheck disable=SC2086
	( cd "$B" && cc -O2 -w -DMEMLIM=4096 -DNOREDUCE $cflags -o pan pan.c ) >> "$log" 2>&1 || { echo "# cc failed" >> "$log"; cat "$log"; exit 2; }
fi
if [ -n "${STREAM:-}" ]; then
	# shellcheck disable=SC2086
	( cd "$B" && python3 "$ROOT/verify/tools/run_capped.py" --mem-gb 6 --time-s 600 -- ./pan "$@" 2>> "$log" ) \
		| ( cd "$ROOT" && python3 "$HERE/tools/conformance.py" - --local-only --passthrough "$log" $STREAM > "$HERE/out/$name.conf.txt" )
	status="see wrapper line"
	cat "$HERE/out/$name.conf.txt" | sed "s/^/[$name] /"
elif [ "${DUMP:-0}" = 1 ]; then
	( cd "$B" && python3 "$ROOT/verify/tools/run_capped.py" --mem-gb 6 --time-s 600 -- ./pan "$@" > dump.txt 2>> "$log" )
	status=$?
	grep -v '^X|' "$B/dump.txt" >> "$log"
else
	( cd "$B" && python3 "$ROOT/verify/tools/run_capped.py" --mem-gb 6 --time-s 600 -- ./pan "$@" ) >> "$log" 2>&1
	status=$?
fi
echo "# exit status: $status" >> "$log"
rm -f "$HERE/out/$name.trail"
if [ -f "$B/paxos.pml.trail" ]; then
	cp "$B/paxos.pml.trail" "$HERE/out/$name.trail"
	echo "# trail: out/$name.trail (replay: tools/replay.sh)" >> "$log"
fi
grep -E "^pan:|errors:|states, stored|transitions \(|run_capped|exit status|trail|depth too small|out of memory" "$log" | sed "s/^/[$name] /"
exit 0
