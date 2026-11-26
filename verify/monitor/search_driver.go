package paxos

// Explicit-state search of the real Go handlers with the independent monitor
// (verify/monitor/monitor/monitor.go, package paxosmon) attached as history
// variables. Injected as zz_monitor_search_test.go through `go test -overlay`;
// go_original/ is never modified.
//
// This file is the ADAPTER and the search engine. It is the only place that
// reads unexported fields of package paxos. It hands the monitor nothing but
// scheduler-boundary observations (paxosmon.Obs). The proposer's SuccessCount,
// ResponseCount, Responses, Phase and N_a_max appear here only in the
// deduplication key and in witness statistics; they never reach the monitor.
//
// Memory: a visited state is remembered only as a 128-bit hash of its
// canonical key. Whole states live only in the BFS frontier. In "full" mode
// (small scenarios) the engine also keeps, per state, a parent index and an
// event label, and the edge list, so that paths can be rebuilt by replay and
// the closed graph can be analysed. In "lean" mode (million-state scenarios)
// none of that is kept.

import (
	"coms4113/hw5/pkg/base"
	"coms4113/hw5/pkg/paxosmon"
	"crypto/sha256"
	"encoding/binary"
	"fmt"
	"hash/fnv"
	"os"
	"runtime"
	"sort"
	"strconv"
	"strings"
	"syscall"
	"testing"
	"time"
)

var monPeers = []base.Address{"s1", "s2", "s3"}
var monNames = []string{"s1", "s2", "s3"}

type h128 [16]byte

// ---------- canonical protocol key (does not use the code's Equals/Hash) ----------

func appendVal(b []byte, v interface{}) []byte {
	switch x := v.(type) {
	case nil:
		return append(b, '~')
	case string:
		return strconv.AppendQuote(b, x)
	}
	return append(b, fmt.Sprintf("%#v", v)...)
}

func appendInt(b []byte, tag string, v int) []byte {
	b = append(b, tag...)
	return strconv.AppendInt(b, int64(v), 10)
}

func appendNodeKey(b []byte, n *Server) []byte {
	p := &n.proposer
	b = appendInt(b, "me=", n.me)
	b = appendInt(b, " np=", n.n_p)
	b = appendInt(b, " na=", n.n_a)
	b = appendVal(append(b, " va="...), n.v_a)
	b = appendVal(append(b, " agreed="...), n.agreedValue)
	b = appendInt(b, "|N=", p.N)
	b = strconv.AppendQuote(append(b, " phase="...), p.Phase)
	b = appendInt(b, " max=", p.N_a_max)
	b = appendVal(append(b, " V="...), p.V)
	b = appendInt(b, " succ=", p.SuccessCount)
	b = appendInt(b, " resp=", p.ResponseCount)
	b = append(b, " bits="...)
	for _, r := range p.Responses {
		if r {
			b = append(b, '1')
		} else {
			b = append(b, '0')
		}
	}
	b = appendInt(b, " sid=", p.SessionId)
	b = appendVal(append(b, " init="...), p.InitialValue)
	if n.timeout != nil {
		b = append(b, " timer"...)
	}
	return b
}

func appendMsgKey(b []byte, m base.Message) []byte {
	switch x := m.(type) {
	case *ProposeRequest:
		b = append(b, "PRQ "...)
		b = append(append(append(b, x.From()...), ' '), x.To()...)
		b = appendInt(b, " sid=", x.SessionId)
		b = appendInt(b, " N=", x.N)
	case *ProposeResponse:
		b = append(b, "PRS "...)
		b = append(append(append(b, x.From()...), ' '), x.To()...)
		b = appendInt(b, " sid=", x.SessionId)
		b = strconv.AppendBool(append(b, " ok="...), x.Ok)
		b = appendInt(b, " np=", x.N_p)
		b = appendInt(b, " na=", x.N_a)
		b = appendVal(append(b, " va="...), x.V_a)
	case *AcceptRequest:
		b = append(b, "ARQ "...)
		b = append(append(append(b, x.From()...), ' '), x.To()...)
		b = appendInt(b, " sid=", x.SessionId)
		b = appendInt(b, " N=", x.N)
		b = appendVal(append(b, " V="...), x.V)
	case *AcceptResponse:
		b = append(b, "ARS "...)
		b = append(append(append(b, x.From()...), ' '), x.To()...)
		b = appendInt(b, " sid=", x.SessionId)
		b = strconv.AppendBool(append(b, " ok="...), x.Ok)
		b = appendInt(b, " np=", x.N_p)
	case *DecideRequest:
		b = append(b, "DRQ "...)
		b = append(append(append(b, x.From()...), ' '), x.To()...)
		b = appendInt(b, " sid=", x.SessionId)
		b = appendVal(append(b, " V="...), x.V)
	default:
		panic(fmt.Sprintf("unsupported message %T", m))
	}
	return b
}

func msgHash(m base.Message) uint64 {
	h := fnv.New64a()
	_, _ = h.Write(appendMsgKey(nil, m))
	return h.Sum64()
}

// ---------- scheduler-boundary observation ----------

func monView(n *Server) paxosmon.NodeView {
	return paxosmon.NodeView{Addr: string(n.peers[n.me]), Np: n.n_p, Na: n.n_a, Va: n.v_a,
		Agreed: n.agreedValue, Initial: n.proposer.InitialValue}
}

func monMsg(m base.Message) paxosmon.Msg {
	f, t := string(m.From()), string(m.To())
	switch x := m.(type) {
	case *ProposeRequest:
		return paxosmon.Msg{Kind: paxosmon.Prepare, From: f, To: t, Session: x.SessionId, N: x.N}
	case *ProposeResponse:
		return paxosmon.Msg{Kind: paxosmon.Promise, From: f, To: t, Session: x.SessionId, Ok: x.Ok, Np: x.N_p, Na: x.N_a, Va: x.V_a}
	case *AcceptRequest:
		return paxosmon.Msg{Kind: paxosmon.AcceptReq, From: f, To: t, Session: x.SessionId, N: x.N, V: x.V}
	case *AcceptResponse:
		return paxosmon.Msg{Kind: paxosmon.AcceptResp, From: f, To: t, Session: x.SessionId, Ok: x.Ok, Np: x.N_p}
	case *DecideRequest:
		return paxosmon.Msg{Kind: paxosmon.Decide, From: f, To: t, Session: x.SessionId, V: x.V}
	}
	panic(fmt.Sprintf("unsupported message %T", m))
}

// emittedBy recovers, in handler order, the messages a transition appended to
// the network. State.UpdateNode appends the handler's responses at the end and
// State.DeleteMessage(i) then moves the last element into slot i.
// deleted < 0 means nothing was deleted (timer, duplicate delivery).
// With check=true the positional result is cross-checked by pointer identity.
func emittedBy(parent, child *base.State, deleted int, check bool) []base.Message {
	l := len(parent.Network)
	var out []base.Message
	if deleted < 0 {
		out = append(out, child.Network[l:]...)
	} else if k := len(child.Network) - (l - 1); k > 0 {
		out = append(out, child.Network[l:l+k-1]...)
		out = append(out, child.Network[deleted])
	}
	if !check {
		return out
	}
	old := map[base.Message]bool{}
	for _, m := range parent.Network {
		old[m] = true
	}
	fresh := 0
	for _, m := range child.Network {
		if !old[m] {
			fresh++
		}
	}
	for _, m := range out {
		if old[m] {
			panic("emittedBy: positional reconstruction returned an old message")
		}
	}
	if fresh != len(out) {
		panic("emittedBy: positional reconstruction disagrees with pointer identity")
	}
	return out
}

// ---------- scenarios (verify/SCENARIOS.md) ----------

type scenario struct {
	name     string
	init     [3]interface{}
	prefix   []int  // timers fired, in this order, as the first steps
	anyTime  [3]int // further timer budget per node, usable at any time
	s2bGuard bool   // s2's timer only where >= 2 nodes have n_a==1 and v_a=="v1"
	dup      int    // duplicate budget (from != to only)
	drop     int    // drop budget (from != to only)
	isolate3 bool   // no message to or from s3 is ever delivered, duplicated or dropped
	fromS0   bool   // start from the terminal state(s) of S0
	lean     bool   // million-state scenario: no parent pointers, no edge list
	pilotS   int    // pilot protocol states (0 = none given)
	pilotE   int    // pilot protocol edges
}

var v1v2 = [3]interface{}{"v1", "v2", nil}
var v1only = [3]interface{}{"v1", nil, nil}

var scenarios = []scenario{
	{name: "S3", init: v1only, prefix: []int{0}, isolate3: true, pilotS: 23, pilotE: 33},
	{name: "S3d", init: v1only, prefix: []int{0}, isolate3: true, drop: 1, pilotS: 37, pilotE: 56},
	{name: "S1c", init: v1only, prefix: []int{0}, fromS0: true, pilotS: 847, pilotE: 2746},
	{name: "S0", init: v1only, prefix: []int{0}, pilotS: 883, pilotE: 2842},
	{name: "S3r", init: v1only, anyTime: [3]int{2, 0, 0}, isolate3: true, pilotS: 1114, pilotE: 2989},
	{name: "S1a", init: v1only, prefix: []int{0}, dup: 1, drop: 1, pilotS: 24676, pilotE: 121270},
	{name: "S2a", init: v1v2, prefix: []int{0, 1}, pilotS: 152460, pilotE: 796734},
	{name: "S2b", init: v1v2, prefix: []int{0}, anyTime: [3]int{0, 1, 0}, s2bGuard: true, lean: true, pilotS: 1625356, pilotE: 10412009},
	{name: "S1b", init: v1only, anyTime: [3]int{2, 0, 0}, lean: true, pilotS: 2305022, pilotE: 14283573},
	{name: "S2c", init: v1v2, anyTime: [3]int{1, 1, 0}, lean: true, pilotS: 5149125, pilotE: 31935104},
}

func findScenario(name string) scenario {
	for _, s := range scenarios {
		if s.name == name {
			return s
		}
	}
	panic("unknown scenario " + name)
}

// ---------- search state ----------

type live struct {
	st     *base.State
	mon    *paxosmon.Monitor // nil in protocol-only mode
	monID  uint32
	stage  uint8 // prefix timers already fired
	starts [3]uint8
	dup    uint8
	drop   uint8
	depth  int32
	id     int32
	ph     h128 // hash of the protocol key (incl. budgets)
	sf     uint32
}

func (x *live) server(i int) *Server { return x.st.GetNode(monPeers[i]).(*Server) }

const (
	evTimer = iota
	evDeliver
	evDuplicate
	evDrop
)

// label identifies an event independently of the order of the network slice.
type label struct {
	kind  uint8
	node  uint8 // timer: the node
	succ  uint8
	nsucc uint8
	msg   uint64 // hash of the canonical message key
}

type edgeRec struct {
	kind   uint8
	target int          // handling node (timer, deliver, duplicate)
	succ   int          // chosen successor
	nsucc  int          // number of successors the handler returned
	msg    base.Message // delivered / duplicated / dropped message
	out    []base.Message
}

type succT struct {
	c      *live
	rec    edgeRec
	lab    label
	alarms []paxosmon.Alarm
	ef     uint64
}

// edge predicates
const (
	efTimer uint64 = 1 << iota
	efDeliver
	efDuplicate
	efDrop
	efAlarm
	efTwoSucc         // the handler returned two successors (counted on successor 0)
	efWait            // successor 1 of 2: the "keep waiting" branch
	efPrepDelivered   // a prepare request was handled
	efPrepRejected    // ... and answered Ok=false
	efAlreadyCounted  // W5: reply for the current session/phase from a peer already counted
	efOldSession      // W6: reply whose session id is not the proposer's current one
	efOldSessionNoop  // ... and the handler changed nothing and emitted nothing
	efAdopt           // W7: emitted AcceptRequest value differs from the proposer's initial value
	efAccReq          // an AcceptRequest was handled
	efAccOk           // ... and answered Ok=true (vote evidence examined)
	efNewVote         // ... and the vote was new
	efAccRejected     // ... and answered Ok=false
	efAccBelowNp      // AcceptRequest with N below the acceptor's pre-state n_p (H1 antecedent)
	efNpUp            // n_p of the handling node increased
	efLearn           // agreedValue nil -> non-nil (Q5a evaluated)
	efDecideEmit      // DecideRequest emitted (Q5b evaluated)
	efQ4              // handling node had already learned (Q4 antecedent)
	efReDecide        // DecideRequest delivered to a node that had already learned
	efTimerOnLearned  // timer at a node that had already learned
	efAccEmit         // AcceptRequest emitted (H3 evaluated)
	efAccEmitAdoptLog // ... while the promise log held a non-zero n_a
	efSameBallotOther // ... while another (sender, session) had used the same ballot (H2 antecedent)
	efW8a             // this delivery made the proposer's Ok-promise log hold two different non-zero n_a
	efPromiseOkLogged // Ok promise with n_a != 0 delivered in the proposer's current session (new log entry)
	efPromiseVaNoNa   // Ok promise delivered that carries v_a != nil together with n_a == 0
	efBits            = iota
)

var efNames = []string{"timer", "deliver", "duplicate", "drop", "alarm", "twoSucc", "wait", "prepDelivered", "prepRejected",
	"alreadyCounted", "oldSession", "oldSessionNoop", "adopt", "accReq", "accOk", "newVote", "accRejected", "accBelowNp",
	"npUp", "learn", "decideEmit", "q4", "reDecide", "timerOnLearned", "accEmit", "accEmitAdoptLog", "sameBallotOther",
	"w8a", "promiseOkLogged", "promiseVaNoNa"}

// state predicates
const (
	sfChosen uint32 = 1 << iota
	sfL1
	sfL2
	sfL3
	sfW10
	sfW8a
	sfTimerLeft // an any-time timer could still fire by budget (guards ignored)
	sfDropLeft
	sfDupLeft
	sfTwoActivated
	sfTerminal
	sfBits = iota
)

const sfGoal = sfL1 | sfL2 // W9 / progress goal: both s1 and s2 have learned

func learnedCount(sf uint32) int {
	n := 0
	for _, b := range []uint32{sfL1, sfL2, sfL3} {
		if sf&b != 0 {
			n++
		}
	}
	return n
}

// ---------- engine ----------

type engine struct {
	cfg      scenario
	hist     bool
	full     bool
	buf      []byte
	monID    map[string]uint32
	zeroSucc int // deliveries for which the handler returned no successor

	// hunt mode: stop the BFS at the first edge carrying huntEdge, or at the
	// first terminal state in which nobody has learned (huntTerminal0).
	huntEdge      uint64
	huntTerminal0 bool
}

func newEngine(cfg scenario, hist, full bool) *engine {
	return &engine{cfg: cfg, hist: hist, full: full, monID: map[string]uint32{}}
}

func (e *engine) intern(m *paxosmon.Monitor) uint32 {
	k := m.Key()
	if id, ok := e.monID[k]; ok {
		return id
	}
	id := uint32(len(e.monID) + 1)
	e.monID[k] = id
	return id
}

// hashes fills x.ph and returns the full (protocol + history) hash.
func (e *engine) hashes(x *live) h128 {
	b := e.buf[:0]
	for i := range monPeers {
		b = appendNodeKey(b, x.server(i))
		b = append(b, " ; "...)
	}
	ms := make([]string, 0, len(x.st.Network))
	for _, m := range x.st.Network {
		ms = append(ms, string(appendMsgKey(nil, m)))
	}
	sort.Strings(ms)
	for _, m := range ms {
		b = append(b, m...)
		b = append(b, " , "...)
	}
	b = append(b, "#budget"...)
	b = append(b, x.stage, x.starts[0], x.starts[1], x.starts[2], x.dup, x.drop)
	e.buf = b
	sum := sha256.Sum256(b)
	copy(x.ph[:], sum[:16])
	if !e.hist {
		return x.ph
	}
	var t [20]byte
	copy(t[:16], x.ph[:])
	binary.LittleEndian.PutUint32(t[16:], x.monID)
	sum = sha256.Sum256(t[:])
	var h h128
	copy(h[:], sum[:16])
	return h
}

func (e *engine) stateFlags(x *live) uint32 {
	var sf uint32
	for i, b := range []uint32{sfL1, sfL2, sfL3} {
		if x.server(i).agreedValue != nil {
			sf |= b
		}
	}
	for i := range monPeers {
		if e.cfg.init[i] != nil && int(x.starts[i]) < e.cfg.anyTime[i] {
			sf |= sfTimerLeft
		}
	}
	if int(x.drop) < e.cfg.drop {
		sf |= sfDropLeft
	}
	if int(x.dup) < e.cfg.dup {
		sf |= sfDupLeft
	}
	if x.mon != nil {
		if x.mon.AnyChosen() {
			sf |= sfChosen
		}
		for i, a := range monNames {
			direct := x.server(i).agreedValue
			if direct != x.mon.Learned(a) {
				panic("monitor's learned record disagrees with the node state")
			}
			if direct != nil && !x.mon.HasVoted(a) {
				sf |= sfW10
			}
			if len(x.mon.PromiseNa(a)) >= 2 {
				sf |= sfW8a
			}
		}
		if x.mon.ActivatedCount() >= 2 {
			sf |= sfTwoActivated
		}
	}
	return sf
}

func (e *engine) newRoot() *live {
	s := base.NewState(0, false, false)
	for i, a := range monPeers {
		s.AddNode(a, NewServer(monPeers, i, e.cfg.init[i]), nil)
	}
	x := &live{st: s}
	if e.hist {
		x.mon = paxosmon.New(monNames)
		x.monID = e.intern(x.mon)
	}
	return x
}

// reRoot turns a terminal state of S0 into a root of S1c. The monitor history
// is carried over unchanged; the budgets start again from zero.
func (e *engine) reRoot(t *live) *live {
	x := &live{st: t.st, mon: t.mon}
	if e.hist {
		x.monID = e.intern(x.mon)
	}
	return x
}

func (e *engine) mkChild(x *live, ns *base.State, rec edgeRec) succT {
	ns.Prev = nil // never keep the ancestry alive
	ns.Event = base.Event{}
	c := &live{st: ns, mon: x.mon, monID: x.monID, stage: x.stage, starts: x.starts, dup: x.dup, drop: x.drop, depth: x.depth + 1}
	s := succT{c: c, rec: rec}
	s.lab = label{kind: rec.kind, node: uint8(rec.target), succ: uint8(rec.succ), nsucc: uint8(rec.nsucc)}
	if rec.msg != nil {
		s.lab.msg = msgHash(rec.msg)
	}
	switch rec.kind {
	case evTimer:
		s.ef |= efTimer
	case evDeliver:
		s.ef |= efDeliver
	case evDuplicate:
		s.ef |= efDuplicate
		c.dup++
	case evDrop:
		s.ef |= efDrop
		c.drop++
		return s // no node handled anything: nothing for the monitor to observe
	}
	if rec.nsucc == 2 {
		if rec.succ == 0 {
			s.ef |= efTwoSucc
		} else {
			s.ef |= efWait
		}
	}
	old, cur := x.server(rec.target), c.server(rec.target)
	if cur.n_p > old.n_p {
		s.ef |= efNpUp
	}
	if old.agreedValue != nil {
		s.ef |= efQ4
		if rec.kind == evTimer {
			s.ef |= efTimerOnLearned
		}
	} else if cur.agreedValue != nil {
		s.ef |= efLearn
	}
	accEmit := false
	for _, m := range rec.out {
		switch o := m.(type) {
		case *AcceptRequest:
			accEmit = true
			if o.V != old.proposer.InitialValue {
				s.ef |= efAdopt
			}
			if x.mon != nil && x.mon.OtherAcceptAtBallot(string(o.From()), o.SessionId, o.N) {
				s.ef |= efSameBallotOther
			}
		case *DecideRequest:
			s.ef |= efDecideEmit
		}
	}
	if accEmit {
		s.ef |= efAccEmit
	}
	switch d := rec.msg.(type) {
	case *ProposeRequest:
		s.ef |= efPrepDelivered
		for _, m := range rec.out {
			if r, ok := m.(*ProposeResponse); ok && !r.Ok {
				s.ef |= efPrepRejected
			}
		}
	case *AcceptRequest:
		s.ef |= efAccReq
		if d.N < old.n_p {
			s.ef |= efAccBelowNp
		}
		for _, m := range rec.out {
			if r, ok := m.(*AcceptResponse); ok {
				if r.Ok {
					s.ef |= efAccOk
				} else {
					s.ef |= efAccRejected
				}
			}
		}
	case *DecideRequest:
		if old.agreedValue != nil {
			s.ef |= efReDecide
		}
	case *ProposeResponse:
		if d.Ok && d.N_a == 0 && d.V_a != nil {
			s.ef |= efPromiseVaNoNa
		}
		s.ef |= e.replyFlags(old, cur, d.SessionId, Propose, d.From(), len(rec.out))
	case *AcceptResponse:
		s.ef |= e.replyFlags(old, cur, d.SessionId, Accept, d.From(), len(rec.out))
	}

	if x.mon != nil {
		o := paxosmon.Obs{Timer: rec.kind == evTimer, Node: monNames[rec.target], Before: monView(old), After: monView(cur)}
		if rec.msg != nil {
			d := monMsg(rec.msg)
			o.Delivered = &d
		}
		for _, m := range rec.out {
			o.Emitted = append(o.Emitted, monMsg(m))
		}
		c.mon, s.alarms = x.mon.Step(o)
		if len(s.alarms) > 0 {
			s.ef |= efAlarm
		}
		if c.mon != x.mon {
			c.monID = e.intern(c.mon)
			if o.Delivered != nil {
				switch o.Delivered.Kind {
				case paxosmon.AcceptReq:
					if c.mon.HasVote(o.Node, o.Delivered.N, o.Delivered.V) && !x.mon.HasVote(o.Node, o.Delivered.N, o.Delivered.V) {
						s.ef |= efNewVote
					}
				case paxosmon.Promise:
					if c.mon.PromisesString() != x.mon.PromisesString() {
						s.ef |= efPromiseOkLogged
					}
					if len(c.mon.PromiseNa(o.Node)) >= 2 && len(x.mon.PromiseNa(o.Node)) < 2 {
						s.ef |= efW8a
					}
				}
			}
		}
		if accEmit && len(c.mon.PromiseNa(monNames[rec.target])) > 0 {
			s.ef |= efAccEmitAdoptLog
		}
	}
	return s
}

func (e *engine) replyFlags(old, cur *Server, sid int, phase string, from base.Address, emitted int) uint64 {
	var f uint64
	if sid != old.proposer.SessionId {
		f |= efOldSession
		if emitted == 0 && string(appendNodeKey(nil, old)) == string(appendNodeKey(nil, cur)) {
			f |= efOldSessionNoop
		}
	} else if old.proposer.Phase == phase && old.proposer.Responses[old.serverIndex(from)] {
		f |= efAlreadyCounted
	}
	return f
}

func (e *engine) s2bGuardHolds(x *live) bool {
	n := 0
	for i := range monPeers {
		s := x.server(i)
		if s.n_a == 1 && s.v_a == "v1" {
			n++
		}
	}
	return n >= 2
}

// successors enumerates every enabled event of the scenario at x.
func (e *engine) successors(x *live) []succT {
	cfg := &e.cfg
	var out []succT
	fire := func(idx int, mark func(c *live)) {
		states := x.st.TriggerNodeTimer(monPeers[idx], x.st.GetNode(monPeers[idx]))
		for j, ns := range states {
			s := e.mkChild(x, ns, edgeRec{kind: evTimer, target: idx, succ: j, nsucc: len(states), out: emittedBy(x.st, ns, -1, e.full)})
			mark(s.c)
			out = append(out, s)
		}
	}
	if int(x.stage) < len(cfg.prefix) {
		fire(cfg.prefix[x.stage], func(c *live) { c.stage++ })
		return out
	}
	for i, m := range x.st.Network {
		remote := m.From() != m.To()
		if cfg.isolate3 && remote && (m.From() == "s3" || m.To() == "s3") {
			continue
		}
		target := x.server(0).serverIndex(m.To())
		states := x.st.HandleMessage(i, true)
		if len(states) == 0 {
			e.zeroSucc++
		}
		for j, ns := range states {
			out = append(out, e.mkChild(x, ns, edgeRec{kind: evDeliver, target: target, succ: j, nsucc: len(states), msg: m, out: emittedBy(x.st, ns, i, e.full)}))
		}
		if remote && int(x.dup) < cfg.dup {
			states := x.st.HandleMessage(i, false)
			for j, ns := range states {
				out = append(out, e.mkChild(x, ns, edgeRec{kind: evDuplicate, target: target, succ: j, nsucc: len(states), msg: m, out: emittedBy(x.st, ns, -1, e.full)}))
			}
		}
		if remote && int(x.drop) < cfg.drop {
			ns := x.st.Inherit(base.DropOffEvent(m))
			ns.DeleteMessage(i)
			out = append(out, e.mkChild(x, ns, edgeRec{kind: evDrop, target: target, succ: 0, nsucc: 1, msg: m}))
		}
	}
	for idx := range monPeers {
		if cfg.init[idx] == nil || int(x.starts[idx]) >= cfg.anyTime[idx] {
			continue
		}
		if cfg.s2bGuard && idx == 1 && !e.s2bGuardHolds(x) {
			continue
		}
		i := idx
		fire(i, func(c *live) { c.starts[i]++ })
	}
	return out
}

// ---------- result ----------

type result struct {
	cfg                     scenario
	hist, full              bool
	finished                bool
	states, edges, maxDepth int
	protoStates, protoEdges int // projection: distinct protocol keys, out-degree summed once per key
	monStates               int // distinct monitor histories
	maxFrontier, maxPending int
	deadDeliveries          int
	elapsed                 time.Duration
	edgeCount               [efBits]int
	stateCount              [sfBits]int
	goalStates              int // both s1 and s2 learned
	w2States                int // at least one node learned
	learned2States          int // at least two nodes learned
	alarmByProp             map[string]int
	firstAlarmText          []string
	firstAlarmDepth         int
	terminalsByLearned      [4]int
	terminalClass           map[string]int
	terminalClassDepth      map[string]int
	terminalLive            []*live // kept only for scenarios that feed another one (S0)

	// full mode only
	roots        []*live
	parent       []int32
	plabel       []label
	depth        []int32
	sflags       []uint32
	outStart     []int32
	eSrc, eDst   []int32
	eLabel       []label
	eFlags       []uint64
	firstEdge    [efBits]int32
	firstState   [sfBits]int32
	firstGoal    int32
	alarmEdges   []int32
	alarmProps   map[int32][]string
	eng          *engine
	exampleCache map[int32][]step
	huntHitEdge  int32 // hunt mode: index of the edge that stopped the search, or -1
	huntHitState int32 // hunt mode: id of the terminal state that stopped the search, or -1
}

func rssMB() float64 {
	var ru syscall.Rusage
	_ = syscall.Getrusage(syscall.RUSAGE_SELF, &ru)
	v := float64(ru.Maxrss)
	if runtime.GOOS == "darwin" {
		return v / (1 << 20) // bytes
	}
	return v / 1024 // kilobytes
}

func terminalClassOf(cfg *scenario, x *live) string {
	var b strings.Builder
	fmt.Fprintf(&b, "learned=%d", learnedCount(x.sf))
	for i, a := range monNames {
		if cfg.init[i] == nil {
			continue
		}
		p := x.server(i).proposer
		ph := p.Phase
		if ph == "" {
			ph = "idle"
		}
		fmt.Fprintf(&b, " %s:phase=%s,sid=%d,N=%d,ok=%d/%d", a, ph, p.SessionId, p.N, p.SuccessCount, p.ResponseCount)
	}
	fmt.Fprintf(&b, " any_time_timers_used=%v dup=%d drop=%d undeliverable_pending=%d", x.starts, x.dup, x.drop, len(x.st.Network))
	return b.String()
}

func runSearch(cfg scenario, hist bool, roots []*live, eng *engine, keepTerminals bool) *result {
	full := eng.full
	r := &result{cfg: cfg, hist: hist, full: full, alarmByProp: map[string]int{}, terminalClass: map[string]int{},
		terminalClassDepth: map[string]int{}, eng: eng, firstGoal: -1, alarmProps: map[int32][]string{}, exampleCache: map[int32][]step{},
		huntHitEdge: -1, huntHitState: -1}
	for i := range r.firstEdge {
		r.firstEdge[i] = -1
	}
	for i := range r.firstState {
		r.firstState[i] = -1
	}
	tag := cfg.name + "/protocol-only"
	if hist {
		tag = cfg.name + "/with-history"
	}
	start := time.Now()
	seenFull := map[h128]int32{}
	seenLean := map[h128]struct{}{}
	proto := map[h128]bool{} // value: already expanded once
	discover := func(x *live) bool {
		h := eng.hashes(x)
		if full {
			if _, ok := seenFull[h]; ok {
				x.id = seenFull[h]
				return false
			}
			x.id = int32(len(seenFull))
			seenFull[h] = x.id
		} else {
			if _, ok := seenLean[h]; ok {
				return false
			}
			seenLean[h] = struct{}{}
		}
		if hist {
			if _, ok := proto[x.ph]; !ok {
				proto[x.ph] = false
			}
		}
		x.sf = eng.stateFlags(x)
		for b := 0; b < sfBits; b++ {
			if x.sf&(1<<b) != 0 {
				r.stateCount[b]++
				if full && r.firstState[b] < 0 {
					r.firstState[b] = x.id
				}
			}
		}
		if x.sf&sfGoal == sfGoal {
			r.goalStates++
			if full && r.firstGoal < 0 {
				r.firstGoal = x.id
			}
		}
		if learnedCount(x.sf) >= 2 {
			r.learned2States++
		}
		if learnedCount(x.sf) >= 1 {
			r.w2States++
		}
		r.states++
		return true
	}
	var cur []*live
	for _, x := range roots {
		if discover(x) {
			cur = append(cur, x)
			if full {
				r.roots = append(r.roots, x)
				r.parent = append(r.parent, -1)
				r.plabel = append(r.plabel, label{})
				r.depth = append(r.depth, 0)
				r.sflags = append(r.sflags, x.sf)
			}
		}
	}
	level := 0
search:
	for len(cur) > 0 {
		if len(cur) > r.maxFrontier {
			r.maxFrontier = len(cur)
		}
		var next []*live
		for xi, x := range cur {
			cur[xi] = nil
			if int(x.depth) > r.maxDepth {
				r.maxDepth = int(x.depth)
			}
			if len(x.st.Network) > r.maxPending {
				r.maxPending = len(x.st.Network)
			}
			succs := eng.successors(x)
			if full {
				r.outStart = append(r.outStart, int32(len(r.eSrc)))
			}
			if hist {
				if !proto[x.ph] {
					proto[x.ph] = true
					r.protoEdges += len(succs)
				}
			}
			if len(succs) == 0 {
				lc := learnedCount(x.sf)
				r.terminalsByLearned[lc]++
				c := terminalClassOf(&cfg, x)
				if _, ok := r.terminalClass[c]; !ok {
					r.terminalClassDepth[c] = int(x.depth)
				}
				r.terminalClass[c]++
				if full {
					r.sflags[x.id] |= sfTerminal
				}
				r.stateCount[sfi(sfTerminal)]++
				if keepTerminals {
					r.terminalLive = append(r.terminalLive, x)
				}
				if eng.huntTerminal0 && lc == 0 && full {
					r.huntHitState = x.id
					break search
				}
			}
			for si := range succs {
				s := &succs[si]
				r.edges++
				isNew := discover(s.c)
				for b := 0; b < efBits; b++ {
					if s.ef&(1<<b) != 0 {
						r.edgeCount[b]++
						if full && r.firstEdge[b] < 0 {
							r.firstEdge[b] = int32(len(r.eSrc))
						}
					}
				}
				if len(s.alarms) > 0 {
					if r.firstAlarmText == nil {
						r.firstAlarmDepth = int(s.c.depth)
						for _, a := range s.alarms {
							r.firstAlarmText = append(r.firstAlarmText, a.String())
						}
					}
					seenProp := map[string]bool{}
					var props []string
					for _, a := range s.alarms {
						if !seenProp[a.Prop] {
							seenProp[a.Prop] = true
							r.alarmByProp[a.Prop]++
							props = append(props, a.Prop)
						}
					}
					if full {
						r.alarmEdges = append(r.alarmEdges, int32(len(r.eSrc)))
						r.alarmProps[int32(len(r.eSrc))] = props
					}
				}
				if full {
					r.eSrc = append(r.eSrc, x.id)
					r.eDst = append(r.eDst, s.c.id)
					r.eLabel = append(r.eLabel, s.lab)
					r.eFlags = append(r.eFlags, s.ef)
					if isNew {
						r.parent = append(r.parent, x.id)
						r.plabel = append(r.plabel, s.lab)
						r.depth = append(r.depth, s.c.depth)
						r.sflags = append(r.sflags, s.c.sf)
					}
				}
				if isNew {
					next = append(next, s.c)
				}
				if eng.huntEdge != 0 && s.ef&eng.huntEdge != 0 && full {
					r.huntHitEdge = int32(len(r.eSrc) - 1)
					break search
				}
			}
		}
		level++
		if cfg.lean || r.states > 200000 {
			fmt.Printf("MON %s progress: depth=%d states=%d edges=%d next_frontier=%d elapsed=%.0fs peak_rss=%.0fMB\n",
				tag, level, r.states, r.edges, len(next), time.Since(start).Seconds(), rssMB())
		}
		cur = next
	}
	if full {
		r.outStart = append(r.outStart, int32(len(r.eSrc)))
	}
	r.finished = r.huntHitEdge < 0 && r.huntHitState < 0
	r.elapsed = time.Since(start)
	r.deadDeliveries = eng.zeroSucc
	r.protoStates = len(proto)
	r.monStates = len(eng.monID)
	if !hist {
		r.protoStates, r.protoEdges = r.states, r.edges
	}
	return r
}

// ---------- paths by replay ----------

type step struct {
	from *live
	s    succT
}

// replay re-executes a label sequence from a root. A label names its message by
// content, so it is valid at any state with the same canonical key.
func (r *result) replay(root *live, labs []label) []step {
	x := root
	var out []step
	for _, lab := range labs {
		var hit *succT
		succs := r.eng.successors(x)
		for i := range succs {
			if succs[i].lab == lab {
				hit = &succs[i]
				break
			}
		}
		if hit == nil {
			panic("replay: label is not enabled")
		}
		out = append(out, step{from: x, s: *hit})
		x = hit.c
	}
	return out
}

func (r *result) labelsTo(id int32) (root *live, labs []label) {
	for id >= int32(len(r.roots)) {
		labs = append(labs, r.plabel[id])
		id = r.parent[id]
	}
	for i, j := 0, len(labs)-1; i < j; i, j = i+1, j-1 {
		labs[i], labs[j] = labs[j], labs[i]
	}
	return r.roots[id], labs
}

// pathToState: BFS-tree path (a shortest path) to state id.
func (r *result) pathToState(id int32) []step {
	root, labs := r.labelsTo(id)
	return r.replay(root, labs)
}

// pathToEdge: shortest path to the source of edge e, then e itself.
func (r *result) pathToEdge(e int32) []step {
	root, labs := r.labelsTo(r.eSrc[e])
	return r.replay(root, append(labs, r.eLabel[e]))
}

// forwardPath: shortest edge sequence from state `from` to any state satisfying ok.
func (r *result) forwardPath(from int32, ok func(id int32) bool) []int32 {
	prevEdge := map[int32]int32{from: -1}
	queue := []int32{from}
	for len(queue) > 0 {
		u := queue[0]
		queue = queue[1:]
		if ok(u) {
			var es []int32
			for u != from {
				e := prevEdge[u]
				es = append([]int32{e}, es...)
				u = r.eSrc[e]
			}
			return es
		}
		for e := r.outStart[u]; e < r.outStart[u+1]; e++ {
			if _, seen := prevEdge[r.eDst[e]]; !seen {
				prevEdge[r.eDst[e]] = e
				queue = append(queue, r.eDst[e])
			}
		}
	}
	return nil
}

// canReach returns, per state, whether some state satisfying goal is reachable.
func (r *result) canReach(goal func(id int32) bool) []bool {
	n := len(r.parent)
	deg := make([]int32, n+1)
	for _, d := range r.eDst {
		deg[d+1]++
	}
	for i := 0; i < n; i++ {
		deg[i+1] += deg[i]
	}
	pos := append([]int32(nil), deg...)
	rev := make([]int32, len(r.eDst))
	for e, d := range r.eDst {
		rev[pos[d]] = r.eSrc[e]
		pos[d]++
	}
	can := make([]bool, n)
	var queue []int32
	for i := int32(0); i < int32(n); i++ {
		if goal(i) {
			can[i] = true
			queue = append(queue, i)
		}
	}
	for len(queue) > 0 {
		u := queue[0]
		queue = queue[1:]
		for k := deg[u]; k < deg[u+1]; k++ {
			if p := rev[k]; !can[p] {
				can[p] = true
				queue = append(queue, p)
			}
		}
	}
	return can
}

func describe(s *succT) string {
	var b strings.Builder
	rec := &s.rec
	switch rec.kind {
	case evTimer:
		fmt.Fprintf(&b, "timer %s", monPeers[rec.target])
	case evDeliver:
		fmt.Fprintf(&b, "deliver %s", monMsg(rec.msg))
	case evDuplicate:
		fmt.Fprintf(&b, "duplicate (deliver and keep) %s", monMsg(rec.msg))
	case evDrop:
		return fmt.Sprintf("drop %s", monMsg(rec.msg))
	}
	fmt.Fprintf(&b, " [successor %d of %d", rec.succ, rec.nsucc)
	if len(rec.out) == 0 {
		b.WriteString("; emits nothing]")
	} else {
		var es []string
		for _, m := range rec.out {
			es = append(es, monMsg(m).String())
		}
		fmt.Fprintf(&b, "; emits %s]", strings.Join(es, ", "))
	}
	return b.String()
}

func shortDesc(s *succT) string {
	rec := &s.rec
	if rec.kind == evTimer {
		return fmt.Sprintf("timer %s", monPeers[rec.target])
	}
	m := monMsg(rec.msg)
	kind := strings.SplitN(m.String(), " ", 2)[0]
	e := fmt.Sprintf("%s %s->%s", kind, m.From, m.To)
	switch rec.kind {
	case evDuplicate:
		e = "DUP " + e
	case evDrop:
		return "DROP " + e
	}
	if rec.nsucc > 1 {
		e += fmt.Sprintf(" #%d/%d", rec.succ, rec.nsucc)
	}
	return e
}

func shortPath(p []step) string {
	var es []string
	for i := range p {
		es = append(es, shortDesc(&p[i].s))
	}
	return strings.Join(es, "; ")
}

func learnedSummary(x *live) string {
	var s []string
	for i, a := range monPeers {
		s = append(s, fmt.Sprintf("%s=%#v", a, x.server(i).agreedValue))
	}
	return strings.Join(s, " ")
}

func printPath(tag string, p []step, mark map[int]string) {
	if len(p) == 0 {
		fmt.Printf("MON %s   (the scenario's initial state, empty path)\n", tag)
		return
	}
	for i := range p {
		note := ""
		if m, ok := mark[i]; ok {
			note = "   <== " + m
		}
		fmt.Printf("MON %s   event %d: %s%s\n", tag, i+1, describe(&p[i].s), note)
	}
	end := p[len(p)-1].s.c
	if end.mon != nil {
		fmt.Printf("MON %s   end state: learned: %s; votes=%s\n", tag, learnedSummary(end), end.mon.VotesString())
	} else {
		fmt.Printf("MON %s   end state: learned: %s\n", tag, learnedSummary(end))
	}
}

// fixtureLines converts a path into the tests/scenarios.txt format:
// timer <step> <node> <successor>; deliver|duplicate <step> <emitting step> <message index> <successor>.
func fixtureLines(p []step) []string {
	type origin struct{ step, idx int }
	where := map[base.Message]origin{}
	var lines []string
	for i := range p {
		rec := &p[i].s.rec
		switch rec.kind {
		case evTimer:
			lines = append(lines, fmt.Sprintf("timer %d %d %d", i, rec.target, rec.succ))
		case evDeliver, evDuplicate:
			o, ok := where[rec.msg]
			if !ok {
				panic("fixture: delivered message was not emitted on this path")
			}
			word := "deliver"
			if rec.kind == evDuplicate {
				word = "duplicate"
			}
			lines = append(lines, fmt.Sprintf("%s %d %d %d %d", word, i, o.step, o.idx, rec.succ))
		default:
			panic("fixture: a drop has no fixture form")
		}
		for j, m := range rec.out {
			where[m] = origin{i, j}
		}
	}
	return lines
}

// ---------- reporting ----------

func (r *result) tag() string {
	if r.hist {
		return r.cfg.name + "/with-history"
	}
	return r.cfg.name + "/protocol-only"
}

func ef(b uint64) int {
	for i := 0; i < efBits; i++ {
		if b == 1<<i {
			return i
		}
	}
	panic("ef")
}

func sfi(b uint32) int {
	for i := 0; i < sfBits; i++ {
		if b == 1<<i {
			return i
		}
	}
	panic("sf")
}

func (r *result) ec(b uint64) int { return r.edgeCount[ef(b)] }
func (r *result) sc(b uint32) int { return r.stateCount[sfi(b)] }

func verdict(got, want int) string {
	if want == 0 {
		return "no pilot number"
	}
	if got == want {
		return fmt.Sprintf("MATCHES pilot %d", want)
	}
	return fmt.Sprintf("DIFFERS from pilot %d", want)
}

func report(r *result) {
	t := r.tag()
	mode := "lean (hashed visited set only)"
	if r.full {
		mode = "full (parent indices and edge list kept)"
	}
	fmt.Printf("MON %s FINISHED states=%d edges=%d max_depth=%d max_frontier=%d max_pending=%d zero_successor_deliveries=%d time=%.2fs peak_rss=%.0fMB mode=%s\n",
		t, r.states, r.edges, r.maxDepth, r.maxFrontier, r.maxPending, r.deadDeliveries, r.elapsed.Seconds(), rssMB(), mode)
	if r.hist {
		fmt.Printf("MON %s projection: protocol_states=%d (%s) protocol_edges=%d (%s) distinct_monitor_histories=%d\n",
			t, r.protoStates, verdict(r.protoStates, r.cfg.pilotS), r.protoEdges, verdict(r.protoEdges, r.cfg.pilotE), r.monStates)
	} else {
		fmt.Printf("MON %s pilot check: states %s, edges %s\n", t, verdict(r.states, r.cfg.pilotS), verdict(r.edges, r.cfg.pilotE))
	}
	fmt.Printf("MON %s events: timer=%d deliver=%d duplicate=%d drop=%d\n", t, r.ec(efTimer), r.ec(efDeliver), r.ec(efDuplicate), r.ec(efDrop))
	fmt.Printf("MON %s terminal states: total=%d by_number_of_learned_nodes: 0=%d 1=%d 2=%d 3=%d\n", t,
		r.terminalsByLearned[0]+r.terminalsByLearned[1]+r.terminalsByLearned[2]+r.terminalsByLearned[3],
		r.terminalsByLearned[0], r.terminalsByLearned[1], r.terminalsByLearned[2], r.terminalsByLearned[3])
	classes := make([]string, 0, len(r.terminalClass))
	for c := range r.terminalClass {
		classes = append(classes, c)
	}
	sort.Strings(classes)
	for i, c := range classes {
		if i == 40 {
			fmt.Printf("MON %s   ... %d more terminal classes not printed\n", t, len(classes)-40)
			break
		}
		fmt.Printf("MON %s   terminal class x%d (first at depth %d): %s\n", t, r.terminalClass[c], r.terminalClassDepth[c], c)
	}
}

func reportMonitor(r *result) {
	t := r.tag()
	total := 0
	props := make([]string, 0, len(r.alarmByProp))
	for p, c := range r.alarmByProp {
		props = append(props, p)
		total += c
	}
	sort.Strings(props)
	fmt.Printf("MON %s alarm_edges=%d\n", t, r.ec(efAlarm))
	for _, p := range props {
		fmt.Printf("MON %s   alarm %s: %d edges\n", t, p, r.alarmByProp[p])
	}
	if r.ec(efAlarm) == 0 {
		fmt.Printf("MON %s ALARMS: none (Q2a Q2b Q3 Q4 Q5a Q5b accept-evidence-mismatch H1 H2 H3)\n", t)
	} else {
		fmt.Printf("MON %s FIRST ALARM at event %d (BFS order: no alarm on a shorter path):\n", t, r.firstAlarmDepth)
		for _, a := range r.firstAlarmText {
			fmt.Printf("MON %s   %s\n", t, a)
		}
		if r.full {
			p := r.pathToEdge(r.alarmEdges[0])
			printPath(t, p, nil)
			fmt.Printf("MON %s   history at the alarm: %s\n", t, p[len(p)-1].s.c.mon.Key())
		} else {
			fmt.Printf("MON %s   (lean run: no path kept; rerun with MON_FULL=1 for the path)\n", t)
		}
	}
	fmt.Printf("MON %s antecedents (edges): Q5a learn_transitions=%d | Q5b decide_emissions=%d | Q4 handler_already_learned=%d (decide_redelivered=%d timer=%d) | votes: accept_requests_handled=%d answered_ok=%d new_votes=%d answered_not_ok=%d | H1: n_p_increased=%d accept_request_below_promise=%d | H2: accept_emissions=%d of_which_ballot_already_used_by_other_sender_or_session=%d | H3: accept_emissions=%d of_which_promise_log_had_accepted_value=%d ok_promises_with_accepted_ballot_logged=%d ok_promises_with_va_but_na_zero_delivered=%d\n",
		t, r.ec(efLearn), r.ec(efDecideEmit), r.ec(efQ4), r.ec(efReDecide), r.ec(efTimerOnLearned),
		r.ec(efAccReq), r.ec(efAccOk), r.ec(efNewVote), r.ec(efAccRejected),
		r.ec(efNpUp), r.ec(efAccBelowNp), r.ec(efAccEmit), r.ec(efSameBallotOther), r.ec(efAccEmit), r.ec(efAccEmitAdoptLog), r.ec(efPromiseOkLogged), r.ec(efPromiseVaNoNa))
	fmt.Printf("MON %s antecedents (states): Q2a some_value_chosen=%d two_values_activated=%d | Q2b at_least_two_nodes_learned=%d | W9 s1_and_s2_learned=%d\n",
		t, r.sc(sfChosen), r.sc(sfTwoActivated), r.learned2States, r.goalStates)
	fmt.Printf("MON %s witness counts: W1 chosen_states=%d W2 learned_states=%d W3 two_successor_deliveries=%d W5 already_counted_edges=%d W6 old_session_reply_edges=%d (of_which_noop_verified=%d) W7 adoption_edges=%d W8a edges=%d states=%d W10 states=%d prepare_rejected_edges=%d\n",
		t, r.sc(sfChosen), r.w2States, r.ec(efTwoSucc),
		r.ec(efAlreadyCounted), r.ec(efOldSession), r.ec(efOldSessionNoop), r.ec(efAdopt), r.ec(efW8a), r.sc(sfW8a), r.sc(sfW10), r.ec(efPrepRejected))
}

// reportWitnesses prints one shortest example per witness (full mode only).
func reportWitnesses(r *result) {
	t := r.tag()
	stateEx := func(id, what string, count int, first int32) {
		fmt.Printf("MON %s %s (%s): states=%d\n", t, id, what, count)
		if first >= 0 {
			p := r.pathToState(first)
			fmt.Printf("MON %s %s shortest example (%d events): %s\n", t, id, len(p), shortPath(p))
			printPath(t+" "+id, p, nil)
		}
	}
	edgeEx := func(id, what string, bit uint64) {
		fmt.Printf("MON %s %s (%s): edges=%d\n", t, id, what, r.ec(bit))
		if e := r.firstEdge[ef(bit)]; e >= 0 {
			p := r.pathToEdge(e)
			fmt.Printf("MON %s %s shortest example (%d events): %s\n", t, id, len(p), shortPath(p))
			printPath(t+" "+id, p, map[int]string{len(p) - 1: id})
		}
	}
	stateEx("W1", "some value is chosen", r.sc(sfChosen), r.firstState[sfi(sfChosen)])
	w2 := int32(-1)
	for id, f := range r.sflags {
		if f&(sfL1|sfL2|sfL3) != 0 {
			w2 = int32(id)
			break
		}
	}
	stateEx("W2", "some node has learned", r.w2States, w2)

	// W3: both successors of a two-successor delivery are distinct states and were expanded.
	both, firstTwo := 0, int32(-1)
	for e := int32(0); e < int32(len(r.eSrc)); e++ {
		if r.eFlags[e]&efTwoSucc != 0 && e+1 < int32(len(r.eSrc)) && r.eFlags[e+1]&efWait != 0 && r.eSrc[e+1] == r.eSrc[e] && r.eDst[e] != r.eDst[e+1] {
			both++ // every discovered state is expanded: the search ran to completion
			if firstTwo < 0 {
				firstTwo = e
			}
		}
	}
	fmt.Printf("MON %s W3 (a delivery returns two successors): deliveries=%d with_two_distinct_successor_states_both_expanded=%d\n", t, r.ec(efTwoSucc), both)
	if firstTwo >= 0 {
		p := r.pathToEdge(firstTwo)
		q := r.pathToEdge(firstTwo + 1)
		fmt.Printf("MON %s W3 shortest example: after %d events the next delivery has two successors: %s\n", t, len(p)-1, shortPath(p[:len(p)-1]))
		fmt.Printf("MON %s W3   branch 0: %s\n", t, describe(&p[len(p)-1].s))
		fmt.Printf("MON %s W3   branch 1: %s\n", t, describe(&q[len(q)-1].s))
	}

	// W4: a prepare request is rejected while nothing is chosen yet, and a value is chosen later on that path.
	canChoose := r.canReach(func(id int32) bool { return r.sflags[id]&sfChosen != 0 })
	w4, firstW4 := 0, int32(-1)
	for e := int32(0); e < int32(len(r.eSrc)); e++ {
		d := r.eDst[e]
		if r.eFlags[e]&efPrepRejected != 0 && r.sflags[d]&sfChosen == 0 && canChoose[d] {
			w4++
			if firstW4 < 0 {
				firstW4 = e
			}
		}
	}
	fmt.Printf("MON %s W4 (prepare rejected before anything is chosen, value chosen later on the path): edges=%d (all prepare_rejected_edges=%d)\n", t, w4, r.ec(efPrepRejected))
	if firstW4 >= 0 {
		root, labs := r.labelsTo(r.eSrc[firstW4])
		labs = append(labs, r.eLabel[firstW4])
		at := len(labs) - 1
		for _, e := range r.forwardPath(r.eDst[firstW4], func(id int32) bool { return r.sflags[id]&sfChosen != 0 }) {
			labs = append(labs, r.eLabel[e])
		}
		p := r.replay(root, labs)
		fmt.Printf("MON %s W4 example (%d events, shortest prefix to a rejection plus shortest continuation): %s\n", t, len(p), shortPath(p))
		printPath(t+" W4", p, map[int]string{at: "prepare rejected (Ok=false)", len(p) - 1: "a value is chosen now"})
	}
	edgeEx("W5", "a reply from a peer already counted in this session and phase", efAlreadyCounted)
	edgeEx("W6", "a reply from an old session", efOldSession)
	edgeEx("W7", "AcceptRequest value differs from the proposer's initial value", efAdopt)
	edgeEx("W8a", "Ok promises with two different non-zero n_a in one session", efW8a)
	fmt.Printf("MON %s W9 (both s1 and s2 have learned): states=%d\n", t, r.goalStates)
	if r.firstGoal >= 0 {
		p := r.pathToState(r.firstGoal)
		fmt.Printf("MON %s W9 shortest example (%d events): %s\n", t, len(p), shortPath(p))
		printPath(t+" W9", p, nil)
	}
	stateEx("W10", "a node has learned but never voted", r.sc(sfW10), r.firstState[sfi(sfW10)])
}

// reportProgress: dead states of the closed graph (R08, R12). A state is dead
// when no state with both s1 and s2 learned is reachable from it.
func reportProgress(r *result) {
	t := r.tag()
	can := r.canReach(func(id int32) bool { return r.sflags[id]&sfGoal == sfGoal })
	n := int32(len(r.parent))
	dead, deadTimerLeft, deadDropLeft, deadTerminal := 0, 0, 0, 0
	firstDeadTimerLeft := int32(-1)
	for id := int32(0); id < n; id++ {
		if can[id] {
			continue
		}
		dead++
		if r.sflags[id]&sfTimerLeft != 0 {
			deadTimerLeft++
			if firstDeadTimerLeft < 0 {
				firstDeadTimerLeft = id
			}
		}
		if r.sflags[id]&sfDropLeft != 0 {
			deadDropLeft++
		}
		if r.sflags[id]&sfTerminal != 0 {
			deadTerminal++
		}
	}
	fmt.Printf("MON %s PROGRESS goal=both s1 and s2 learned: states=%d goal_states=%d live_states=%d dead_states=%d (dead and terminal=%d)\n",
		t, n, r.goalStates, int(n)-dead, dead, deadTerminal)
	fmt.Printf("MON %s PROGRESS dead states by remaining budget: retry_timer_budget_left=%d retry_timer_budget_exhausted=%d | drop_budget_left=%d\n",
		t, deadTimerLeft, dead-deadTimerLeft, deadDropLeft)
	if firstDeadTimerLeft >= 0 {
		p := r.pathToState(firstDeadTimerLeft)
		fmt.Printf("MON %s PROGRESS shortest dead state that still has retry budget (%d events): %s\n", t, len(p), shortPath(p))
		printPath(t+" PROGRESS", p, nil)
	}
	// Entry edges: from a live state into a dead state, classified by the event.
	type cls struct {
		n     int
		first int32
	}
	order := []string{"keep-waiting successor (successor 1 of 2)", "drop", "timer", "other delivery"}
	by := map[string]*cls{}
	for _, k := range order {
		by[k] = &cls{first: -1}
	}
	entryTargets := map[int32]bool{}
	for e := int32(0); e < int32(len(r.eSrc)); e++ {
		if !can[r.eSrc[e]] || can[r.eDst[e]] {
			continue
		}
		entryTargets[r.eDst[e]] = true
		k := "other delivery"
		switch {
		case r.eFlags[e]&efWait != 0:
			k = order[0]
		case r.eFlags[e]&efDrop != 0:
			k = "drop"
		case r.eFlags[e]&efTimer != 0:
			k = "timer"
		}
		by[k].n++
		if by[k].first < 0 {
			by[k].first = e
		}
	}
	fmt.Printf("MON %s PROGRESS edges from a live state into a dead state: %d (distinct dead states entered: %d)\n", t,
		by[order[0]].n+by[order[1]].n+by[order[2]].n+by[order[3]].n, len(entryTargets))
	for _, k := range order {
		c := by[k]
		fmt.Printf("MON %s PROGRESS   entry by %s: %d edges\n", t, k, c.n)
		if c.first >= 0 {
			p := r.pathToEdge(c.first)
			src := p[len(p)-1].from
			fmt.Printf("MON %s PROGRESS   shortest example (%d events; before the last event: any_time_timers_used=%v drop_used=%d): %s\n",
				t, len(p), src.starts, src.drop, shortPath(p))
			printPath(t+" PROGRESS "+strings.SplitN(k, " ", 2)[0], p, map[int]string{len(p) - 1: "enters a dead state"})
		}
	}
}

// ---------- test entry ----------

func envList(name, def string) []string {
	v := os.Getenv(name)
	if v == "" {
		v = def
	}
	var out []string
	for _, f := range strings.Split(v, ",") {
		if f = strings.TrimSpace(f); f != "" {
			out = append(out, f)
		}
	}
	return out
}

// s0Terminals runs S0 and returns its terminal states as live states.
func s0Terminals(hist bool) []*live {
	cfg := findScenario("S0")
	eng := newEngine(cfg, hist, false)
	r := runSearch(cfg, hist, []*live{eng.newRoot()}, eng, true)
	return r.terminalLive
}

func rootsFor(eng *engine) []*live {
	if !eng.cfg.fromS0 {
		return []*live{eng.newRoot()}
	}
	var roots []*live
	for _, t := range s0Terminals(eng.hist) {
		roots = append(roots, eng.reRoot(t))
	}
	return roots
}

// runHunt: a bounded search with parent indices that stops at the first hit.
// BFS order makes the reported path a shortest one. Used to get an example
// path in a million-state scenario without keeping the whole graph.
func runHunt(t *testing.T, name, what string) {
	cfg := findScenario(name)
	eng := newEngine(cfg, true, true)
	if what == "terminal0" {
		eng.huntTerminal0 = true
	} else {
		for i, n := range efNames {
			if n == what {
				eng.huntEdge = 1 << i
			}
		}
		if eng.huntEdge == 0 {
			t.Fatalf("unknown hunt target %q", what)
		}
	}
	r := runSearch(cfg, true, rootsFor(eng), eng, false)
	tag := name + "/hunt:" + what
	fmt.Printf("MON %s stopped_early=%t states_discovered=%d edges_generated=%d depth_reached=%d time=%.2fs peak_rss=%.0fMB alarm_edges_so_far=%d\n",
		tag, !r.finished, r.states, r.edges, r.maxDepth, r.elapsed.Seconds(), rssMB(), r.ec(efAlarm))
	switch {
	case r.huntHitEdge >= 0:
		p := r.pathToEdge(r.huntHitEdge)
		fmt.Printf("MON %s shortest example (%d events): %s\n", tag, len(p), shortPath(p))
		printPath(tag, p, map[int]string{len(p) - 1: what})
		fmt.Printf("MON %s   history: %s\n", tag, p[len(p)-1].s.c.mon.Key())
	case r.huntHitState >= 0:
		p := r.pathToState(r.huntHitState)
		fmt.Printf("MON %s shortest example (%d events): %s\n", tag, len(p), shortPath(p))
		printPath(tag, p, nil)
	default:
		fmt.Printf("MON %s NOT FOUND: the search ran to completion without a hit\n", tag)
	}
}

// runScenario returns the number of alarm edges.
func runScenario(t *testing.T, name string) int {
	cfg := findScenario(name)
	full := !cfg.lean || os.Getenv("MON_FULL") == "1"
	protoOnly := os.Getenv("MON_PROTO_ONLY") == "1"
	fmt.Printf("MON %s scenario: init=%v prefix_timers=%v any_time_timers=%v s2_guard=%t dup=%d drop=%d isolate_s3=%t from_S0_terminal=%t lean=%t\n",
		name, cfg.init, cfg.prefix, cfg.anyTime, cfg.s2bGuard, cfg.dup, cfg.drop, cfg.isolate3, cfg.fromS0, !full)
	var rp *result
	if !cfg.lean || protoOnly {
		eng := newEngine(cfg, false, false)
		rp = runSearch(cfg, false, rootsFor(eng), eng, false)
		report(rp)
	}
	if protoOnly {
		return 0
	}
	eng := newEngine(cfg, true, full)
	roots := rootsFor(eng)
	if cfg.fromS0 {
		fmt.Printf("MON %s/with-history starts from %d root(s): the S0 terminal state with each distinct history\n", name, len(roots))
	}
	rh := runSearch(cfg, true, roots, eng, false)
	report(rh)
	if rp != nil {
		ok := rp.states == rh.protoStates && rp.edges == rh.protoEdges
		fmt.Printf("MON %s projection cross-check against the separate protocol-only search: states %d vs %d, edges %d vs %d: %t\n",
			name, rh.protoStates, rp.states, rh.protoEdges, rp.edges, ok)
		if !ok {
			t.Errorf("%s: projection of the with-history graph differs from the protocol-only graph", name)
		}
	}
	reportMonitor(rh)
	if full {
		reportWitnesses(rh)
		if cfg.isolate3 {
			reportProgress(rh)
		}
	}
	fmt.Printf("MON %s process peak_rss=%.0fMB\n", name, rssMB())
	return rh.ec(efAlarm)
}

// MON_MODE=clean (default): the scenarios in MON_SCENARIOS on whatever
// server.go the overlay provides; any alarm fails the test.
// MON_MODE=k1: S0 only, an alarm is REQUIRED (calibration on the K1 mutant).
func TestMonitorSearch(t *testing.T) {
	mode := os.Getenv("MON_MODE")
	if mode == "" {
		mode = "clean"
	}
	fmt.Printf("MON mode=%s monitor_quorum=%d\n", mode, paxosmon.New(monNames).Quorum())
	if mode == "k1" {
		cfg := findScenario("S0")
		eng := newEngine(cfg, true, true)
		r := runSearch(cfg, true, rootsFor(eng), eng, false)
		report(r)
		reportMonitor(r)
		if len(r.alarmEdges) == 0 {
			fmt.Printf("MON K1 RESULT: NO ALARM FIRED on the mutant\n")
			t.Fatalf("K1: the monitor did not fire on the mutant")
		}
		first := r.pathToEdge(r.alarmEdges[0])
		fmt.Printf("MON K1 RESULT: alarm fired at event %d: %s\n", len(first), strings.Join(r.alarmProps[r.alarmEdges[0]], ","))
		for _, l := range fixtureLines(first) {
			fmt.Printf("MON_FIXTURE %s\n", l)
		}
		// Every alarm edge at that same (minimal) depth, and whether the path
		// predicted in the experiment plan is one of them.
		const planned = "timer s1; prepare s1->s1; promise s1->s1 #0/2; accept-request s1->s1; accept-response s1->s1 #0/2"
		found, n := false, 0
		for _, e := range r.alarmEdges {
			if int(r.depth[r.eSrc[e]])+1 != len(first) {
				continue
			}
			n++
			p := r.pathToEdge(e)
			fmt.Printf("MON K1   %s => %s votes=%s\n", shortPath(p), strings.Join(r.alarmProps[e], ","), p[len(p)-1].s.c.mon.VotesString())
			if shortPath(p) == planned {
				found = true
				for _, l := range fixtureLines(p) {
					fmt.Printf("MON_FIXTURE_PLANNED %s\n", l)
				}
			}
		}
		fmt.Printf("MON K1 alarm edges at event %d: %d\n", len(first), n)
		fmt.Printf("MON K1 planned path (%s) is among the minimal alarms: %t\n", planned, found)
		return
	}
	if h := os.Getenv("MON_HUNT"); h != "" {
		// MON_HUNT=<scenario>:<edge predicate name | terminal0>
		parts := strings.SplitN(h, ":", 2)
		runHunt(t, parts[0], parts[1])
		return
	}
	alarms := 0
	for _, name := range envList("MON_SCENARIOS", "S3,S3d,S1c,S0,S3r") {
		alarms += runScenario(t, name)
	}
	if alarms != 0 {
		t.Errorf("alarm edges on unmodified code: %d", alarms)
	}
}
