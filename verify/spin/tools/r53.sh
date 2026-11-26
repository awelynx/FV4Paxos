# R53: livelock of two proposers (sourced by run.sh; uses $S, $ONE, $REPLAY).
# LOCK model = shift quotient + caps (BCAP on ballots, SCAP on session ids, POOLSZ on pending messages).
# cc -DNOSTUTTER: a state without successors (cap reached, or the search depth bound) must not be
# extended by stuttering, otherwise pan reports cycles that are artefacts of the caps.
# -m80 bounds the depth (40 events) to get a short lasso; such a run is NOT exhaustive.
L3="-DLOCK -DBCAP=3 -DSCAP=3 -DPOOLSZ=8"
L4="-DLOCK -DBCAP=4 -DSCAP=4 -DPOOLSZ=8"

# lasso A: every message eventually delivered (MARKS), advance always taken at once (NOWAIT), timers at any time
$ONE r53_b3_fair "$L3 -DMARKS -DNOWAIT" "-DNOSTUTTER" -a -m80
$REPLAY r53_b3_fair "$L3 -DMARKS -DNOWAIT" > /dev/null
sh $S/tools/go_replay.sh r53_b3_fair lassoA 3 v1 v2 -

# lasso B: as A, and a proposer restarts only after it counted a rejection in its current round (TREJ)
$ONE r53_b3_fair_trej "$L3 -DMARKS -DNOWAIT -DTREJ" "-DNOSTUTTER" -a -m80
$REPLAY r53_b3_fair_trej "$L3 -DMARKS -DNOWAIT -DTREJ" > /dev/null
sh $S/tools/go_replay.sh r53_b3_fair_trej lassoB 3 v1 v2 -

# no restriction at all (waiting successor present, no delivery fairness): any lasso
$ONE r53_b3_any "$L3" "-DNOSTUTTER" -a -m80
$REPLAY r53_b3_any "$L3" > /dev/null

# timers only when no message is pending: exhaustive within the caps, no lasso expected
$ONE r53_b3_quiet "$L3 -DONLYQUIET" "-DNOSTUTTER" -a -m100000
$ONE r53_b3_quiet_p12 "-DLOCK -DBCAP=3 -DSCAP=3 -DPOOLSZ=12 -DONLYQUIET" "-DNOSTUTTER" -a -m100000

# B = 4
$ONE r53_b4_fair "$L4 -DMARKS -DNOWAIT" "-DNOSTUTTER" -a -m80
$REPLAY r53_b4_fair "$L4 -DMARKS -DNOWAIT" > /dev/null
$ONE r53_b4_fair_trej "$L4 -DMARKS -DNOWAIT -DTREJ" "-DNOSTUTTER" -a -m80
$REPLAY r53_b4_fair_trej "$L4 -DMARKS -DNOWAIT -DTREJ" > /dev/null
$ONE r53_b4_quiet "$L4 -DONLYQUIET" "-DNOSTUTTER" -a -m100000

# The first formulation of this search did not finish: with the default pool cap (12) the capped
# quotient is too large for -DMEMLIM=4096.  Kept so that the "did not finish" row can be reproduced
# (about one minute, stops itself at the memory limit; the limit is NOT raised).
$ONE r53_b3_p12_fair_trej_dnf "-DLOCK -DBCAP=3 -DSCAP=3 -DMARKS -DNOWAIT -DTREJ" "-DNOSTUTTER -DCOLLAPSE" -a -m100000
