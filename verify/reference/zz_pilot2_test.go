package paxos

import (
	"coms4113/hw5/pkg/base"
	"fmt"
	"os"
	"sort"
	"strconv"
	"strings"
	"testing"
	"time"
)

// Throwaway pilot 2: exhaustive search over the real Go handlers with a
// monotone set network (any sent message may be delivered any number of
// times, never removed) and a budget on timer firings instead of depth.
type xs struct {
	st     *base.State
	timers int
	votes  map[string]bool // "acceptor|N|V" recorded when an AcceptRequest is taken
	prev   *xs
	ev     string
}

func msgKey(m base.Message) string { return fmt.Sprintf("%T%v", m, m) }

func nodeKey(n *Server) string {
	p := n.proposer
	return fmt.Sprintf("%d|%d|%d|%v|%v|%d|%s|%d|%v|%d|%d|%v|%d|%v", n.me, n.n_p, n.n_a, n.v_a, n.agreedValue,
		p.N, p.Phase, p.N_a_max, p.V, p.SuccessCount, p.ResponseCount, p.Responses, p.SessionId, p.InitialValue)
}

var pilotPeers = []base.Address{"s1", "s2", "s3"}

func (x *xs) key() string {
	var b strings.Builder
	for _, a := range pilotPeers {
		b.WriteString(nodeKey(x.st.GetNode(a).(*Server)))
		b.WriteByte(';')
	}
	ms := make([]string, 0, len(x.st.Network))
	for _, m := range x.st.Network {
		ms = append(ms, msgKey(m))
	}
	sort.Strings(ms)
	b.WriteString(strings.Join(ms, ","))
	vs := make([]string, 0, len(x.votes))
	for v := range x.votes {
		vs = append(vs, v)
	}
	sort.Strings(vs)
	b.WriteString("#" + strings.Join(vs, ",") + "#" + strconv.Itoa(x.timers))
	return b.String()
}

func dedupNetwork(s *base.State) {
	seen := map[string]bool{}
	out := s.Network[:0:0]
	for _, m := range s.Network {
		k := msgKey(m)
		if !seen[k] {
			seen[k] = true
			out = append(out, m)
		}
	}
	s.Network = out
}

func chosenValues(votes map[string]bool) map[string]bool {
	count := map[string]int{}
	for v := range votes {
		parts := strings.SplitN(v, "|", 2)
		count[parts[1]]++
	}
	res := map[string]bool{}
	for nv, c := range count {
		if c >= 2 {
			res[strings.SplitN(nv, "|", 2)[1]] = true
		}
	}
	return res
}

func (x *xs) check() string {
	ch := chosenValues(x.votes)
	if len(ch) > 1 {
		return "chosen-agreement"
	}
	var learned interface{}
	for _, a := range pilotPeers {
		v := x.st.GetNode(a).(*Server).agreedValue
		if v == nil {
			continue
		}
		if learned != nil && learned != v {
			return "learned-agreement"
		}
		learned = v
		if !ch[fmt.Sprint(v)] {
			return "learned-not-chosen"
		}
	}
	byN := map[int]interface{}{}
	for _, m := range x.st.Network {
		if ar, ok := m.(*AcceptRequest); ok {
			if old, seen := byN[ar.N]; seen && old != ar.V {
				return "one-value-per-ballot"
			}
			byN[ar.N] = ar.V
		}
	}
	return ""
}

func TestPilotBudget(t *testing.T) {
	maxR, _ := strconv.Atoi(os.Getenv("PILOT_R"))
	capStates, _ := strconv.Atoi(os.Getenv("PILOT_CAP"))
	for r := 1; r <= maxR; r++ {
		s := base.NewState(0, false, false)
		s.AddNode(pilotPeers[0], NewServer(pilotPeers, 0, "v1"), nil)
		s.AddNode(pilotPeers[1], NewServer(pilotPeers, 1, "v2"), nil)
		s.AddNode(pilotPeers[2], NewServer(pilotPeers, 2, nil), nil)
		init := &xs{st: s, votes: map[string]bool{}}
		seen := map[string]bool{init.key(): true}
		queue := []*xs{init}
		start := time.Now()
		nChosen, nLearned, twoSucc, transitions := 0, 0, 0, 0
		status := "exhausted"
		var bad *xs
		var why string
		for len(queue) > 0 && bad == nil {
			x := queue[0]
			queue = queue[1:]
			if len(chosenValues(x.votes)) > 0 {
				nChosen++
			}
			for _, a := range pilotPeers {
				if x.st.GetNode(a).(*Server).agreedValue != nil {
					nLearned++
					break
				}
			}
			var succ []*xs
			for i, m := range x.st.Network {
				to := m.To()
				old := x.st.GetNode(to).(*Server)
				states := x.st.HandleMessage(i, false)
				if len(states) == 2 {
					twoSucc++
				}
				for _, ns := range states {
					dedupNetwork(ns)
					votes := x.votes
					if ar, ok := m.(*AcceptRequest); ok && ar.N >= old.n_p {
						votes = map[string]bool{}
						for k := range x.votes {
							votes[k] = true
						}
						votes[fmt.Sprintf("%s|%d|%v", to, ar.N, ar.V)] = true
					}
					succ = append(succ, &xs{st: ns, timers: x.timers, votes: votes, prev: x, ev: "deliver " + msgKey(m)})
				}
			}
			if x.timers < r {
				for _, a := range pilotPeers[:2] {
					for _, ns := range x.st.TriggerNodeTimer(a, x.st.GetNode(a)) {
						dedupNetwork(ns)
						succ = append(succ, &xs{st: ns, timers: x.timers + 1, votes: x.votes, prev: x, ev: "timer " + string(a)})
					}
				}
			}
			for _, n := range succ {
				transitions++
				k := n.key()
				if seen[k] {
					continue
				}
				seen[k] = true
				if why = n.check(); why != "" {
					bad = n
					break
				}
				queue = append(queue, n)
			}
			if len(seen) > capStates {
				status = "capped"
				break
			}
		}
		fmt.Printf("PILOT2 timers<=%d states=%d transitions=%d chosen_states=%d learned_states=%d two_successor_steps=%d status=%s violation=%q time=%s\n",
			r, len(seen), transitions, nChosen, nLearned, twoSucc, status, why, time.Since(start).Round(time.Millisecond))
		if bad != nil {
			var path []string
			for p := bad; p.prev != nil; p = p.prev {
				path = append([]string{p.ev}, path...)
			}
			for i, e := range path {
				fmt.Printf("PILOT2   step %d: %s\n", i, e)
			}
			return
		}
		if status == "capped" {
			return
		}
	}
}
