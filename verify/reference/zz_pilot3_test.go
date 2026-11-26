package paxos

import (
	"coms4113/hw5/pkg/base"
	"fmt"
	"sort"
	"strings"
	"testing"
)

// Throwaway pilot 3: the closed "reliable single round" scenario.
// [v1,nil,nil], one s1 timer, then only exact deliveries (each message once).
func TestPilotS0(t *testing.T) {
	s := base.NewState(0, false, false)
	s.AddNode(pilotPeers[0], NewServer(pilotPeers, 0, "v1"), nil)
	s.AddNode(pilotPeers[1], NewServer(pilotPeers, 1, nil), nil)
	s.AddNode(pilotPeers[2], NewServer(pilotPeers, 2, nil), nil)
	first := s.TriggerNodeTimer(pilotPeers[0], s.GetNode(pilotPeers[0]))[0]
	key := func(st *base.State) string {
		var b strings.Builder
		for _, a := range pilotPeers {
			b.WriteString(nodeKey(st.GetNode(a).(*Server)) + ";")
		}
		ms := []string{}
		for _, m := range st.Network {
			ms = append(ms, msgKey(m))
		}
		sort.Strings(ms)
		return b.String() + strings.Join(ms, ",")
	}
	type item struct {
		st    *base.State
		depth int
	}
	seen := map[string]bool{key(first): true}
	queue := []item{{first, 1}}
	edges, twoSucc, maxDepth, terminal, terminalAllLearned, maxQueue := 0, 0, 0, 0, 0, 0
	for len(queue) > 0 {
		it := queue[0]
		queue = queue[1:]
		if it.depth > maxDepth {
			maxDepth = it.depth
		}
		if len(it.st.Network) > maxQueue {
			maxQueue = len(it.st.Network)
		}
		if len(it.st.Network) == 0 {
			terminal++
			all := true
			for _, a := range pilotPeers {
				if it.st.GetNode(a).(*Server).agreedValue != "v1" {
					all = false
				}
			}
			if all {
				terminalAllLearned++
			}
		}
		for i := range it.st.Network {
			succ := it.st.HandleMessage(i, true)
			if len(succ) == 2 {
				twoSucc++
			}
			for _, ns := range succ {
				edges++
				if k := key(ns); !seen[k] {
					seen[k] = true
					queue = append(queue, item{ns, it.depth + 1})
				}
			}
		}
	}
	fmt.Printf("PILOT3 states=%d edges=%d two_successor_steps=%d max_depth=%d max_pending=%d terminal=%d terminal_all_learned=%d\n",
		len(seen)+1, edges+1, twoSucc, maxDepth, maxQueue, terminal, terminalAllLearned)
}
