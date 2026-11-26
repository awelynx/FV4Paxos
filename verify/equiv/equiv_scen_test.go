package paxos

// Scenario engine for the baseline scenarios of verify/SCENARIOS.md
// (experiments R02 on S1a..S3r, R10 path export, R11 equality export).
// Injected into package paxos with `go test -overlay`, together with
// equiv_s0_test.go, whose canonical encoders (eqNode, eqMsg) it reuses.
//
// Environment:
//   EQUIV_SCENARIO  scenario id (S0, S1a, S1b, S1c, S2a, S2b, S2c, S3, S3d, S3r)
//   EQUIV_OUT       file for the distinct local transitions (streamed)
//   EQUIV_MODE      "full" (default): breadth first, exact keys, every
//                   cross-check on every step.
//                   "lean": depth first, 128-bit hashed visited set, nothing
//                   kept beyond the stack; cross-checks only when a local
//                   transition is seen for the first time.
//   EQUIV_PROGRESS  file rewritten about once per second with the counts so
//                   far (what remains if the run is killed at a cap)
//   EQUIV_PATHS     (full mode) file with one path to every global state
//   EQUIV_EQ        file with all distinct node states and messages and the
//                   Go Equals results on every ordered pair
//
// The network is the real base.State: HandleMessage(i, true) to deliver,
// HandleMessage(i, false) to duplicate, Inherit + DeleteMessage to drop,
// TriggerNodeTimer for timers. Budgets are part of the dedup key.

import (
	"bufio"
	"coms4113/hw5/pkg/base"
	"crypto/sha256"
	"encoding/binary"
	"fmt"
	"os"
	"sort"
	"strconv"
	"strings"
	"syscall"
	"testing"
	"time"
)

type eqScn struct {
	init     [3]interface{}
	timers   [3]uint8 // timer budget per node
	dup      uint8    // duplicate budget (remote messages only)
	drop     uint8    // drop budget (remote messages only)
	isolate3 bool     // no remote message to or from s3 is ever delivered, duplicated or dropped
	fromS0   bool     // root is the unique terminal state of S0, budgets fresh
	forced   bool     // timers fire first, in node order; deliveries only afterwards
	gateS2   bool     // s2 timer only where at least two nodes have n_a == 1 and v_a == "v1"
}

var eqScenarios = map[string]eqScn{
	"S0":  {init: [3]interface{}{"v1", nil, nil}, timers: [3]uint8{1, 0, 0}},
	"S1a": {init: [3]interface{}{"v1", nil, nil}, timers: [3]uint8{1, 0, 0}, dup: 1, drop: 1},
	"S1b": {init: [3]interface{}{"v1", nil, nil}, timers: [3]uint8{2, 0, 0}},
	"S1c": {init: [3]interface{}{"v1", nil, nil}, timers: [3]uint8{1, 0, 0}, fromS0: true},
	"S2a": {init: [3]interface{}{"v1", "v2", nil}, timers: [3]uint8{1, 1, 0}, forced: true},
	"S2b": {init: [3]interface{}{"v1", "v2", nil}, timers: [3]uint8{1, 1, 0}, gateS2: true},
	"S2c": {init: [3]interface{}{"v1", "v2", nil}, timers: [3]uint8{1, 1, 0}},
	"S3":  {init: [3]interface{}{"v1", nil, nil}, timers: [3]uint8{1, 0, 0}, isolate3: true},
	"S3d": {init: [3]interface{}{"v1", nil, nil}, timers: [3]uint8{1, 0, 0}, isolate3: true, drop: 1},
	"S3r": {init: [3]interface{}{"v1", nil, nil}, timers: [3]uint8{2, 0, 0}, isolate3: true},
}

// ---- fast encoders (checked against eqNode / eqMsg, see internNode) -------

func eqAppendValue(b []byte, value interface{}) []byte {
	switch v := value.(type) {
	case nil:
		return append(b, "nil"...)
	case string:
		return append(append(b, "s:"...), v...)
	case base.Address:
		return append(append(b, "a:"...), v...)
	case int:
		return strconv.AppendInt(append(b, "i:"...), int64(v), 10)
	case bool:
		return strconv.AppendBool(append(b, "b:"...), v)
	default:
		panic(fmt.Sprintf("equiv: unsupported value type %T", v))
	}
}

func eqAppendNode(b []byte, n *Server) []byte {
	p := &n.proposer
	b = strconv.AppendInt(append(b, "me="...), int64(n.me), 10)
	b = strconv.AppendInt(append(b, " np="...), int64(n.n_p), 10)
	b = strconv.AppendInt(append(b, " na="...), int64(n.n_a), 10)
	b = eqAppendValue(append(b, " va="...), n.v_a)
	b = eqAppendValue(append(b, " agreed="...), n.agreedValue)
	b = strconv.AppendInt(append(b, " n="...), int64(p.N), 10)
	b = append(append(b, " phase="...), p.Phase...)
	b = strconv.AppendInt(append(b, " max="...), int64(p.N_a_max), 10)
	b = eqAppendValue(append(b, " value="...), p.V)
	b = strconv.AppendInt(append(b, " success="...), int64(p.SuccessCount), 10)
	b = strconv.AppendInt(append(b, " responses="...), int64(p.ResponseCount), 10)
	b = append(b, " bits="...)
	for _, seen := range p.Responses {
		if seen {
			b = append(b, '1')
		} else {
			b = append(b, '0')
		}
	}
	b = strconv.AppendInt(append(b, " session="...), int64(p.SessionId), 10)
	b = eqAppendValue(append(b, " initial="...), p.InitialValue)
	return strconv.AppendBool(append(b, " timer="...), n.timeout != nil)
}

func eqAppendMsg(b []byte, msg base.Message) []byte {
	head := func(kind string, session int) {
		b = append(append(b, kind...), ' ')
		b = append(append(b, msg.From()...), ' ')
		b = append(append(b, msg.To()...), ' ')
		b = strconv.AppendInt(b, int64(session), 10)
	}
	num := func(v int) { b = strconv.AppendInt(append(b, ' '), int64(v), 10) }
	flag := func(v bool) { b = strconv.AppendBool(append(b, ' '), v) }
	val := func(v interface{}) { b = eqAppendValue(append(b, ' '), v) }
	switch m := msg.(type) {
	case *ProposeRequest:
		head("PRQ", m.SessionId)
		num(m.N)
	case *ProposeResponse:
		head("PRS", m.SessionId)
		flag(m.Ok)
		num(m.N_p)
		num(m.N_a)
		val(m.V_a)
	case *AcceptRequest:
		head("ARQ", m.SessionId)
		num(m.N)
		val(m.V)
	case *AcceptResponse:
		head("ARS", m.SessionId)
		flag(m.Ok)
		num(m.N_p)
	case *DecideRequest:
		head("DRQ", m.SessionId)
		val(m.V)
	case *DecideResponse:
		head("DRS", m.SessionId)
		flag(m.Ok)
	default:
		panic(fmt.Sprintf("equiv: unsupported message type %T", m))
	}
	return b
}

// ---- engine ----------------------------------------------------------------

type eqG struct {
	st    *base.State
	nid   [3]uint32 // interned canonical node states
	mids  []uint32  // interned canonical messages, in Network order
	used  [5]uint8  // timers fired per node, duplicates, drops
	depth int32
	index int32 // discovery index (full mode)
}

type eqEvent struct {
	kind byte // 'D' deliver, 'U' duplicate, 'X' drop, 'T' timer
	i    int  // message index, or node index for 'T'
}

type eqEngine struct {
	t    *testing.T
	scn  eqScn
	full bool

	nodeID    map[string]uint32
	nodeCanon []string
	nodeRep   []*Server
	msgID     map[string]uint32
	msgCanon  []string
	msgRep    []base.Message

	local  map[uint64]int32 // (node id, event id) -> record number
	bodies []string
	out    *os.File

	seenExact map[string]struct{}   // full mode: exact compact key
	seenText  map[string]struct{}   // full mode: textual canonical key, cross-check
	seenHash  map[[16]byte]struct{} // lean mode

	queue   []*eqG
	all     []*eqG   // full mode: every state, by index
	parent  []int32  // full mode
	step    []string // full mode
	buf     []byte
	kbuf    []byte
	sortBuf []uint32

	states, edges, expanded                  int
	deliveries, duplicates, drops, timerEvts int
	handlerCalls, twoSuccCalls               int
	maxDepth, maxPending, terminal           int
	lastTerminal                             *eqG
	byKind                                   map[string]int
	bySucc                                   map[int]int
	start                                    time.Time
	progress                                 string
	lastProgress                             time.Time
}

func eqPeerIndex(a base.Address) int {
	for i, p := range eqPeers {
		if p == a {
			return i
		}
	}
	panic("equiv: unknown address " + string(a))
}

func (e *eqEngine) internNode(n *Server) uint32 {
	e.buf = eqAppendNode(e.buf[:0], n)
	id, ok := e.nodeID[string(e.buf)]
	if e.full || !ok {
		if slow := eqNode(n); slow != string(e.buf) {
			e.t.Fatalf("fast node encoder disagrees:\n fast %s\n slow %s", e.buf, slow)
		}
	}
	if !ok {
		id = uint32(len(e.nodeCanon))
		s := string(e.buf)
		e.nodeID[s] = id
		e.nodeCanon = append(e.nodeCanon, s)
		e.nodeRep = append(e.nodeRep, n)
	}
	return id
}

func (e *eqEngine) internMsg(m base.Message) uint32 {
	e.buf = eqAppendMsg(e.buf[:0], m)
	id, ok := e.msgID[string(e.buf)]
	if e.full || !ok {
		if slow := eqMsg(m); slow != string(e.buf) {
			e.t.Fatalf("fast message encoder disagrees:\n fast %s\n slow %s", e.buf, slow)
		}
	}
	if !ok {
		id = uint32(len(e.msgCanon))
		s := string(e.buf)
		e.msgID[s] = id
		e.msgCanon = append(e.msgCanon, s)
		e.msgRep = append(e.msgRep, m)
	}
	return id
}

// events lists what the scenario allows in x, in the order of the pilots:
// per message deliver, duplicate, drop; then timers.
func (e *eqEngine) events(x *eqG) []eqEvent {
	c := &e.scn
	var out []eqEvent
	forcedPending := -1
	if c.forced {
		for i := range eqPeers {
			if x.used[i] < c.timers[i] {
				forcedPending = i
				break
			}
		}
	}
	if forcedPending >= 0 {
		return []eqEvent{{'T', forcedPending}}
	}
	for i, m := range x.st.Network {
		remote := m.From() != m.To()
		if c.isolate3 && remote && (m.From() == eqPeers[2] || m.To() == eqPeers[2]) {
			continue
		}
		out = append(out, eqEvent{'D', i})
		if remote && x.used[3] < c.dup {
			out = append(out, eqEvent{'U', i})
		}
		if remote && x.used[4] < c.drop {
			out = append(out, eqEvent{'X', i})
		}
	}
	for i, a := range eqPeers {
		n := x.st.GetNode(a).(*Server)
		if n.proposer.InitialValue == nil || x.used[i] >= c.timers[i] {
			continue
		}
		if c.gateS2 && i == 1 {
			accepted := 0
			for _, b := range eqPeers {
				o := x.st.GetNode(b).(*Server)
				if o.n_a == 1 && o.v_a == "v1" {
					accepted++
				}
			}
			if accepted < 2 {
				continue
			}
		}
		out = append(out, eqEvent{'T', i})
	}
	return out
}

func eqBody(successors []base.Node) string {
	var b strings.Builder
	fmt.Fprintf(&b, "SUCCESSORS %d nil=%t\n", len(successors), successors == nil)
	for _, s := range successors {
		sn := s.(*Server)
		fmt.Fprintf(&b, "SUCC %s\nOUT %d\n", eqNode(sn), len(sn.Response))
		for _, m := range sn.Response {
			fmt.Fprintf(&b, "MSG %s\n", eqMsg(m))
		}
	}
	return b.String()
}

// localTransition records (node state, event) -> successors from a direct
// handler call the first time the pair is seen. In full mode the direct call
// is repeated on every visit and must reproduce the recorded text. It returns
// the direct result, or nil when no direct call was made.
func (e *eqEngine) localTransition(node *Server, nid uint32, msg base.Message, mid uint32) []base.Node {
	key := uint64(nid) << 32
	if msg != nil {
		key |= uint64(mid) + 1
	}
	rec, known := e.local[key]
	if known && !e.full {
		return nil
	}
	if len(node.Response) != 0 {
		e.t.Fatalf("handling node has a non-empty outbox: %s", eqNode(node))
	}
	var direct []base.Node
	event, kind := "TIMER", "TIMER"
	if msg == nil {
		direct = node.TriggerTimer()
	} else {
		direct = node.MessageHandler(msg)
		event = "MSG " + eqMsg(msg)
		kind = eqKind(event)
	}
	body := eqBody(direct)
	if known {
		if e.bodies[rec] != body {
			e.t.Fatalf("handler is not a function of (state, event):\n%s\n%s\n--- first\n%s--- now\n%s",
				eqNode(node), event, e.bodies[rec], body)
		}
		return direct
	}
	rec = int32(len(e.bodies))
	e.local[key] = rec
	e.bodies = append(e.bodies, body)
	e.byKind[kind]++
	e.bySucc[len(direct)]++
	if e.out != nil {
		// One write per record, so a killed run leaves only whole records.
		if _, err := e.out.WriteString(fmt.Sprintf("REC %d\nSTATE %s\nEVENT %s\n%sEND\n", rec, eqNode(node), event, body)); err != nil {
			e.t.Fatal(err)
		}
	}
	return direct
}

// push registers a successor state. changed is the index of the node the
// framework replaced, or -1.
func (e *eqEngine) push(x *eqG, ns *base.State, changed int, used [5]uint8, step string) {
	e.edges++
	ns.Prev = nil // no parent chain: nothing is retained beyond the frontier
	g := &eqG{st: ns, nid: x.nid, used: used, depth: x.depth + 1}
	if changed >= 0 {
		g.nid[changed] = e.internNode(ns.GetNode(eqPeers[changed]).(*Server))
	}
	g.mids = make([]uint32, len(ns.Network))
	for i, m := range ns.Network {
		g.mids[i] = e.internMsg(m)
	}
	e.enqueue(x, g, step)
}

func (e *eqEngine) enqueue(x *eqG, g *eqG, step string) {
	// Compact key: node ids, budgets used, sorted message ids.
	k := e.kbuf[:0]
	for _, id := range g.nid {
		k = binary.LittleEndian.AppendUint32(k, id)
	}
	k = append(k, g.used[:]...)
	e.sortBuf = append(e.sortBuf[:0], g.mids...)
	sort.Slice(e.sortBuf, func(i, j int) bool { return e.sortBuf[i] < e.sortBuf[j] })
	for _, id := range e.sortBuf {
		k = binary.LittleEndian.AppendUint32(k, id)
	}
	e.kbuf = k
	if e.full {
		_, seen := e.seenExact[string(k)]
		text := eqGlobalKey(g.st) + fmt.Sprintf("\n#%v", g.used)
		if _, seenText := e.seenText[text]; seenText != seen {
			e.t.Fatalf("compact key and textual key disagree on\n%s", text)
		}
		if seen {
			return
		}
		e.seenExact[string(k)] = struct{}{}
		e.seenText[text] = struct{}{}
		g.index = int32(len(e.all))
		e.all = append(e.all, g)
		if x == nil {
			e.parent = append(e.parent, -1)
		} else {
			e.parent = append(e.parent, x.index)
		}
		e.step = append(e.step, step)
	} else {
		sum := sha256.Sum256(k)
		var h [16]byte
		copy(h[:], sum[:16])
		if _, seen := e.seenHash[h]; seen {
			return
		}
		e.seenHash[h] = struct{}{}
	}
	e.states++
	e.queue = append(e.queue, g)
}

func eqMaxRSSMB() float64 {
	var ru syscall.Rusage
	if err := syscall.Getrusage(syscall.RUSAGE_SELF, &ru); err != nil {
		return -1
	}
	return float64(ru.Maxrss) / (1 << 20) // bytes on darwin
}

func (e *eqEngine) summary(name string, finished bool) string {
	mode, depth := "full", strconv.Itoa(e.maxDepth)
	if !e.full {
		mode, depth = "lean", "n/a"
	}
	two := e.bySucc[2]
	return fmt.Sprintf("EQUIV_SCN name=%s mode=%s finished=%t states=%d edges=%d expanded=%d frontier=%d max_depth=%s max_pending=%d terminal=%d "+
		"deliveries=%d duplicates=%d drops=%d timer_events=%d two_successor_handler_events=%d "+
		"distinct_local=%d local_two_successors=%d local_TIMER=%d local_PRQ=%d local_PRS=%d local_ARQ=%d local_ARS=%d local_DRQ=%d "+
		"node_states=%d messages=%d seconds=%.1f maxrss_mb=%.0f",
		name, mode, finished, e.states, e.edges, e.expanded, len(e.queue), depth, e.maxPending, e.terminal,
		e.deliveries, e.duplicates, e.drops, e.timerEvts, e.twoSuccCalls,
		len(e.bodies), two, e.byKind["TIMER"], e.byKind["PRQ"], e.byKind["PRS"], e.byKind["ARQ"], e.byKind["ARS"], e.byKind["DRQ"],
		len(e.nodeCanon), len(e.msgCanon), time.Since(e.start).Seconds(), eqMaxRSSMB())
}

func eqNewEngine(t *testing.T, scn eqScn, full bool, out *os.File) *eqEngine {
	return &eqEngine{t: t, scn: scn, full: full, out: out,
		nodeID: map[string]uint32{}, msgID: map[string]uint32{}, local: map[uint64]int32{},
		seenExact: map[string]struct{}{}, seenText: map[string]struct{}{}, seenHash: map[[16]byte]struct{}{},
		byKind: map[string]int{}, bySucc: map[int]int{}}
}

func (e *eqEngine) run(name string, root *base.State) {
	e.start = time.Now()
	e.lastProgress = e.start
	g := &eqG{st: root}
	for i, a := range eqPeers {
		g.nid[i] = e.internNode(root.GetNode(a).(*Server))
	}
	g.mids = make([]uint32, len(root.Network))
	for i, m := range root.Network {
		g.mids[i] = e.internMsg(m)
	}
	e.enqueue(nil, g, "")

	for len(e.queue) > 0 {
		var x *eqG
		if e.full { // breadth first
			x = e.queue[0]
			e.queue[0] = nil
			e.queue = e.queue[1:]
		} else { // depth first: the stack stays small
			x = e.queue[len(e.queue)-1]
			e.queue[len(e.queue)-1] = nil
			e.queue = e.queue[:len(e.queue)-1]
		}
		e.expanded++
		if int(x.depth) > e.maxDepth {
			e.maxDepth = int(x.depth)
		}
		if len(x.st.Network) > e.maxPending {
			e.maxPending = len(x.st.Network)
		}
		evs := e.events(x)
		if len(evs) == 0 {
			e.terminal++
			e.lastTerminal = x
		}
		for _, ev := range evs {
			used := x.used
			switch ev.kind {
			case 'D', 'U':
				msg := x.st.Network[ev.i]
				to := eqPeerIndex(msg.To())
				receiver := x.st.GetNode(msg.To()).(*Server)
				direct := e.localTransition(receiver, x.nid[to], msg, x.mids[ev.i])
				succ := x.st.HandleMessage(ev.i, ev.kind == 'D')
				removed := -1
				if ev.kind == 'D' {
					e.deliveries++
					removed = ev.i
				} else {
					e.duplicates++
					used[3]++
				}
				if direct != nil {
					eqCheckFramework(e.t, x.st, msg.To(), removed, direct, succ)
				}
				e.handlerCalls++
				if len(succ) == 2 {
					e.twoSuccCalls++
				}
				for j, ns := range succ {
					step := ""
					if e.full {
						step = fmt.Sprintf("%c %d %d %s", ev.kind, ev.i, j, e.msgCanon[x.mids[ev.i]])
					}
					e.push(x, ns, to, used, step)
				}
			case 'X':
				msg := x.st.Network[ev.i]
				ns := x.st.Inherit(base.DropOffEvent(msg))
				ns.DeleteMessage(ev.i)
				e.drops++
				used[4]++
				step := ""
				if e.full {
					step = fmt.Sprintf("X %d %s", ev.i, e.msgCanon[x.mids[ev.i]])
				}
				e.push(x, ns, -1, used, step)
			case 'T':
				a := eqPeers[ev.i]
				node := x.st.GetNode(a).(*Server)
				direct := e.localTransition(node, x.nid[ev.i], nil, 0)
				succ := x.st.TriggerNodeTimer(a, node)
				if direct != nil {
					eqCheckFramework(e.t, x.st, a, -1, direct, succ)
				}
				e.timerEvts++
				e.handlerCalls++
				used[ev.i]++
				for j, ns := range succ {
					e.push(x, ns, ev.i, used, fmt.Sprintf("T %d %d", ev.i, j))
				}
			}
		}
		if e.progress != "" && e.expanded%2048 == 0 && time.Since(e.lastProgress) > time.Second {
			e.lastProgress = time.Now()
			_ = os.WriteFile(e.progress, []byte(e.summary(name, false)+"\n"), 0o644)
		}
	}
}

func eqRoot(scn eqScn) *base.State {
	s := base.NewState(0, false, false)
	for i, a := range eqPeers {
		s.AddNode(a, NewServer(eqPeers, i, scn.init[i]), nil)
	}
	return s
}

// writePaths (full mode): one breadth-first path to every global state, the
// expected state at its end, and the handler events enabled there.
func (e *eqEngine) writePaths(path string) {
	f, err := os.Create(path)
	if err != nil {
		e.t.Fatal(err)
	}
	w := bufio.NewWriterSize(f, 1<<20)
	fmt.Fprintf(w, "EQUIV_PATHS 1\nPEERS")
	for _, a := range eqPeers {
		fmt.Fprintf(w, " %s", a)
	}
	fmt.Fprintf(w, "\nINIT")
	for _, v := range e.scn.init {
		fmt.Fprintf(w, " %s", eqValue(v))
	}
	fmt.Fprintf(w, "\n")
	steps := 0
	for idx, g := range e.all {
		var rev []string
		for p := int32(idx); e.parent[p] >= 0; p = e.parent[p] {
			rev = append(rev, e.step[p])
		}
		fmt.Fprintf(w, "PATH %d %d\n", idx, len(rev))
		steps += len(rev)
		for i := len(rev) - 1; i >= 0; i-- {
			fmt.Fprintf(w, "%s\n", rev[i])
		}
		for _, a := range eqPeers {
			fmt.Fprintf(w, "NODE %s\n", eqNode(g.st.GetNode(a).(*Server)))
		}
		fmt.Fprintf(w, "NET %d\n", len(g.st.Network))
		for _, m := range g.st.Network {
			fmt.Fprintf(w, "%s\n", eqMsg(m))
		}
		var enabled []string
		for _, ev := range e.events(g) {
			switch ev.kind {
			case 'D': // a duplicate of the same message is the same handler input
				enabled = append(enabled, fmt.Sprintf("M %d", ev.i))
			case 'T':
				enabled = append(enabled, fmt.Sprintf("T %d", ev.i))
			}
		}
		fmt.Fprintf(w, "ENABLED %d\n", len(enabled))
		for _, s := range enabled {
			fmt.Fprintf(w, "%s\n", s)
		}
		fmt.Fprintf(w, "END\n")
	}
	if err := w.Flush(); err != nil {
		e.t.Fatal(err)
	}
	if err := f.Close(); err != nil {
		e.t.Fatal(err)
	}
	fmt.Printf("EQUIV_PATHS paths=%d steps=%d\n", len(e.all), steps)
}

// writeEq: every distinct node state and message seen, and the results of the
// Go Equals methods on every ordered pair (row i, column j = i.Equals(j)).
func (e *eqEngine) writeEq(path string) {
	f, err := os.Create(path)
	if err != nil {
		e.t.Fatal(err)
	}
	w := bufio.NewWriterSize(f, 1<<20)
	fmt.Fprintf(w, "EQUIV_EQ 1\nPEERS")
	for _, a := range eqPeers {
		fmt.Fprintf(w, " %s", a)
	}
	fmt.Fprintf(w, "\nNODES %d\n", len(e.nodeCanon))
	for _, s := range e.nodeCanon {
		fmt.Fprintf(w, "%s\n", s)
	}
	row := make([]byte, 0, len(e.nodeCanon)+1)
	nodeEqual := 0
	for _, a := range e.nodeRep {
		row = row[:0]
		for _, b := range e.nodeRep {
			if a.Equals(b) {
				row = append(row, '1')
				nodeEqual++
			} else {
				row = append(row, '0')
			}
		}
		w.Write(append(row, '\n'))
	}
	fmt.Fprintf(w, "MSGS %d\n", len(e.msgCanon))
	for _, s := range e.msgCanon {
		fmt.Fprintf(w, "%s\n", s)
	}
	msgEqual := 0
	for _, a := range e.msgRep {
		row = row[:0]
		for _, b := range e.msgRep {
			if a.Equals(b) {
				row = append(row, '1')
				msgEqual++
			} else {
				row = append(row, '0')
			}
		}
		w.Write(append(row, '\n'))
	}
	fmt.Fprintf(w, "END\n")
	if err := w.Flush(); err != nil {
		e.t.Fatal(err)
	}
	if err := f.Close(); err != nil {
		e.t.Fatal(err)
	}
	fmt.Printf("EQUIV_EQ_GO nodes=%d node_pairs=%d node_pairs_equal=%d messages=%d message_pairs=%d message_pairs_equal=%d\n",
		len(e.nodeRep), len(e.nodeRep)*len(e.nodeRep), nodeEqual, len(e.msgRep), len(e.msgRep)*len(e.msgRep), msgEqual)
}

func TestEquivScenario(t *testing.T) {
	name := os.Getenv("EQUIV_SCENARIO")
	scn, ok := eqScenarios[name]
	if !ok {
		t.Fatalf("EQUIV_SCENARIO=%q is not a known scenario", name)
	}
	full := true
	switch os.Getenv("EQUIV_MODE") {
	case "", "full":
	case "lean":
		full = false
	default:
		t.Fatal("EQUIV_MODE must be full or lean")
	}
	outPath := os.Getenv("EQUIV_OUT")
	if outPath == "" {
		t.Fatal("EQUIV_OUT is not set")
	}

	root := eqRoot(scn)
	if scn.fromS0 {
		// Root = the unique terminal state of S0, found by a silent S0 search.
		pre := eqNewEngine(t, eqScenarios["S0"], true, nil)
		pre.run("S0", eqRoot(eqScenarios["S0"]))
		if pre.terminal != 1 {
			t.Fatalf("S0 has %d terminal states, expected 1", pre.terminal)
		}
		root = pre.lastTerminal.st
		fmt.Printf("EQUIV_SCN_ROOT %s starts from the S0 terminal state (S0: states=%d edges=%d)\n", name, pre.states, pre.edges)
	}

	out, err := os.Create(outPath)
	if err != nil {
		t.Fatal(err)
	}
	header := "EQUIV_FORMAT 1\nPEERS"
	for _, a := range eqPeers {
		header += " " + eqToken(string(a))
	}
	if _, err := out.WriteString(header + "\n"); err != nil {
		t.Fatal(err)
	}
	e := eqNewEngine(t, scn, full, out)
	e.progress = os.Getenv("EQUIV_PROGRESS")
	e.run(name, root)
	if err := out.Close(); err != nil {
		t.Fatal(err)
	}
	line := e.summary(name, true)
	fmt.Println(line)
	if e.progress != "" {
		_ = os.WriteFile(e.progress, []byte(line+"\n"), 0o644)
	}
	if p := os.Getenv("EQUIV_PATHS"); p != "" {
		if !full || scn.fromS0 {
			t.Fatal("EQUIV_PATHS needs full mode and a scenario that starts from NewServer nodes")
		}
		e.writePaths(p)
	}
	if p := os.Getenv("EQUIV_EQ"); p != "" {
		e.writeEq(p)
	}
}
