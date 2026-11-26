package paxos

import (
	"coms4113/hw5/pkg/base"
	"fmt"
	"os"
	"sort"
	"strings"
	"testing"
	"time"
)

// Throwaway pilot 4: exact network, per-kind event budgets.
type p4cfg struct {
	name     string
	init     [3]interface{}
	starts   [3]int
	dup      int
	drop     int
	isolate3 bool
	fromS0   bool // start from the S0 terminal state
}

type p4s struct {
	st     *base.State
	starts [3]int
	dup    int
	drop   int
}

func p4key(x *p4s) string {
	var b strings.Builder
	for _, a := range pilotPeers {
		b.WriteString(nodeKey(x.st.GetNode(a).(*Server)) + ";")
	}
	ms := make([]string, 0, len(x.st.Network))
	for _, m := range x.st.Network {
		ms = append(ms, msgKey(m))
	}
	sort.Strings(ms)
	b.WriteString(strings.Join(ms, ","))
	fmt.Fprintf(&b, "#%v%d%d", x.starts, x.dup, x.drop)
	return b.String()
}

func p4succ(c p4cfg, x *p4s) []*p4s {
	var out []*p4s
	for i, m := range x.st.Network {
		remote := m.From() != m.To()
		if c.isolate3 && remote && (m.From() == "s3" || m.To() == "s3") {
			continue
		}
		for _, ns := range x.st.HandleMessage(i, true) {
			out = append(out, &p4s{ns, x.starts, x.dup, x.drop})
		}
		if remote && x.dup < c.dup {
			for _, ns := range x.st.HandleMessage(i, false) {
				out = append(out, &p4s{ns, x.starts, x.dup + 1, x.drop})
			}
		}
		if remote && x.drop < c.drop {
			ns := x.st.Inherit(base.DropOffEvent(m))
			ns.DeleteMessage(i)
			out = append(out, &p4s{ns, x.starts, x.dup, x.drop + 1})
		}
	}
	for idx, a := range pilotPeers {
		n := x.st.GetNode(a).(*Server)
		if n.proposer.InitialValue == nil || x.starts[idx] >= c.starts[idx] {
			continue
		}
		for _, ns := range x.st.TriggerNodeTimer(a, n) {
			st := x.starts
			st[idx]++
			out = append(out, &p4s{ns, st, x.dup, x.drop})
		}
	}
	return out
}

func p4run(c p4cfg, capStates int, limit time.Duration) (states, edges, maxDepth, terminals, termLearned2 int, status string, term *p4s) {
	s := base.NewState(0, false, false)
	for i, a := range pilotPeers {
		s.AddNode(a, NewServer(pilotPeers, i, c.init[i]), nil)
	}
	root := &p4s{st: s}
	if c.fromS0 {
		_, _, _, _, _, _, t := p4run(p4cfg{init: c.init, starts: [3]int{1, 0, 0}}, capStates, limit)
		root = &p4s{st: t.st}
	}
	type item struct {
		x *p4s
		d int
	}
	seen := map[string]bool{p4key(root): true}
	queue := []item{{root, 0}}
	start := time.Now()
	status = "closed"
	for len(queue) > 0 {
		it := queue[0]
		queue = queue[1:]
		if it.d > maxDepth {
			maxDepth = it.d
		}
		succ := p4succ(c, it.x)
		if len(succ) == 0 {
			terminals++
			term = it.x
			learned := 0
			for _, a := range pilotPeers {
				if it.x.st.GetNode(a).(*Server).agreedValue != nil {
					learned++
				}
			}
			if learned >= 2 {
				termLearned2++
			}
		}
		for _, n := range succ {
			edges++
			if k := p4key(n); !seen[k] {
				seen[k] = true
				queue = append(queue, item{n, it.d + 1})
			}
		}
		if len(seen) > capStates || time.Since(start) > limit {
			status = "CAPPED"
			break
		}
	}
	return len(seen), edges, maxDepth, terminals, termLearned2, status, term
}

func TestPilotBudgets(t *testing.T) {
	v1, v2 := interface{}("v1"), interface{}("v2")
	cfgs := []p4cfg{
		{name: "S0", init: [3]interface{}{v1, nil, nil}, starts: [3]int{1, 0, 0}},
		{name: "S1a dup1+drop1", init: [3]interface{}{v1, nil, nil}, starts: [3]int{1, 0, 0}, dup: 1, drop: 1},
		{name: "S1a dup1 only", init: [3]interface{}{v1, nil, nil}, starts: [3]int{1, 0, 0}, dup: 1},
		{name: "S1a drop1 only", init: [3]interface{}{v1, nil, nil}, starts: [3]int{1, 0, 0}, drop: 1},
		{name: "S1c post-decision timer", init: [3]interface{}{v1, nil, nil}, starts: [3]int{1, 0, 0}, fromS0: true},
		{name: "S3 isolate s3", init: [3]interface{}{v1, nil, nil}, starts: [3]int{1, 0, 0}, isolate3: true},
		{name: "S3 isolate s3 + drop1", init: [3]interface{}{v1, nil, nil}, starts: [3]int{1, 0, 0}, isolate3: true, drop: 1},
		{name: "S3 isolate s3 + retry1", init: [3]interface{}{v1, nil, nil}, starts: [3]int{2, 0, 0}, isolate3: true},
		{name: "S1b retry1", init: [3]interface{}{v1, nil, nil}, starts: [3]int{2, 0, 0}},
		{name: "S2 two proposers", init: [3]interface{}{v1, v2, nil}, starts: [3]int{1, 1, 0}},
		{name: "S1 full (3 starts,dup1,drop1)", init: [3]interface{}{v1, nil, nil}, starts: [3]int{3, 0, 0}, dup: 1, drop: 1},
	}
	only := os.Getenv("PILOT_ONLY")
	for _, c := range cfgs {
		if only != "" && !strings.Contains(c.name, only) {
			continue
		}
		start := time.Now()
		st, ed, md, tm, tl, status, _ := p4run(c, 3000000, 150*time.Second)
		fmt.Printf("PILOT4 %-32s states=%d edges=%d max_depth=%d terminals=%d terminals_with_2_learned=%d status=%s time=%s\n",
			c.name, st, ed, md, tm, tl, status, time.Since(start).Round(time.Millisecond))
	}
}
