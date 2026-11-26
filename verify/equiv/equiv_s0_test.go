package paxos

// Experiments R01 and R02 (Go side). Injected into package paxos with
// `go test -overlay`; go_original/ itself is never modified.
//
// The test explores scenario S0 exhaustively with the real framework
// (base.State) and the real handlers, and writes every DISTINCT local
// transition (node state, event) -> ordered successors to $EQUIV_OUT.
//
// The canonical encodings below are written by hand, field by field. They do
// not use Server.Equals, Server.Hash, Message.Equals or Message.Hash.

import (
	"bufio"
	"coms4113/hw5/pkg/base"
	"fmt"
	"os"
	"reflect"
	"sort"
	"strings"
	"testing"
)

var eqPeers = []base.Address{"s1", "s2", "s3"}

// eqToken refuses text that would break the space-separated line format.
func eqToken(s string) string {
	for _, r := range s {
		if r <= ' ' || r == 0x7f {
			panic(fmt.Sprintf("equiv: text %q is not token-safe", s))
		}
	}
	return s
}

// eqValue tags the dynamic type so that nil, "" and "nil" stay distinct.
// Same tags as traceValue in tests/go_oracle_test.go.
func eqValue(value interface{}) string {
	switch v := value.(type) {
	case nil:
		return "nil"
	case string:
		return "s:" + eqToken(v)
	case base.Address:
		return "a:" + eqToken(string(v))
	case int:
		return fmt.Sprintf("i:%d", v)
	case bool:
		return fmt.Sprintf("b:%t", v)
	default:
		panic(fmt.Sprintf("equiv: unsupported value type %T", v))
	}
}

// eqNode is the canonical node state: every field of ServerAttribute except
// peers, which is fixed (checked here) and written once in the file header.
func eqNode(n *Server) string {
	if len(n.peers) != len(eqPeers) {
		panic("equiv: unexpected peer count")
	}
	for i := range eqPeers {
		if n.peers[i] != eqPeers[i] {
			panic("equiv: unexpected peers")
		}
	}
	p := n.proposer
	switch p.Phase {
	case "", Propose, Accept, Decide:
	default:
		panic(fmt.Sprintf("equiv: unexpected phase %q", p.Phase))
	}
	var bits strings.Builder
	for _, seen := range p.Responses {
		if seen {
			bits.WriteByte('1')
		} else {
			bits.WriteByte('0')
		}
	}
	return fmt.Sprintf("me=%d np=%d na=%d va=%s agreed=%s n=%d phase=%s max=%d value=%s success=%d responses=%d bits=%s session=%d initial=%s timer=%t",
		n.me, n.n_p, n.n_a, eqValue(n.v_a), eqValue(n.agreedValue),
		p.N, p.Phase, p.N_a_max, eqValue(p.V), p.SuccessCount, p.ResponseCount,
		bits.String(), p.SessionId, eqValue(p.InitialValue), n.timeout != nil)
}

// eqMsg is the canonical message: kind, from, to, session id, all payload
// fields (including N_p of both response kinds).
func eqMsg(msg base.Message) string {
	from, to := eqToken(string(msg.From())), eqToken(string(msg.To()))
	switch m := msg.(type) {
	case *ProposeRequest:
		return fmt.Sprintf("PRQ %s %s %d %d", from, to, m.SessionId, m.N)
	case *ProposeResponse:
		return fmt.Sprintf("PRS %s %s %d %t %d %d %s", from, to, m.SessionId, m.Ok, m.N_p, m.N_a, eqValue(m.V_a))
	case *AcceptRequest:
		return fmt.Sprintf("ARQ %s %s %d %d %s", from, to, m.SessionId, m.N, eqValue(m.V))
	case *AcceptResponse:
		return fmt.Sprintf("ARS %s %s %d %t %d", from, to, m.SessionId, m.Ok, m.N_p)
	case *DecideRequest:
		return fmt.Sprintf("DRQ %s %s %d %s", from, to, m.SessionId, eqValue(m.V))
	case *DecideResponse:
		return fmt.Sprintf("DRS %s %s %d %t", from, to, m.SessionId, m.Ok)
	default:
		panic(fmt.Sprintf("equiv: unsupported message type %T", m))
	}
}

func eqSortedMsgs(msgs []base.Message) []string {
	out := make([]string, 0, len(msgs))
	for _, m := range msgs {
		out = append(out, eqMsg(m))
	}
	sort.Strings(out)
	return out
}

// eqGlobalKey: all protocol fields of the three nodes plus the sorted
// multiset of pending messages.
func eqGlobalKey(st *base.State) string {
	var b strings.Builder
	for _, a := range eqPeers {
		b.WriteString(eqNode(st.GetNode(a).(*Server)))
		b.WriteByte('\n')
	}
	b.WriteString(strings.Join(eqSortedMsgs(st.Network), "\n"))
	return b.String()
}

type eqRecord struct {
	state, event, body string
	successors         int
	kind               string
}

type eqExport struct {
	t       *testing.T
	index   map[string]int
	records []eqRecord
	visits  int // (node state, event) pairs seen, before deduplication
}

// record encodes one local transition from a DIRECT handler call. The
// successors' outboxes are read from CoreNode.Response without draining.
func (x *eqExport) record(node *Server, event, kind string, successors []base.Node) []string {
	if len(node.Response) != 0 {
		x.t.Fatalf("handling node has a non-empty outbox: %s", eqNode(node))
	}
	state := eqNode(node)
	var b strings.Builder
	fmt.Fprintf(&b, "SUCCESSORS %d nil=%t\n", len(successors), successors == nil)
	perSuccessor := make([]string, 0, len(successors))
	for _, s := range successors {
		sn := s.(*Server)
		var sb strings.Builder
		fmt.Fprintf(&sb, "SUCC %s\nOUT %d\n", eqNode(sn), len(sn.Response))
		for _, m := range sn.Response {
			fmt.Fprintf(&sb, "MSG %s\n", eqMsg(m))
		}
		perSuccessor = append(perSuccessor, sb.String())
		b.WriteString(sb.String())
	}
	x.visits++
	key := state + "\n" + event
	if i, ok := x.index[key]; ok {
		if x.records[i].body != b.String() {
			x.t.Fatalf("handler is not a function of (state, event):\n%s\n--- first\n%s--- now\n%s", key, x.records[i].body, b.String())
		}
	} else {
		x.index[key] = len(x.records)
		x.records = append(x.records, eqRecord{state, event, b.String(), len(successors), kind})
	}
	return perSuccessor
}

// eqCheckFramework ties the exported local transition to the global step the
// framework actually took: the receiver becomes successor j, the other nodes
// are untouched, and the network is (old - delivered) + outbox j.
func eqCheckFramework(t *testing.T, parent *base.State, receiver base.Address, removed int,
	direct []base.Node, got []*base.State) {
	if len(direct) != len(got) {
		t.Fatalf("framework returned %d states, handler returned %d successors", len(got), len(direct))
	}
	for j, ns := range got {
		dn := direct[j].(*Server)
		for _, a := range eqPeers {
			want := eqNode(parent.GetNode(a).(*Server))
			if a == receiver {
				want = eqNode(dn)
			}
			if have := eqNode(ns.GetNode(a).(*Server)); have != want {
				t.Fatalf("framework node %s mismatch:\n have %s\n want %s", a, have, want)
			}
		}
		if len(ns.GetNode(receiver).(*Server).Response) != 0 {
			t.Fatalf("framework left an undrained outbox on %s", receiver)
		}
		var expect []base.Message
		for i, m := range parent.Network {
			if i != removed {
				expect = append(expect, m)
			}
		}
		expect = append(expect, dn.Response...)
		if a, b := strings.Join(eqSortedMsgs(ns.Network), "\n"), strings.Join(eqSortedMsgs(expect), "\n"); a != b {
			t.Fatalf("framework network mismatch:\n have\n%s\n want\n%s", a, b)
		}
	}
}

func eqKind(event string) string {
	f := strings.Fields(event)
	if f[0] == "TIMER" {
		return "TIMER"
	}
	return f[1]
}

func TestEquivS0Export(t *testing.T) {
	// Guard: the encoders above list the fields by hand. Fail if the structs
	// ever gain a field the encoders do not know about.
	for _, c := range []struct {
		v interface{}
		n int
	}{
		{ServerAttribute{}, 8}, {Proposer{}, 9}, {ProposeRequest{}, 3}, {ProposeResponse{}, 6},
		{AcceptRequest{}, 4}, {AcceptResponse{}, 4}, {DecideRequest{}, 3}, {DecideResponse{}, 3},
		{base.CoreMessage{}, 2}, {TimeoutTimer{}, 0},
	} {
		if got := reflect.TypeOf(c.v).NumField(); got != c.n {
			t.Fatalf("%T has %d fields, encoder expects %d", c.v, got, c.n)
		}
	}

	out := os.Getenv("EQUIV_OUT")
	if out == "" {
		t.Fatal("EQUIV_OUT is not set")
	}
	x := &eqExport{t: t, index: map[string]int{}}

	// S0: [v1, nil, nil], empty network.
	initial := base.NewState(0, false, false)
	initial.AddNode(eqPeers[0], NewServer(eqPeers, 0, "v1"), nil)
	initial.AddNode(eqPeers[1], NewServer(eqPeers, 1, nil), nil)
	initial.AddNode(eqPeers[2], NewServer(eqPeers, 2, nil), nil)
	if len(initial.Network) != 0 {
		t.Fatal("initial network is not empty")
	}

	// Step 1: one timer of s1.
	s1 := initial.GetNode(eqPeers[0]).(*Server)
	directTimer := s1.TriggerTimer()
	x.record(s1, "TIMER", "TIMER", directTimer)
	timerStates := initial.TriggerNodeTimer(eqPeers[0], initial.GetNode(eqPeers[0]))
	if len(timerStates) != 1 {
		t.Fatalf("timer returned %d successors", len(timerStates))
	}
	eqCheckFramework(t, initial, eqPeers[0], -1, directTimer, timerStates)
	first := timerStates[0]

	type item struct {
		st    *base.State
		depth int
	}
	seen := map[string]bool{eqGlobalKey(initial): true, eqGlobalKey(first): true}
	if len(seen) != 2 {
		t.Fatal("timer step did not change the global state")
	}
	queue := []item{{first, 1}}
	edges := 1 // the timer edge
	deliveries, twoSucc, maxDepth, maxPending := 0, 0, 0, 0
	terminal, terminalAllLearned := 0, 0
	succHist := map[int]int{}
	for len(queue) > 0 {
		it := queue[0]
		queue = queue[1:]
		if it.depth > maxDepth {
			maxDepth = it.depth
		}
		if len(it.st.Network) > maxPending {
			maxPending = len(it.st.Network)
		}
		if len(it.st.Network) == 0 {
			terminal++
			all := true
			for _, a := range eqPeers {
				if it.st.GetNode(a).(*Server).agreedValue != "v1" {
					all = false
				}
			}
			if all {
				terminalAllLearned++
			}
		}
		for i := range it.st.Network {
			msg := it.st.Network[i]
			to := msg.To()
			receiver := it.st.GetNode(to).(*Server)
			direct := receiver.MessageHandler(msg)
			x.record(receiver, "MSG "+eqMsg(msg), eqKind("MSG "+eqMsg(msg)), direct)

			succ := it.st.HandleMessage(i, true)
			eqCheckFramework(t, it.st, to, i, direct, succ)
			deliveries++
			succHist[len(succ)]++
			if len(succ) == 2 {
				twoSucc++
			}
			for _, ns := range succ {
				edges++
				if k := eqGlobalKey(ns); !seen[k] {
					seen[k] = true
					queue = append(queue, item{ns, it.depth + 1})
				}
			}
		}
	}

	f, err := os.Create(out)
	if err != nil {
		t.Fatal(err)
	}
	w := bufio.NewWriter(f)
	fmt.Fprintf(w, "EQUIV_FORMAT 1\nPEERS")
	for _, a := range eqPeers {
		fmt.Fprintf(w, " %s", eqToken(string(a)))
	}
	fmt.Fprintf(w, "\n")
	localTwo := 0
	byKind := map[string]int{}
	bySucc := map[int]int{}
	for i, r := range x.records {
		fmt.Fprintf(w, "REC %d\nSTATE %s\nEVENT %s\n%sEND\n", i, r.state, r.event, r.body)
		byKind[r.kind]++
		bySucc[r.successors]++
		if r.successors == 2 {
			localTwo++
		}
	}
	if err := w.Flush(); err != nil {
		t.Fatal(err)
	}
	if err := f.Close(); err != nil {
		t.Fatal(err)
	}

	fmt.Printf("EQUIV_S0 states=%d edges=%d max_depth=%d max_pending=%d terminal=%d terminal_all_learned=%d two_successor_deliveries=%d\n",
		len(seen), edges, maxDepth, maxPending, terminal, terminalAllLearned, twoSucc)
	fmt.Printf("EQUIV_S0_GLOBAL deliveries=%d deliveries_with_0_successors=%d deliveries_with_1_successor=%d deliveries_with_2_successors=%d deliveries_with_more=%d\n",
		deliveries, succHist[0], succHist[1], succHist[2], deliveries-succHist[0]-succHist[1]-succHist[2])
	fmt.Printf("EQUIV_S0_LOCAL visits=%d distinct_transitions=%d with_0_successors=%d with_1_successor=%d with_2_successors=%d\n",
		x.visits, len(x.records), bySucc[0], bySucc[1], localTwo)
	fmt.Printf("EQUIV_S0_LOCAL_BY_EVENT TIMER=%d PRQ=%d PRS=%d ARQ=%d ARS=%d DRQ=%d DRS=%d\n",
		byKind["TIMER"], byKind["PRQ"], byKind["PRS"], byKind["ARQ"], byKind["ARS"], byKind["DRQ"], byKind["DRS"])
}
