#!/bin/bash
# Builds and runs every directed test (tests/t*.c); one log per test in logs/.
# The explorer runs are listed in REPORT.md and are started by hand.
set -uo pipefail
OUT="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$OUT/logs"
status=0
for src in "$OUT"/tests/t*.c; do
    name="$(basename "$src" .c)"
    bash "$OUT/build.sh" "$name" || { echo "$name: BUILD FAILED"; status=1; continue; }
    "$OUT/build/$name" > "$OUT/logs/$name.log" 2>&1
    code=$?
    echo "exit=$code" >> "$OUT/logs/$name.log"
    if [ "$name" = t16_misc_observations ]; then
        { echo "--- second process:"; "$OUT/build/$name" | grep '^(c)'; } >> "$OUT/logs/$name.log" 2>&1
    fi
    printf '%-26s exit=%d  %s\n' "$name" "$code" "$(grep '^RESULT' "$OUT/logs/$name.log" | tail -1)"
    [ $code -ne 0 ] && status=1
done
exit $status
