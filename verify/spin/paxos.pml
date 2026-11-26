/*
 * paxos.pml -- hand-written Promela model of go_original/pkg/paxos/server.go
 * (single-decree Paxos node) under the scheduler of go_original/pkg/base/state.go.
 *
 * One Promela statement (a d_step) = one scheduler event of the Go code:
 *   timer(t)        = State.TriggerNodeTimer(t)        (server.go:368 TriggerTimer + :295 StartPropose)
 *   deliver(k, w)   = one successor of State.HandleMessage(k, true)   (server.go:79 MessageHandler)
 *
 * Build flags (cpp, given to `spin -a -D...`):
 *   scenario  : -DS0 | -DS1C | -DS3 | -DS2A | -DS3R | -DS1B | -DS2C | -DLIVE | -DLOCK
 *   -DMAJ=n   : majority threshold used by the proposer (2 = code; 1 = weakened mutant K1)
 *   -DHIST    : history variables + safety assertions (R51); never used for conformance counts
 *   -DPROPSEL=n : with HIST, check only property n (1..6); 0/absent = all
 *   -DDUMP    : print the canonical global state before/after every event (use with pan -DPRINTF)
 *   LIVE only : -DRETRIES=n -DONLYQUIET -DPREM_A1 -DPREM_A2 -DPREM_A3 -DGOAL_EXH
 *   LOCK only : -DBCAP=n -DSCAP=n -DPOOLSZ=n -DNOWAIT -DTREJ -DONLYQUIET -DMARKS -DNONORM
 */

/* ---------- constants ---------- */
#define NIL 0
#define V1  1
#define V2  2

#define PH_NONE    0   /* Go: Phase == ""        */
#define PH_PROPOSE 1   /* Go: Phase == "propose" */
#define PH_ACCEPT  2   /* Go: Phase == "accept"  */
#define PH_DECIDE  3   /* Go: Phase == "decide"  */

#define T_PREQ 1   /* ProposeRequest  */
#define T_PRSP 2   /* ProposeResponse */
#define T_AREQ 3   /* AcceptRequest   */
#define T_ARSP 4   /* AcceptResponse  */
#define T_DREQ 5   /* DecideRequest   */

#ifndef MAJ
#define MAJ 2      /* Go: (total/2)+1 with total == 3 */
#endif
#define NPEERS 3

/* ---------- scenario table (verify/SCENARIOS.md) ---------- */
#ifdef S0
#define IV0 V1
#define IV1 NIL
#define FIRST_T0
#define POOLSZ 8
#endif
#ifdef S1C
#define IV0 V1
#define IV1 NIL
#define FIRST_T0
#define INIT_S0_TERMINAL
#define POOLSZ 8
#endif
#ifdef S3
#define IV0 V1
#define IV1 NIL
#define FIRST_T0
#define ISOLATE3
#define POOLSZ 8
#endif
#ifdef S2A
#define IV0 V1
#define IV1 V2
#define FIRST_T0
#define FIRST_T1
#define POOLSZ 12
#endif
#ifdef S3R
#define IV0 V1
#define IV1 NIL
#define ISOLATE3
#define BUDGET0 2
#define BUDGET1 0
#define POOLSZ 12
#endif
#ifdef S1B
#define IV0 V1
#define IV1 NIL
#define BUDGET0 2
#define BUDGET1 0
#define POOLSZ 12
#endif
#ifdef S2C
#define IV0 V1
#define IV1 V2
#define BUDGET0 1
#define BUDGET1 1
#define POOLSZ 12
#endif
#ifdef LIVE
/* R52: as S3 (s3 isolated), first step is s1's timer, then at most RETRIES more timers of s1 */
#define IV0 V1
#define IV1 NIL
#define ISOLATE3
#ifndef RETRIES
#define RETRIES 2
#endif
#define BUDGET0 RETRIES   /* retries left after the first timer */
#define BUDGET1 0
#define POOLSZ 24
#endif
#ifdef LOCK
/* R53: v1, v2, nil; unbounded retries of s1 and s2, made finite by a shift quotient plus caps */
#define IV0 V1
#define IV1 V2
#ifndef BCAP
#define BCAP 3
#endif
#ifndef SCAP
#define SCAP 3
#endif
#ifndef POOLSZ
#define POOLSZ 12
#endif
#endif

#define INITV(i) ((i) == 0 -> IV0 : ((i) == 1 -> IV1 : NIL))   /* Proposer.InitialValue (constant) */

/* ---------- message encoding: one int per message ---------- */
/* bits: v 0-1 | na 2-5 | np 6-9 | ok 10 | n 11-14 | sid 15-18 | to 19-20 | from 21-22 | type 23-25 | mark 26 */
#define SH_NA   2
#define SH_NP   6
#define SH_N    11
#define SH_SID  15
#define MARKBIT 67108864   /* 1 << 26, used only by LOCK+MARKS */
#define M_V(m)    ((m) & 3)
#define M_NA(m)   (((m) >> 2) & 15)
#define M_NP(m)   (((m) >> 6) & 15)
#define M_OK(m)   (((m) >> 10) & 1)
#define M_N(m)    (((m) >> 11) & 15)
#define M_SID(m)  (((m) >> 15) & 15)
#define M_TO(m)   (((m) >> 19) & 3)
#define M_FROM(m) (((m) >> 21) & 3)
#define M_TYPE(m) (((m) >> 23) & 7)
#define MK(ty,f,to,s,n,ok,np,na,v) (((ty) << 23) | ((f) << 21) | ((to) << 19) | ((s) << 15) | ((n) << 11) | ((ok) << 10) | ((np) << 6) | ((na) << 2) | (v))

/* ---------- protocol state: one variable per Go field ---------- */
#ifdef INIT_S0_TERMINAL
/* S1c: the unique terminal state of S0 (checked against the S0 dump by tools/conformance.py) */
byte n_p[3] = 1;
byte n_a[3] = 1;
byte v_a[3] = V1;
byte agreed[3] = V1;
byte pN[3] = { 1, 0, 0 };
byte phase[3] = { PH_DECIDE, PH_NONE, PH_NONE };
byte pNaMax[3];
byte pV[3] = { V1, NIL, NIL };
byte succ[3];
byte resp[3];
byte bits[3];
byte sid[3] = { 1, 0, 0 };
#else
byte n_p[3];      /* ServerAttribute.n_p            */
byte n_a[3];      /* ServerAttribute.n_a            */
byte v_a[3];      /* ServerAttribute.v_a            */
byte agreed[3];   /* ServerAttribute.agreedValue    */
byte pN[3];       /* Proposer.N                     */
byte phase[3];    /* Proposer.Phase                 */
byte pNaMax[3];   /* Proposer.N_a_max               */
byte pV[3];       /* Proposer.V                     */
byte succ[3];     /* Proposer.SuccessCount          */
byte resp[3];     /* Proposer.ResponseCount         */
byte bits[3];     /* Proposer.Responses, bit i = Responses[i] */
byte sid[3];      /* Proposer.SessionId             */
#endif
int pool[POOLSZ]; /* State.Network as a multiset: sorted descending, 0 = empty slot */

#ifdef BUDGET0
byte left[2] = { BUDGET0, BUDGET1 };   /* remaining timer firings per proposer (scenario budget, part of the key) */
#endif

/* scratch, not part of the state vector; always written before read inside one d_step */
hidden int h_m;
hidden int h_x;
hidden int h_f;
hidden int h_t;
hidden int h_i;
hidden int h_q;
hidden int h_b;
hidden int h_s;
hidden int off_b;    /* LOCK: cumulative ballot shift, for printing concrete values in trail replays */
hidden int off_s0;
hidden int off_s1;

/* ---------- history variables (R51 only) ---------- */
#ifdef HIST
#ifndef BMAX
#define BMAX 5
#endif
#ifndef PROPSEL
#define PROPSEL 0
#endif
#define VIDX(b,v) ((b) * 3 + (v))
#define QUORUM(x) (((x) & 1) + (((x) >> 1) & 1) + (((x) >> 2) & 1) >= 2)   /* true majority of 3, independent of MAJ */
byte voted[(BMAX + 1) * 3];   /* voted[VIDX(b,v)] = bitmask of acceptors that ever accepted (b,v) */
bit ch[3];                    /* ch[v] = some (b,v) was accepted by two distinct acceptors */
#define CHK(n, e) assert((PROPSEL != 0 && PROPSEL != n) || (e))
#endif

/* ---------- LOCK ghost: kind of the last event, for the LTL formula ---------- */
#ifdef LOCK
#define EV_T0   1
#define EV_T1   2
#define EV_DEL  3
#define EV_MARK 4
byte ev;
#define SETEV(x) ev = x
#else
#define SETEV(x) skip
#endif

/* ---------- which pending messages may be delivered ---------- */
#ifdef ISOLATE3
#define DELIVERABLE(m) (!(M_FROM(m) != M_TO(m) && (M_FROM(m) == 2 || M_TO(m) == 2)))
#else
#define DELIVERABLE(m) (true)
#endif
#ifdef LOCK
#define ROOMD (pool[POOLSZ - 2] == 0)   /* cap: room for the up to 3 messages a delivery can emit */
#else
#define ROOMD (true)
#endif
#define EN(k) (pool[k] != 0 && DELIVERABLE(pool[k]) && ROOMD)

/* The Go handler returns two successors ("advance", "keep waiting") exactly in this case
 * (server.go:172-200 and :237-263): a fresh reply of the current session and phase brings
 * SuccessCount to the majority while ResponseCount != total. */
#define TWOSUCC(m) ( ((M_TYPE(m) == T_PRSP && phase[M_TO(m)] == PH_PROPOSE) || (M_TYPE(m) == T_ARSP && phase[M_TO(m)] == PH_ACCEPT)) \
	&& M_SID(m) == sid[M_TO(m)] && ((bits[M_TO(m)] >> M_FROM(m)) & 1) == 0 \
	&& (succ[M_TO(m)] + M_OK(m)) >= MAJ && (resp[M_TO(m)] + 1) != NPEERS )

#define ANY4  (EN(0) || EN(1) || EN(2) || EN(3))
#define ANY8  (ANY4 || EN(4) || EN(5) || EN(6) || EN(7))
#define ANY12 (ANY8 || EN(8) || EN(9) || EN(10) || EN(11))
#define ANY16 (ANY12 || EN(12) || EN(13) || EN(14) || EN(15))
#define ANY20 (ANY16 || EN(16) || EN(17) || EN(18) || EN(19))
#define ANY24 (ANY20 || EN(20) || EN(21) || EN(22) || EN(23))
#if POOLSZ == 8
#define ANYEN ANY8
#endif
#if POOLSZ == 12
#define ANYEN ANY12
#endif
#if POOLSZ == 16
#define ANYEN ANY16
#endif
#if POOLSZ == 20
#define ANYEN ANY20
#endif
#if POOLSZ == 24
#define ANYEN ANY24
#endif
#ifdef LIVE
/* SPIN's LTL parser cannot take the 24-slot expression, so LIVE keeps it in a derived bit that is
 * recomputed at the end of every event (a function of the pool: it cannot split states). */
bit busy;
#define quiet (!busy)                                      /* no deliverable message is pending */
#define SETBUSY busy = (ANYEN)
#else
#define quiet (!(ANYEN))
#define SETBUSY skip
#endif

/* ---------- printing (no effect on the state) ---------- */
inline p_node(t) {
	printf("%d,%d,%d,%d,%d,", t, n_p[t], n_a[t], v_a[t], agreed[t]);
	printf("%d,%d,%d,%d,", pN[t], phase[t], pNaMax[t], pV[t]);
	printf("%d,%d,%d,%d", succ[t], resp[t], bits[t], sid[t])
}
inline p_msg(m) {
	printf("%d,%d,%d,%d,%d,", M_TYPE(m), M_FROM(m), M_TO(m), M_SID(m), M_N(m));
	printf("%d,%d,%d,%d", M_OK(m), M_NP(m), M_NA(m), M_V(m))
}
#ifdef DUMP
inline dumpg() {
	p_node(0); printf(";"); p_node(1); printf(";"); p_node(2); printf("#");
	h_q = 0;
	do
	:: h_q < POOLSZ -> printf("%d,", pool[h_q]); h_q++
	:: else -> break
	od;
#ifdef BUDGET0
	printf("#%d,%d", left[0], left[1])
#else
	printf("#")
#endif
}
#define DUMPG dumpg()
#else
#define DUMPG skip
#endif

/* ---------- canonical pool ---------- */
inline pool_insert() {   /* inserts h_x, keeps descending order */
	assert(pool[POOLSZ - 1] == 0);   /* POOLSZ is large enough for the scenario */
	h_i = POOLSZ - 1;
	do
	:: h_i > 0 && pool[h_i - 1] < h_x -> pool[h_i] = pool[h_i - 1]; h_i--
	:: else -> break
	od;
	pool[h_i] = h_x
}
inline pool_remove(k) {
	h_i = k;
	do
	:: h_i < POOLSZ - 1 -> pool[h_i] = pool[h_i + 1]; h_i++
	:: else -> break
	od;
	pool[POOLSZ - 1] = 0
}
inline send() {          /* State.Receive of one message h_x */
	printf("/"); p_msg(h_x);
	pool_insert()
}

/* ---------- LOCK only: shift quotient ---------- */
#ifdef LOCK
#define MINB(e) if :: (e) < h_b -> h_b = (e) :: else fi
#define OWNER(m) ((M_TYPE(m) & 1) -> M_FROM(m) : M_TO(m))   /* proposer whose session the message belongs to */
inline pool_sort() {
	h_i = 1;
	do
	:: h_i < POOLSZ ->
		h_x = pool[h_i]; h_q = h_i;
		do
		:: h_q > 0 && pool[h_q - 1] < h_x -> pool[h_q] = pool[h_q - 1]; h_q--
		:: else -> break
		od;
		pool[h_q] = h_x; h_i++
	:: else -> break
	od
}
inline norm_node_min(t) {
	MINB(n_p[t]);
	if :: phase[t] != PH_NONE -> MINB(pN[t] - 1) :: else fi;
	if :: pNaMax[t] > 0 -> MINB(pNaMax[t] - 1) :: else fi;
	if :: n_a[t] > 0 -> MINB(n_a[t] - 1) :: else fi
}
inline norm_node_sub(t) {
	n_p[t] = n_p[t] - h_b;
	if :: phase[t] != PH_NONE -> pN[t] = pN[t] - h_b :: else fi;
	if :: pNaMax[t] > 0 -> pNaMax[t] = pNaMax[t] - h_b :: else fi;
	if :: n_a[t] > 0 -> n_a[t] = n_a[t] - h_b :: else fi
}
inline norm_sid(t) {
	h_s = sid[t];
	h_q = 0;
	do
	:: h_q < POOLSZ && pool[h_q] != 0 ->
		if :: OWNER(pool[h_q]) == t && M_SID(pool[h_q]) < h_s -> h_s = M_SID(pool[h_q]) :: else fi;
		h_q++
	:: else -> break
	od;
	if
	:: h_s > 0 ->
		sid[t] = sid[t] - h_s;
		h_q = 0;
		do
		:: h_q < POOLSZ && pool[h_q] != 0 ->
			if :: OWNER(pool[h_q]) == t -> pool[h_q] = pool[h_q] - (h_s << SH_SID) :: else fi;
			h_q++
		:: else -> break
		od
	:: else
	fi
}
/* Subtract the same constant from every ballot-valued field (and, per proposer, from every
 * session id).  The handlers only compare ballots (>, >=), copy them and add 1, and only test
 * session ids for equality, so the shifted state behaves exactly like the original one.
 * 0 keeps its meaning "never accepted" for n_a / N_a_max / reply.N_a, and every ballot that
 * can still become an accepted ballot (Proposer.N, request.N) stays >= 1. */
inline normalise() {
#ifndef NONORM
	h_b = 15;
	norm_node_min(0); norm_node_min(1); norm_node_min(2);
	h_q = 0;
	do
	:: h_q < POOLSZ && pool[h_q] != 0 ->
		if
		:: M_TYPE(pool[h_q]) == T_PREQ || M_TYPE(pool[h_q]) == T_AREQ -> MINB(M_N(pool[h_q]) - 1)
		:: M_TYPE(pool[h_q]) == T_PRSP ->
			MINB(M_NP(pool[h_q]));
			if :: M_NA(pool[h_q]) > 0 -> MINB(M_NA(pool[h_q]) - 1) :: else fi
		:: M_TYPE(pool[h_q]) == T_ARSP -> MINB(M_NP(pool[h_q]))
		:: else
		fi;
		h_q++
	:: else -> break
	od;
	if
	:: h_b > 0 ->
		norm_node_sub(0); norm_node_sub(1); norm_node_sub(2);
		h_q = 0;
		do
		:: h_q < POOLSZ && pool[h_q] != 0 ->
			if
			:: M_TYPE(pool[h_q]) == T_PREQ || M_TYPE(pool[h_q]) == T_AREQ -> pool[h_q] = pool[h_q] - (h_b << SH_N)
			:: M_TYPE(pool[h_q]) == T_PRSP ->
				if :: M_NA(pool[h_q]) > 0 -> pool[h_q] = pool[h_q] - (h_b << SH_NA) :: else fi;
				pool[h_q] = pool[h_q] - (h_b << SH_NP)
			:: M_TYPE(pool[h_q]) == T_ARSP -> pool[h_q] = pool[h_q] - (h_b << SH_NP)
			:: else
			fi;
			h_q++
		:: else -> break
		od;
		off_b = off_b + h_b
	:: else
	fi;
	norm_sid(0); off_s0 = off_s0 + h_s;
	norm_sid(1); off_s1 = off_s1 + h_s;
	pool_sort()
#endif
}
#define NORMALISE normalise(); printf("|%d,%d,%d", off_b, off_s0, off_s1)
#else
#define NORMALISE skip
#endif

/* ---------- timer: server.go TriggerTimer -> StartPropose ---------- */
inline timer(t) {
	printf("X|"); DUMPG; printf("|"); p_node(t); printf("|T|0|");
	assert(INITV(t) != NIL && n_p[t] < 15 && sid[t] < 15);
	pN[t] = n_p[t] + 1;           /* newN := server.n_p + 1 (no node id) */
	sid[t] = sid[t] + 1;
	phase[t] = PH_PROPOSE;
	succ[t] = 0; resp[t] = 0; bits[t] = 0;
	pNaMax[t] = 0;
	pV[t] = INITV(t);
	h_x = MK(T_PREQ, t, 0, sid[t], pN[t], 0, 0, 0, 0); send();
	h_x = MK(T_PREQ, t, 1, sid[t], pN[t], 0, 0, 0, 0); send();
	h_x = MK(T_PREQ, t, 2, sid[t], pN[t], 0, 0, 0, 0); send();
#ifdef BUDGET0
	left[t] = left[t] - 1;
#endif
	printf("|"); p_node(t); printf("|"); DUMPG;
	NORMALISE;
	SETBUSY;
	printf("\n")
}

/* ---------- delivery: server.go MessageHandler, one successor ---------- */
/* wantwait = 0: the single successor, or the "advance" successor when there are two;
 * wantwait = 1: the "keep waiting" successor (only offered when TWOSUCC holds). */
inline deliver(k, wantwait) {
	h_m = pool[k]; h_f = M_FROM(h_m); h_t = M_TO(h_m);
	printf("X|"); DUMPG; printf("|"); p_node(h_t); printf("|"); p_msg(h_m); printf("|%d|", wantwait);
	pool_remove(k);
	if
	:: M_TYPE(h_m) == T_PREQ ->                                   /* server.go:83-109 */
		assert(wantwait == 0);
		h_x = MK(T_PRSP, h_t, h_f, M_SID(h_m), 0, (M_N(h_m) > n_p[h_t]), n_p[h_t], n_a[h_t], v_a[h_t]);
		if
		:: M_N(h_m) > n_p[h_t] -> n_p[h_t] = M_N(h_m)
		:: else
		fi;
		send()
	:: M_TYPE(h_m) == T_AREQ ->                                   /* server.go:112-138 */
		assert(wantwait == 0);
		h_x = MK(T_ARSP, h_t, h_f, M_SID(h_m), 0, (M_N(h_m) >= n_p[h_t]), n_p[h_t], 0, 0);
		if
		:: M_N(h_m) >= n_p[h_t] ->
			n_p[h_t] = M_N(h_m); n_a[h_t] = M_N(h_m); v_a[h_t] = M_V(h_m);
#ifdef HIST
			assert(M_N(h_m) <= BMAX);
			CHK(3, M_V(h_m) != NIL && (M_V(h_m) == IV0 || M_V(h_m) == IV1));
			voted[VIDX(M_N(h_m), M_V(h_m))] = voted[VIDX(M_N(h_m), M_V(h_m))] | (1 << h_t);
			if
			:: QUORUM(voted[VIDX(M_N(h_m), M_V(h_m))]) -> ch[M_V(h_m)] = 1
			:: else
			fi;
			CHK(1, !(ch[V1] && ch[V2]))
#endif
		:: else
		fi;
		send()
	:: M_TYPE(h_m) == T_DREQ ->                                   /* server.go:141-148 */
		assert(wantwait == 0);
#ifdef HIST
		CHK(4, agreed[h_t] == NIL || agreed[h_t] == M_V(h_m));
		CHK(5, ch[M_V(h_m)]);
		CHK(3, M_V(h_m) != NIL && (M_V(h_m) == IV0 || M_V(h_m) == IV1));
#endif
		agreed[h_t] = M_V(h_m);
		v_a[h_t] = M_V(h_m)                                       /* n_a is not touched */
#ifdef HIST
		;
		CHK(2, (agreed[0] == NIL || agreed[1] == NIL || agreed[0] == agreed[1])
			&& (agreed[0] == NIL || agreed[2] == NIL || agreed[0] == agreed[2])
			&& (agreed[1] == NIL || agreed[2] == NIL || agreed[1] == agreed[2]))
#endif
	:: M_TYPE(h_m) == T_PRSP ->                                   /* server.go:151-217 */
		if
		:: phase[h_t] == PH_PROPOSE && M_SID(h_m) == sid[h_t] && ((bits[h_t] >> h_f) & 1) == 0 ->
			resp[h_t]++;
			bits[h_t] = bits[h_t] | (1 << h_f);
			if
			:: M_OK(h_m) == 1 ->
				succ[h_t]++;
				if
				:: M_NA(h_m) > pNaMax[h_t] -> pNaMax[h_t] = M_NA(h_m); pV[h_t] = M_V(h_m)
				:: else
				fi
			:: else
			fi;
			if
			:: succ[h_t] >= MAJ && wantwait == 0 ->               /* movingNode */
				phase[h_t] = PH_ACCEPT;
				resp[h_t] = 0; succ[h_t] = 0; bits[h_t] = 0;
				h_x = MK(T_AREQ, h_t, 0, sid[h_t], pN[h_t], 0, 0, 0, pV[h_t]); send();
				h_x = MK(T_AREQ, h_t, 1, sid[h_t], pN[h_t], 0, 0, 0, pV[h_t]); send();
				h_x = MK(T_AREQ, h_t, 2, sid[h_t], pN[h_t], 0, 0, 0, pV[h_t]); send()
			:: else ->                                            /* staticNode */
				assert(wantwait == 0 || (succ[h_t] >= MAJ && resp[h_t] != NPEERS))
			fi
		:: else -> assert(wantwait == 0)                          /* duplicate, other phase, other session */
		fi
	:: M_TYPE(h_m) == T_ARSP ->                                   /* server.go:220-280 */
		if
		:: phase[h_t] == PH_ACCEPT && M_SID(h_m) == sid[h_t] && ((bits[h_t] >> h_f) & 1) == 0 ->
			resp[h_t]++;
			bits[h_t] = bits[h_t] | (1 << h_f);
			if
			:: M_OK(h_m) == 1 -> succ[h_t]++
			:: else
			fi;
			if
			:: succ[h_t] >= MAJ && wantwait == 0 ->               /* movingNode */
#ifdef HIST
				assert(pN[h_t] <= BMAX);
				CHK(6, QUORUM(voted[VIDX(pN[h_t], pV[h_t])]));
#endif
				phase[h_t] = PH_DECIDE;
				resp[h_t] = 0; succ[h_t] = 0; bits[h_t] = 0;
				h_x = MK(T_DREQ, h_t, 0, sid[h_t], 0, 0, 0, 0, pV[h_t]); send();
				h_x = MK(T_DREQ, h_t, 1, sid[h_t], 0, 0, 0, 0, pV[h_t]); send();
				h_x = MK(T_DREQ, h_t, 2, sid[h_t], 0, 0, 0, 0, pV[h_t]); send()
			:: else ->
				assert(wantwait == 0 || (succ[h_t] >= MAJ && resp[h_t] != NPEERS))
			fi
		:: else -> assert(wantwait == 0)
		fi
	fi;
	printf("|"); p_node(h_t); printf("|"); DUMPG;
	SETEV(EV_DEL);
	NORMALISE;
	SETBUSY;
	printf("\n")
}

/* two options per pool slot: the normal successor and, when the handler returns two, "keep waiting" */
#ifdef NOWAIT
#define SLOT(k) :: d_step { EN(k) -> deliver(k, 0) }
#else
#define SLOT(k) :: d_step { EN(k) -> deliver(k, 0) } :: d_step { EN(k) && TWOSUCC(pool[k]) -> deliver(k, 1) }
#endif

/* =====================================================================
 * Conformance / safety scenarios: ONE process, one d_step per event,
 * control always returns to the same location.
 * ===================================================================== */
#ifndef LIVE
#ifndef LOCK
active proctype Sched() {
#ifdef FIRST_T0
	d_step {
#ifdef HIST
#ifdef INIT_S0_TERMINAL
		/* history of the S0 terminal state: all three acceptors accepted (1, v1) */
		voted[VIDX(1, V1)] = 7; ch[V1] = 1;
#endif
#endif
		timer(0)
	};
#endif
#ifdef FIRST_T1
	d_step { timer(1) };
#endif
end:
	do
	SLOT(0) SLOT(1) SLOT(2) SLOT(3) SLOT(4) SLOT(5) SLOT(6) SLOT(7)
#if POOLSZ > 8
	SLOT(8) SLOT(9) SLOT(10) SLOT(11)
#endif
#ifdef BUDGET0
	:: d_step { left[0] > 0 && INITV(0) != NIL -> timer(0) }
	:: d_step { left[1] > 0 && INITV(1) != NIL -> timer(1) }
#endif
	od
}
#endif
#endif

/* =====================================================================
 * R52 liveness: two processes.
 *   Net : only deliveries.  pan -f (weak process fairness) on Net = assumption A1.
 *   Env : first s1's timer; afterwards either idles (always possible, so -f on Env
 *         is vacuous) or fires s1's timer again while retries remain.
 * ===================================================================== */
#ifdef LIVE
#define done      (agreed[0] != NIL && agreed[1] != NIL)
#define exhausted (left[0] == 0)
#define tmrstuck  (quiet && !done && left[0] > 0)
#define stuckmaj  ((phase[0] == PH_PROPOSE || phase[0] == PH_ACCEPT) && succ[0] >= MAJ)
#ifdef ONLYQUIET
#define TGUARD (left[0] > 0 && quiet && !done)     /* the timer is never premature */
#else
#define TGUARD (left[0] > 0)
#endif

bit tick;   /* ghost: toggled by the idle step only */
active proctype Env() {
	d_step { left[0] = left[0] + 1; timer(0) };   /* the first timer is not a retry */
end:
	do
	:: d_step { TGUARD -> timer(0) }
	:: tick = !tick                  /* idle: time passes and nothing happens (pan rejects a bare skip self-loop) */
	od
}
active proctype Net() {
end:
	do
	SLOT(0) SLOT(1) SLOT(2) SLOT(3) SLOT(4) SLOT(5) SLOT(6) SLOT(7)
	SLOT(8) SLOT(9) SLOT(10) SLOT(11) SLOT(12) SLOT(13) SLOT(14) SLOT(15)
	SLOT(16) SLOT(17) SLOT(18) SLOT(19) SLOT(20) SLOT(21) SLOT(22) SLOT(23)
	od
}

#ifdef PREM_A1
#define PA1 ([]<> quiet)
#else
#define PA1 (true)
#endif
#ifdef PREM_A2
#define PA2 ([]<> !tmrstuck)
#else
#define PA2 (true)
#endif
#ifdef PREM_A3
#define PA3 ([]<> !stuckmaj)
#else
#define PA3 (true)
#endif
#ifdef GOAL_EXH
#define GOAL (done || exhausted)
#else
#define GOAL (done)
#endif
ltl live { (PA1 && PA2 && PA3) -> <> GOAL }
#endif

/* =====================================================================
 * R53 livelock: two processes, shift quotient + caps.
 * ===================================================================== */
#ifdef LOCK
#define anylearned (agreed[0] != NIL || agreed[1] != NIL || agreed[2] != NIL)
#define nomarked   (pool[0] < MARKBIT)        /* marked messages sort first */
/* when may proposer t restart?  (every variant only REMOVES timer firings, so a lasso found
 * under a restricted variant is also a lasso of the unrestricted model)
 *   default      : at any time
 *   -DTREJ       : only before its first round, or after it has counted a negative reply in the current round
 *   -DONLYQUIET  : only when no message at all is pending */
#ifdef TREJ
#define TWHEN(t) (phase[t] == PH_NONE || resp[t] > succ[t])
#else
#define TWHEN(t) (true)
#endif
#ifdef ONLYQUIET
#define TG(t) (pool[0] == 0 && n_p[t] < BCAP && sid[t] < SCAP)
#else
#define TG(t) (pool[POOLSZ - 3] == 0 && n_p[t] < BCAP && sid[t] < SCAP && TWHEN(t))
#endif

active proctype Env() {
end:
	do
	:: d_step { TG(0) -> ev = EV_T0; timer(0);
#ifdef MARKS
		/* delivery-fairness bookkeeping, done at s1's timer whenever no marked message is left:
		 * mark every pending message.  "A marking happens infinitely often" then means that every
		 * message that is ever pending is eventually delivered. */
		if
		:: nomarked ->
			h_q = 0;
			do
			:: h_q < POOLSZ && pool[h_q] != 0 -> pool[h_q] = pool[h_q] | MARKBIT; h_q++
			:: else -> break
			od;
			printf("M\n");
			ev = EV_MARK
		:: else
		fi
#else
		skip
#endif
	   }
	:: d_step { TG(1) -> ev = EV_T1; timer(1) }
	od
}
active proctype Net() {
end:
	do
	SLOT(0) SLOT(1) SLOT(2) SLOT(3) SLOT(4) SLOT(5) SLOT(6) SLOT(7)
#if POOLSZ > 8
	SLOT(8) SLOT(9) SLOT(10) SLOT(11)
#endif
#if POOLSZ > 12
	SLOT(12) SLOT(13) SLOT(14) SLOT(15)
#endif
	od
}
/* "nolock" claims that there is NO run in which both proposers restart forever and nobody learns
 * (with MARKS: ... and in which every message is eventually delivered).  EV_MARK is an s1 timer
 * that also started a new marking epoch. */
#ifdef MARKS
ltl nolock { !( ([]<> (ev == EV_MARK)) && ([]<> (ev == EV_T1)) && ([] !anylearned) ) }
#else
ltl nolock { !( ([]<> (ev == EV_T0)) && ([]<> (ev == EV_T1)) && ([] !anylearned) ) }
#endif
#endif
