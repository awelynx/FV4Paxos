// Package paxosmon is an independent safety monitor for single-decree Paxos.
//
// It is injected into the frozen Go module as a SEPARATE package
// (coms4113/hw5/pkg/paxosmon) through `go test -overlay`. Because it is not
// package paxos it cannot read any unexported field of the implementation, and
// it imports nothing but the standard library. Everything it knows arrives in
// an Obs value built at the scheduler boundary:
//
//   - which event happened (timer or delivery) and at which node,
//   - the delivered message,
//   - the handling node's state before and after (NodeView),
//   - the messages the handler emitted.
//
// NodeView deliberately has no field for the proposer's SuccessCount,
// ResponseCount, Responses, Phase or N_a_max, so the monitor cannot use the
// implementation's own bookkeeping. Quorums and the "highest accepted value"
// are recomputed here from the membership list and from the messages the
// monitor saw being delivered.
//
// Two groups of checks:
//
//	safety:      Q2a Q2b Q3 Q4 Q5a Q5b, and accept-evidence-mismatch
//	diagnostics: H1 H2 H3 (implementation contracts, not Paxos safety)
package paxosmon

import (
	"fmt"
	"sort"
	"strings"
)

// Value is a proposal value; nil means "no value".
type Value = interface{}

type Kind int

const (
	Prepare    Kind = iota // ProposeRequest
	Promise                // ProposeResponse
	AcceptReq              // AcceptRequest
	AcceptResp             // AcceptResponse
	Decide                 // DecideRequest
)

// Msg is the monitor's view of one protocol message.
type Msg struct {
	Kind     Kind
	From, To string
	Session  int
	N        int   // Prepare, AcceptReq
	V        Value // AcceptReq, Decide
	Ok       bool  // Promise, AcceptResp
	Np       int   // Promise, AcceptResp
	Na       int   // Promise
	Va       Value // Promise
}

func (m Msg) String() string {
	switch m.Kind {
	case Prepare:
		return fmt.Sprintf("prepare %s->%s (sid=%d N=%d)", m.From, m.To, m.Session, m.N)
	case Promise:
		return fmt.Sprintf("promise %s->%s (sid=%d ok=%t Np=%d Na=%d Va=%v)", m.From, m.To, m.Session, m.Ok, m.Np, m.Na, m.Va)
	case AcceptReq:
		return fmt.Sprintf("accept-request %s->%s (sid=%d N=%d V=%v)", m.From, m.To, m.Session, m.N, m.V)
	case AcceptResp:
		return fmt.Sprintf("accept-response %s->%s (sid=%d ok=%t Np=%d)", m.From, m.To, m.Session, m.Ok, m.Np)
	case Decide:
		return fmt.Sprintf("decide %s->%s (sid=%d V=%v)", m.From, m.To, m.Session, m.V)
	}
	return "unknown-message"
}

// NodeView is the part of a node's state the monitor is allowed to see.
type NodeView struct {
	Addr    string
	Np, Na  int
	Va      Value
	Agreed  Value // agreedValue
	Initial Value // proposer.InitialValue
}

// Obs is one transition as seen at the scheduler boundary.
type Obs struct {
	Timer     bool   // true: timer fired at Node; false: Delivered was handled by Node
	Node      string // the handling node
	Delivered *Msg   // nil for a timer
	Before    NodeView
	After     NodeView
	Emitted   []Msg
}

type Vote struct {
	Acceptor string
	N        int
	V        Value
}

type Sent struct {
	Sender  string
	Session int
	N       int
	V       Value
}

// PromiseRec is one Ok promise with a non-zero n_a that a proposer received in
// its current session.
type PromiseRec struct {
	Proposer string
	From     string
	Na       int
	Va       Value
}

type Alarm struct {
	Prop   string // property id, e.g. "Q5b"
	Detail string
}

func (a Alarm) String() string { return a.Prop + ": " + a.Detail }

// Monitor holds the history. Step never mutates its receiver: it returns the
// receiver itself when the transition adds nothing, and a copy otherwise, so
// one Monitor value can be shared by all successors of a search state.
//
// votes, sent, activated and first are append-only. session/promises are the
// bookkeeping of diagnostic H3 and are scoped to each proposer's latest
// session: when the monitor sees a proposer emit prepare requests with a new
// session id, that proposer's promise log starts again from empty.
type Monitor struct {
	members   []string
	quorum    int
	votes     map[Vote]bool
	sent      map[Sent]bool
	activated map[Value]bool
	first     map[string]Value // first learned value per node; absent = never learned
	agreed    map[string]Value // last observed agreedValue per node (nil = not learned)
	session   map[string]int   // proposer -> session id of its latest observed prepare
	promises  map[PromiseRec]bool

	own uint8 // bit i set: map i is private to this value and may be written

	// caches, valid for the lifetime of this value (maps never change after Step returns)
	key      string
	hasKey   bool
	stAlarms []Alarm
	hasSt    bool
}

const (
	mVotes = 1 << iota
	mSent
	mActivated
	mFirst
	mAgreed
	mSession
	mPromises
	mAll = mVotes | mSent | mActivated | mFirst | mAgreed | mSession | mPromises
)

func New(members []string) *Monitor {
	return &Monitor{
		members:   append([]string(nil), members...),
		quorum:    len(members)/2 + 1, // the monitor's own majority
		votes:     map[Vote]bool{},
		sent:      map[Sent]bool{},
		activated: map[Value]bool{},
		first:     map[string]Value{},
		agreed:    map[string]Value{},
		session:   map[string]int{},
		promises:  map[PromiseRec]bool{},
		own:       mAll,
	}
}

// builder is the copy-on-write view used inside Step.
type builder struct {
	base *Monitor
	n    *Monitor // nil until the first write
}

func (b *builder) cur() *Monitor {
	if b.n != nil {
		return b.n
	}
	return b.base
}

// w returns a writable Monitor in which the maps selected by `which` are private.
func (b *builder) w(which uint8) *Monitor {
	if b.n == nil {
		c := *b.base
		c.own = 0
		c.hasKey, c.key, c.hasSt, c.stAlarms = false, "", false, nil
		b.n = &c
	}
	n := b.n
	need := which &^ n.own
	if need&mVotes != 0 {
		m := make(map[Vote]bool, len(n.votes)+1)
		for k := range n.votes {
			m[k] = true
		}
		n.votes = m
	}
	if need&mSent != 0 {
		m := make(map[Sent]bool, len(n.sent)+1)
		for k := range n.sent {
			m[k] = true
		}
		n.sent = m
	}
	if need&mActivated != 0 {
		m := make(map[Value]bool, len(n.activated)+1)
		for k := range n.activated {
			m[k] = true
		}
		n.activated = m
	}
	if need&mFirst != 0 {
		m := make(map[string]Value, len(n.first)+1)
		for k, v := range n.first {
			m[k] = v
		}
		n.first = m
	}
	if need&mAgreed != 0 {
		m := make(map[string]Value, len(n.agreed)+1)
		for k, v := range n.agreed {
			m[k] = v
		}
		n.agreed = m
	}
	if need&mSession != 0 {
		m := make(map[string]int, len(n.session)+1)
		for k, v := range n.session {
			m[k] = v
		}
		n.session = m
	}
	if need&mPromises != 0 {
		m := make(map[PromiseRec]bool, len(n.promises)+1)
		for k := range n.promises {
			m[k] = true
		}
		n.promises = m
	}
	n.own |= which
	return n
}

func (m *Monitor) Quorum() int { return m.quorum }

func (m *Monitor) isMember(a string) bool {
	for _, x := range m.members {
		if x == a {
			return true
		}
	}
	return false
}

// ChosenAt: at least `quorum` distinct member acceptors hold a vote (N,V).
func (m *Monitor) ChosenAt(n int, v Value) bool {
	c := 0
	for _, a := range m.members {
		if m.votes[Vote{a, n, v}] {
			c++
		}
	}
	return c >= m.quorum
}

// Chosen returns the distinct values V with ChosenAt(N,V) for some N.
func (m *Monitor) Chosen() []Value {
	seen := map[Value]bool{}
	var out []Value
	for vt := range m.votes {
		if !seen[vt.V] && m.ChosenAt(vt.N, vt.V) {
			seen[vt.V] = true
			out = append(out, vt.V)
		}
	}
	sort.Slice(out, func(i, j int) bool { return fmt.Sprintf("%#v", out[i]) < fmt.Sprintf("%#v", out[j]) })
	return out
}

// AnyChosen reports whether some value is chosen.
func (m *Monitor) AnyChosen() bool {
	for vt := range m.votes {
		if m.ChosenAt(vt.N, vt.V) {
			return true
		}
	}
	return false
}

func (m *Monitor) IsChosen(v Value) bool {
	for vt := range m.votes {
		if vt.V == v && m.ChosenAt(vt.N, vt.V) {
			return true
		}
	}
	return false
}

func (m *Monitor) HasVote(acceptor string, n int, v Value) bool { return m.votes[Vote{acceptor, n, v}] }

func (m *Monitor) HasVoted(acceptor string) bool {
	for vt := range m.votes {
		if vt.Acceptor == acceptor {
			return true
		}
	}
	return false
}

// Learned returns the last observed agreedValue of a node (nil = not learned).
func (m *Monitor) Learned(node string) Value { return m.agreed[node] }

// ActivatedCount is the number of distinct activated values.
func (m *Monitor) ActivatedCount() int { return len(m.activated) }

// OtherAcceptAtBallot: some AcceptRequest with ballot n is on record from a
// different (sender, session). This is the non-trivial antecedent of H2.
func (m *Monitor) OtherAcceptAtBallot(sender string, session, n int) bool {
	for s := range m.sent {
		if s.N == n && (s.Sender != sender || s.Session != session) {
			return true
		}
	}
	return false
}

// PromiseNa returns the distinct non-zero n_a values among the Ok promises the
// proposer received in its current session, in increasing order.
func (m *Monitor) PromiseNa(proposer string) []int {
	seen := map[int]bool{}
	var out []int
	for p := range m.promises {
		if p.Proposer == proposer && p.Na != 0 && !seen[p.Na] {
			seen[p.Na] = true
			out = append(out, p.Na)
		}
	}
	sort.Ints(out)
	return out
}

func (m *Monitor) VotesString() string {
	s := make([]string, 0, len(m.votes))
	for v := range m.votes {
		s = append(s, fmt.Sprintf("(%s,%d,%#v)", v.Acceptor, v.N, v.V))
	}
	sort.Strings(s)
	return "{" + strings.Join(s, " ") + "}"
}

func (m *Monitor) SentString() string {
	s := make([]string, 0, len(m.sent))
	for v := range m.sent {
		s = append(s, fmt.Sprintf("(%s,sid=%d,%d,%#v)", v.Sender, v.Session, v.N, v.V))
	}
	sort.Strings(s)
	return "{" + strings.Join(s, " ") + "}"
}

func (m *Monitor) PromisesString() string {
	var s []string
	for _, a := range m.members {
		sid, ok := m.session[a]
		if !ok {
			continue
		}
		var ps []string
		for p := range m.promises {
			if p.Proposer == a {
				ps = append(ps, fmt.Sprintf("(%s,na=%d,va=%#v)", p.From, p.Na, p.Va))
			}
		}
		sort.Strings(ps)
		s = append(s, fmt.Sprintf("%s:sid=%d[%s]", a, sid, strings.Join(ps, " ")))
	}
	return "{" + strings.Join(s, " ") + "}"
}

// Key is a canonical encoding of the whole monitor state, for deduplication.
func (m *Monitor) Key() string {
	if m.hasKey {
		return m.key
	}
	act := make([]string, 0, len(m.activated))
	for v := range m.activated {
		act = append(act, fmt.Sprintf("%#v", v))
	}
	sort.Strings(act)
	var lr []string
	for _, a := range m.members {
		f := "-"
		if v, ok := m.first[a]; ok {
			f = fmt.Sprintf("%#v", v)
		}
		lr = append(lr, fmt.Sprintf("%s:first=%s,now=%#v", a, f, m.agreed[a]))
	}
	m.key = "votes=" + m.VotesString() + ";sent=" + m.SentString() + ";activated={" + strings.Join(act, " ") +
		"};learned={" + strings.Join(lr, " ") + "};promises=" + m.PromisesString()
	m.hasKey = true
	return m.key
}

// stateAlarms evaluates the properties that depend only on the history. They
// are re-reported after every transition; the result is cached per value.
func (m *Monitor) stateAlarms() []Alarm {
	if m.hasSt {
		return m.stAlarms
	}
	var out []Alarm
	raise := func(prop, format string, args ...interface{}) {
		out = append(out, Alarm{prop, fmt.Sprintf(format, args...)})
	}
	ch := m.Chosen()
	if len(ch) > 1 {
		raise("Q2a", "more than one value is chosen: %#v; votes=%s", ch, m.VotesString())
	}
	var lv Value
	for _, a := range m.members {
		v := m.agreed[a]
		if v == nil {
			continue
		}
		if lv != nil && lv != v {
			raise("Q2b", "nodes learned different values: %#v and %#v", lv, v)
		}
		lv = v
	}
	votes := make([]Vote, 0, len(m.votes))
	for vt := range m.votes {
		votes = append(votes, vt)
	}
	sort.Slice(votes, func(i, j int) bool { return fmt.Sprint(votes[i]) < fmt.Sprint(votes[j]) })
	for _, vt := range votes {
		if vt.V == nil || !m.activated[vt.V] {
			raise("Q3", "voted value %#v (acceptor %s, ballot %d) is nil or was never activated", vt.V, vt.Acceptor, vt.N)
		}
	}
	for _, v := range ch {
		if v == nil || !m.activated[v] {
			raise("Q3", "chosen value %#v is nil or was never activated", v)
		}
	}
	for _, a := range m.members {
		if v := m.agreed[a]; v != nil && !m.activated[v] {
			raise("Q3", "value %#v learned by %s was never activated", v, a)
		}
		if v, ok := m.first[a]; ok && (v == nil || !m.activated[v]) {
			raise("Q3", "value %#v first learned by %s is nil or was never activated", v, a)
		}
	}
	byBallot := map[int]Value{}
	has := map[int]bool{}
	keys := make([]Sent, 0, len(m.sent))
	for s := range m.sent {
		keys = append(keys, s)
	}
	sort.Slice(keys, func(i, j int) bool { return fmt.Sprint(keys[i]) < fmt.Sprint(keys[j]) })
	for _, s := range keys {
		if has[s.N] && byBallot[s.N] != s.V {
			raise("H2", "two AcceptRequests with ballot %d carry different values: %#v and %#v", s.N, byBallot[s.N], s.V)
		}
		has[s.N] = true
		byBallot[s.N] = s.V
	}
	m.stAlarms, m.hasSt = out, true
	return out
}

// Step consumes one observation and returns the extended history together with
// every alarm raised by this transition.
func (m *Monitor) Step(o Obs) (*Monitor, []Alarm) {
	b := builder{base: m}
	var alarms []Alarm
	dup := map[string]bool{}
	raise := func(prop, format string, args ...interface{}) {
		a := Alarm{prop, fmt.Sprintf(format, args...)}
		if !dup[a.String()] {
			dup[a.String()] = true
			alarms = append(alarms, a)
		}
	}

	// Sanity of the observation itself (not a protocol property).
	if o.Before.Addr != o.Node || o.After.Addr != o.Node || !m.isMember(o.Node) {
		raise("monitor-input", "views %q/%q do not belong to handling node %q", o.Before.Addr, o.After.Addr, o.Node)
	}
	if o.Timer != (o.Delivered == nil) || (o.Delivered != nil && o.Delivered.To != o.Node) {
		raise("monitor-input", "event shape is inconsistent for node %q", o.Node)
	}
	if m.agreed[o.Node] != o.Before.Agreed {
		raise("monitor-input", "agreedValue of %s changed outside an observed transition: had %#v, now %#v",
			o.Node, m.agreed[o.Node], o.Before.Agreed)
	}

	// H1 (diagnostic), first half: a promise is never taken back.
	if o.After.Np < o.Before.Np {
		raise("H1", "n_p of %s decreased from %d to %d", o.Node, o.Before.Np, o.After.Np)
	}

	// activated: a StartPropose (timer) that really emitted prepare requests.
	// Every emitted prepare also (re)starts the proposer's promise log for H3.
	for _, e := range o.Emitted {
		if e.Kind != Prepare || e.From != o.Node {
			continue
		}
		if o.Timer && o.After.Initial != nil && !b.cur().activated[o.After.Initial] {
			b.w(mActivated).activated[o.After.Initial] = true
		}
		if sid, ok := b.cur().session[e.From]; !ok || sid != e.Session {
			n := b.w(mSession | mPromises)
			n.session[e.From] = e.Session
			for p := range n.promises {
				if p.Proposer == e.From {
					delete(n.promises, p)
				}
			}
		}
	}

	if d := o.Delivered; d != nil {
		switch d.Kind {
		case Promise:
			// H3 bookkeeping: Ok promises delivered to the proposer in its
			// current session that report an accepted ballot (n_a != 0).
			// Promises with n_a == 0 cannot influence H3 and are not kept,
			// which keeps the history small.
			if sid, ok := b.cur().session[o.Node]; ok && sid == d.Session && d.Ok && d.Na != 0 {
				rec := PromiseRec{o.Node, d.From, d.Na, d.Va}
				if !b.cur().promises[rec] {
					b.w(mPromises).promises[rec] = true
				}
			}
		case AcceptReq:
			// votes: only on the edge that handles AcceptRequest(N,V), and only
			// when the acceptor told the proposer Ok=true.
			ok := false
			for _, e := range o.Emitted {
				if e.Kind == AcceptResp && e.From == o.Node && e.To == d.From && e.Session == d.Session && e.Ok {
					ok = true
				}
			}
			if ok {
				vt := Vote{o.Node, d.N, d.V}
				if !b.cur().votes[vt] {
					b.w(mVotes).votes[vt] = true
				}
				if o.After.Na != d.N || o.After.Va != d.V {
					raise("accept-evidence-mismatch", "%s answered Ok to %s but its post-state is (n_a=%d, v_a=%#v)",
						o.Node, d, o.After.Na, o.After.Va)
				}
				// H1 (diagnostic), second half.
				if d.N < o.Before.Np {
					raise("H1", "%s answered Ok to %s although it had promised n_p=%d", o.Node, d, o.Before.Np)
				}
			}
		}
	}

	// H3 (diagnostic) for every emitted AcceptRequest, then sent_accept.
	for _, e := range o.Emitted {
		if e.Kind != AcceptReq {
			continue
		}
		c := b.cur()
		if sid, ok := c.session[e.From]; !ok || sid != e.Session {
			raise("H3", "%s emitted AcceptRequest in session %d but its latest prepare was in session %d (known=%t)",
				e.From, e.Session, sid, ok)
		} else {
			best := 0
			for p := range c.promises {
				if p.Proposer == e.From && p.Na > best {
					best = p.Na
				}
			}
			if best == 0 {
				if e.V != o.Before.Initial {
					raise("H3", "%s emitted AcceptRequest(%d,%#v) sid=%d; no Ok promise carried an accepted value, so its own initial value %#v was expected; promises=%s",
						e.From, e.N, e.V, e.Session, o.Before.Initial, c.PromisesString())
				}
			} else {
				match := false
				for p := range c.promises {
					if p.Proposer == e.From && p.Na == best && p.Va == e.V {
						match = true
					}
				}
				if !match {
					raise("H3", "%s emitted AcceptRequest(%d,%#v) sid=%d but the highest accepted ballot among its Ok promises is %d with another value; promises=%s",
						e.From, e.N, e.V, e.Session, best, c.PromisesString())
				}
			}
		}
		st := Sent{e.From, e.Session, e.N, e.V}
		if !c.sent[st] {
			b.w(mSent).sent[st] = true
		}
	}

	// Q5b broadcast certificate for emitted decides.
	for _, e := range o.Emitted {
		if e.Kind != Decide {
			continue
		}
		c := b.cur()
		ballots := map[int]bool{}
		for s := range c.sent {
			if s.Sender == e.From && s.Session == e.Session {
				ballots[s.N] = true
			}
		}
		if len(ballots) == 0 {
			raise("Q5b", "%s emitted DecideRequest(%#v) sid=%d but sent no AcceptRequest in that session", e.From, e.V, e.Session)
		}
		for bal := range ballots {
			if !c.ChosenAt(bal, e.V) {
				raise("Q5b", "%s emitted DecideRequest(%#v) sid=%d, ballot %d, but chosenAt(%d,%#v) is false; votes=%s",
					e.From, e.V, e.Session, bal, bal, e.V, c.VotesString())
			}
		}
	}

	// Q4 stability and Q5a learning certificate.
	if o.Before.Agreed != nil && o.After.Agreed != o.Before.Agreed {
		raise("Q4", "agreedValue of %s changed from %#v to %#v", o.Node, o.Before.Agreed, o.After.Agreed)
	}
	if f, ok := b.cur().first[o.Node]; ok && o.After.Agreed != f {
		raise("Q4", "agreedValue of %s is %#v but it first learned %#v", o.Node, o.After.Agreed, f)
	}
	if o.Before.Agreed == nil && o.After.Agreed != nil {
		if !b.cur().IsChosen(o.After.Agreed) {
			raise("Q5a", "%s learned %#v but that value is not chosen; votes=%s", o.Node, o.After.Agreed, b.cur().VotesString())
		}
		if _, ok := b.cur().first[o.Node]; !ok {
			b.w(mFirst).first[o.Node] = o.After.Agreed
		}
	}
	if b.cur().agreed[o.Node] != o.After.Agreed {
		b.w(mAgreed).agreed[o.Node] = o.After.Agreed
	}

	// State properties (Q2a, Q2b, Q3, H2), re-evaluated after every transition.
	n := b.cur()
	for _, a := range n.stateAlarms() {
		if !dup[a.String()] {
			dup[a.String()] = true
			alarms = append(alarms, a)
		}
	}
	return n, alarms
}
