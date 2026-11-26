package paxos

// Synthetic unit tests for the monitor itself. They feed hand-written
// observations (no Paxos handler is called) and check that every property CAN
// fire and that legal sequences stay silent. They use only the exported API of
// package paxosmon. The file lives in package paxos only because `go test`
// cannot run tests of a package whose directory exists solely in the overlay.
// Injected as zz_monitor_selftest_test.go.

import (
	"coms4113/hw5/pkg/base"
	pm "coms4113/hw5/pkg/paxosmon"
	"fmt"
	"strings"
	"testing"
)

var stMembers = []string{"s1", "s2", "s3"}

func stView(addr string, np, na int, va, agreed, initial pm.Value) pm.NodeView {
	return pm.NodeView{Addr: addr, Np: np, Na: na, Va: va, Agreed: agreed, Initial: initial}
}

// timer at `node` that emits prepare requests (activates `initial`, opens session sid).
func stStart(node string, initial pm.Value, sid, n int) pm.Obs {
	v := stView(node, 0, 0, nil, nil, initial)
	return pm.Obs{Timer: true, Node: node, Before: v, After: v,
		Emitted: []pm.Msg{{Kind: pm.Prepare, From: node, To: node, Session: sid, N: n}}}
}

// proposer `node` (initial value `initial`) receives an Ok promise from `from`
// carrying (na, va) and emits nothing.
func stPromise(node string, initial pm.Value, from string, sid, na int, va pm.Value) pm.Obs {
	view := stView(node, 0, 0, nil, nil, initial)
	return pm.Obs{Node: node, Delivered: &pm.Msg{Kind: pm.Promise, From: from, To: node, Session: sid, Ok: true, Na: na, Va: va},
		Before: view, After: view}
}

// proposer `node` receives an Ok promise (na=0) from itself and emits AcceptRequest(n,v).
func stSendAccept(node string, initial pm.Value, sid, n int, v pm.Value) pm.Obs {
	o := stPromise(node, initial, node, sid, 0, nil)
	o.Emitted = []pm.Msg{{Kind: pm.AcceptReq, From: node, To: node, Session: sid, N: n, V: v}}
	return o
}

// acceptor `node` (promised np before) handles AcceptRequest(n,v) from `from` and answers ok.
func stVoteNp(node, from string, np, sid, n int, v pm.Value) pm.Obs {
	return pm.Obs{Node: node, Delivered: &pm.Msg{Kind: pm.AcceptReq, From: from, To: node, Session: sid, N: n, V: v},
		Before: stView(node, np, 0, nil, nil, nil), After: stView(node, n, n, v, nil, nil),
		Emitted: []pm.Msg{{Kind: pm.AcceptResp, From: node, To: from, Session: sid, Ok: true}}}
}

func stVote(node, from string, sid, n int, v pm.Value) pm.Obs {
	return stVoteNp(node, from, 0, sid, n, v)
}

// node handles DecideRequest(v) and its agreedValue goes from `before` to `after`.
func stLearn(node string, before, after pm.Value) pm.Obs {
	return pm.Obs{Node: node, Delivered: &pm.Msg{Kind: pm.Decide, From: "s1", To: node, Session: 1, V: after},
		Before: stView(node, 0, 0, nil, before, nil), After: stView(node, 0, 0, after, after, nil)}
}

// proposer emits DecideRequest(v) on an accept response.
func stDecide(node string, sid int, v pm.Value) pm.Obs {
	view := stView(node, 0, 0, nil, nil, nil)
	return pm.Obs{Node: node, Delivered: &pm.Msg{Kind: pm.AcceptResp, From: node, To: node, Session: sid, Ok: true},
		Before: view, After: view, Emitted: []pm.Msg{{Kind: pm.Decide, From: node, To: node, Session: sid, V: v}}}
}

func stRun(obs []pm.Obs) (m *pm.Monitor, last []pm.Alarm, all []string) {
	m = pm.New(stMembers)
	for _, o := range obs {
		m, last = m.Step(o)
		for _, a := range last {
			all = append(all, a.Prop)
		}
	}
	return
}

func TestMonitorSelf(t *testing.T) {
	a1 := stStart("s1", "a", 1, 1)
	b2 := stStart("s2", "b", 1, 2)
	cases := []struct {
		name string
		obs  []pm.Obs
		want string // property expected on the LAST step; "" = no alarm anywhere
	}{
		// ---- legal sequences: must stay silent ----
		{"clean round", []pm.Obs{a1, stSendAccept("s1", "a", 1, 1, "a"), stVote("s1", "s1", 1, 1, "a"),
			stVote("s2", "s1", 1, 1, "a"), stDecide("s1", 1, "a"), stLearn("s3", nil, "a"), stLearn("s3", "a", "a")}, ""},
		{"learn without own vote is legal", []pm.Obs{a1, stSendAccept("s1", "a", 1, 1, "a"),
			stVote("s1", "s1", 1, 1, "a"), stVote("s2", "s1", 1, 1, "a"), stLearn("s3", nil, "a")}, ""},
		{"rejected AcceptRequest that leaves a matching state is legal (stale request)", []pm.Obs{a1,
			stVote("s2", "s1", 1, 1, "a"),
			{Node: "s2", Delivered: &pm.Msg{Kind: pm.AcceptReq, From: "s1", To: "s2", Session: 1, N: 1, V: "a"},
				Before: stView("s2", 2, 1, "a", nil, nil), After: stView("s2", 2, 1, "a", nil, nil),
				Emitted: []pm.Msg{{Kind: pm.AcceptResp, From: "s2", To: "s1", Session: 1, Ok: false}}}}, ""},
		{"H3 adoption of the highest accepted value is legal", []pm.Obs{a1, b2,
			stPromise("s2", "b", "s1", 1, 1, "a"), stPromise("s2", "b", "s3", 1, 0, nil),
			stSendAccept("s2", "b", 1, 2, "a")}, ""},
		{"H3 own value when all promises are empty is legal", []pm.Obs{b2,
			stPromise("s2", "b", "s1", 1, 0, nil), stSendAccept("s2", "b", 1, 2, "b")}, ""},
		{"H3 promise log restarts with a new session", []pm.Obs{a1, stStart("s2", "b", 1, 2), stPromise("s2", "b", "s1", 1, 1, "a"),
			stStart("s2", "b", 2, 3), stSendAccept("s2", "b", 2, 3, "b")}, ""},
		{"H1 accept at exactly the promised ballot is legal", []pm.Obs{a1, stVoteNp("s2", "s1", 1, 1, 1, "a")}, ""},
		// ---- safety properties: must fire ----
		{"Q2a", []pm.Obs{a1, b2, stVote("s1", "s1", 1, 1, "a"), stVote("s2", "s1", 1, 1, "a"),
			stVote("s2", "s2", 1, 2, "b"), stVote("s3", "s2", 1, 2, "b")}, "Q2a"},
		{"Q2b", []pm.Obs{a1, b2, stVote("s1", "s1", 1, 1, "a"), stVote("s2", "s1", 1, 1, "a"),
			stLearn("s1", nil, "a"), stLearn("s2", nil, "b")}, "Q2b"},
		{"Q3 voted value never activated", []pm.Obs{stVote("s1", "s1", 1, 1, "a")}, "Q3"},
		{"Q3 nil vote", []pm.Obs{a1, stVote("s1", "s1", 1, 1, nil)}, "Q3"},
		{"Q4", []pm.Obs{a1, b2, stVote("s1", "s1", 1, 1, "a"), stVote("s2", "s1", 1, 1, "a"),
			stLearn("s3", nil, "a"), stLearn("s3", "a", "b")}, "Q4"},
		{"Q5a one vote is not a majority", []pm.Obs{a1, stVote("s1", "s1", 1, 1, "a"), stLearn("s3", nil, "a")}, "Q5a"},
		{"Q5a equal v_a is not a vote", []pm.Obs{a1, stVote("s1", "s1", 1, 1, "a"),
			{Node: "s2", Delivered: &pm.Msg{Kind: pm.Decide, From: "s1", To: "s2", V: "a"},
				Before: stView("s2", 0, 0, nil, nil, nil), After: stView("s2", 0, 0, "a", nil, nil)},
			stLearn("s3", nil, "a")}, "Q5a"},
		{"Q5b one vote", []pm.Obs{a1, stSendAccept("s1", "a", 1, 1, "a"), stVote("s1", "s1", 1, 1, "a"), stDecide("s1", 1, "a")}, "Q5b"},
		{"Q5b majority at another ballot", []pm.Obs{a1, stSendAccept("s1", "a", 1, 1, "a"),
			stVote("s1", "s1", 1, 1, "a"), stVote("s2", "s1", 1, 1, "a"),
			stStart("s1", "a", 2, 2), stSendAccept("s1", "a", 2, 2, "a"), stDecide("s1", 2, "a")}, "Q5b"},
		{"Q5b no accept request on record", []pm.Obs{a1, stDecide("s1", 1, "a")}, "Q5b"},
		{"accept-evidence-mismatch: Ok without the state", []pm.Obs{a1,
			{Node: "s2", Delivered: &pm.Msg{Kind: pm.AcceptReq, From: "s1", To: "s2", Session: 1, N: 1, V: "a"},
				Before: stView("s2", 0, 0, nil, nil, nil), After: stView("s2", 1, 0, nil, nil, nil),
				Emitted: []pm.Msg{{Kind: pm.AcceptResp, From: "s2", To: "s1", Session: 1, Ok: true}}}}, "accept-evidence-mismatch"},
		// ---- diagnostics: must fire ----
		{"H1 n_p decreases", []pm.Obs{a1,
			{Node: "s2", Delivered: &pm.Msg{Kind: pm.Prepare, From: "s1", To: "s2", Session: 1, N: 1},
				Before: stView("s2", 3, 0, nil, nil, nil), After: stView("s2", 1, 0, nil, nil, nil)}}, "H1"},
		{"H1 Ok to an AcceptRequest below the promise", []pm.Obs{a1, stVoteNp("s2", "s1", 2, 1, 1, "a")}, "H1"},
		{"H2", []pm.Obs{a1, stStart("s2", "b", 1, 1), stSendAccept("s1", "a", 1, 1, "a"), stSendAccept("s2", "b", 1, 1, "b")}, "H2"},
		{"H3 ignores an accepted value", []pm.Obs{a1, b2, stPromise("s2", "b", "s1", 1, 1, "a"),
			stSendAccept("s2", "b", 1, 2, "b")}, "H3"},
		{"H3 takes the lower of two accepted values", []pm.Obs{a1, b2, stStart("s3", "c", 1, 3),
			stPromise("s3", "c", "s1", 1, 1, "a"), stPromise("s3", "c", "s2", 1, 2, "b"),
			stSendAccept("s3", "c", 1, 3, "a")}, "H3"},
		{"H3 invents a value", []pm.Obs{a1, stPromise("s1", "a", "s2", 1, 0, nil), stSendAccept("s1", "a", 1, 1, "z")}, "H3"},
		{"H3 accept request for a session that is not the latest", []pm.Obs{a1, stStart("s1", "a", 2, 2),
			stSendAccept("s1", "a", 1, 1, "a")}, "H3"},
	}
	silent, firing := 0, 0
	for _, c := range cases {
		m, last, all := stRun(c.obs)
		if c.want == "" {
			silent++
			if len(all) != 0 {
				t.Errorf("%s: unexpected alarms %v", c.name, all)
			}
			continue
		}
		firing++
		found := false
		for _, a := range last {
			if a.Prop == c.want {
				found = true
			}
		}
		if !found {
			t.Errorf("%s: wanted %s on the last step, got %v (history %s)", c.name, c.want, last, m.Key())
		}
		if len(all) != len(last) {
			t.Errorf("%s: alarm before the last step: %v", c.name, all)
		}
	}
	// A DecideRequest must never add a vote; a rejected AcceptRequest must not either.
	m, _, _ := stRun([]pm.Obs{a1, stLearn("s2", nil, "a")})
	if m.HasVoted("s2") {
		t.Errorf("a DecideRequest added a vote")
	}
	m, _, _ = stRun(cases[2].obs)
	if m.VotesString() != `{(s2,1,"a")}` {
		t.Errorf("stale AcceptRequest changed the votes: %s", m.VotesString())
	}
	// An Ok answer records the vote even when the state evidence is missing.
	m, _, _ = stRun(cases[17].obs)
	if !m.HasVote("s2", 1, "a") {
		t.Errorf("Ok answer did not record a vote (case %q)", cases[17].name)
	}
	if pm.New(stMembers).Quorum() != 2 {
		t.Errorf("quorum of 3 members must be 2")
	}
	fmt.Printf("MON SELFTEST synthetic cases=%d (must-stay-silent=%d must-fire=%d) failed=%t\n", len(cases), silent, firing, t.Failed())
}

// The stale-AcceptRequest sequence on the REAL acceptor handler: s2 votes for
// (1,v1), then promises ballot 2, then receives AcceptRequest(1,v1) a second
// time. The handler answers Ok=false and leaves (n_a,v_a)=(1,v1) untouched.
// Under the first version of the vote rule this raised
// accept-evidence-mismatch; under the corrected rule it MUST NOT alarm and
// must not add a vote.
func TestMonitorStaleAcceptRequest(t *testing.T) {
	acc := NewServer(monPeers, 1, nil)
	m := pm.New(stMembers)
	m, _ = m.Step(stStart("s1", "v1", 1, 1))
	total := 0
	deliver := func(msg base.Message) string {
		before := monView(acc)
		next := acc.MessageHandler(msg)[0].(*Server)
		d := monMsg(msg)
		o := pm.Obs{Node: "s2", Delivered: &d, Before: before, After: monView(next)}
		for _, e := range next.HandlerResponse() {
			o.Emitted = append(o.Emitted, monMsg(e))
		}
		var al []pm.Alarm
		m, al = m.Step(o)
		acc = next
		ps := []string{}
		for _, a := range al {
			ps = append(ps, a.Prop)
		}
		total += len(al)
		return fmt.Sprintf("%s -> emitted %v, alarms [%s]", d, o.Emitted, strings.Join(ps, ","))
	}
	accept := func() base.Message {
		return &AcceptRequest{CoreMessage: base.MakeCoreMessage("s1", "s2"), N: 1, V: "v1", SessionId: 1}
	}
	fmt.Printf("MON STALE step 1: %s\n", deliver(accept()))
	fmt.Printf("MON STALE step 2: %s\n", deliver(&ProposeRequest{CoreMessage: base.MakeCoreMessage("s3", "s2"), N: 2, SessionId: 1}))
	fmt.Printf("MON STALE step 3: %s\n", deliver(accept()))
	fmt.Printf("MON STALE votes afterwards: %s alarms_total=%d\n", m.VotesString(), total)
	if total != 0 || m.VotesString() != `{(s2,1,"v1")}` {
		t.Errorf("stale AcceptRequest: alarms=%d votes=%s", total, m.VotesString())
	}
}
