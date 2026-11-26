// Experiment R02/R04 comparator. Standard library only; run with
//
//	go run verify/equiv/compare/main.go [-label L] [-show N] <go export> <c output>
//
// Both files hold the same records (REC / STATE / EVENT / successors / END).
// For every record:
//   - the C file must repeat the Go STATE and EVENT lines exactly,
//   - the C status must be PAXOS_OK,
//   - primary criterion: the SET of successors is equal, checked as two
//     inclusions (Go successor missing in C, C successor missing in Go),
//   - secondary: the ORDERED successor lists are equal; also reported are
//     multiset equality and the nil-slice flag.
//
// A successor is the SUCC line plus its ordered outbox (OUT and MSG lines).
//
// exit: 0 no mismatch, 1 at least one mismatching record, 2 bad input.
package main

import (
	"bufio"
	"flag"
	"fmt"
	"os"
	"strings"
)

type successor struct {
	node   string   // SUCC line
	outbox []string // MSG lines, in order
}

func (s successor) text() string {
	return s.node + "\n" + fmt.Sprintf("OUT %d\n", len(s.outbox)) + strings.Join(s.outbox, "\n")
}

type record struct {
	id, state, event, status, header string
	succ                             []successor
}

func fail(format string, args ...interface{}) {
	fmt.Fprintf(os.Stderr, "compare: "+format+"\n", args...)
	os.Exit(2)
}

func load(path string, wantStatus bool) (peers string, records []record) {
	f, err := os.Open(path)
	if err != nil {
		fail("%v", err)
	}
	defer f.Close()
	sc := bufio.NewScanner(f)
	sc.Buffer(make([]byte, 1<<20), 1<<20)
	n := 0
	next := func() (string, bool) {
		if !sc.Scan() {
			return "", false
		}
		n++
		return sc.Text(), true
	}
	need := func(prefix string) string {
		line, ok := next()
		if !ok || !strings.HasPrefix(line, prefix) {
			fail("%s line %d: expected %q, got %q", path, n, prefix, line)
		}
		return line
	}
	need("EQUIV_FORMAT 1")
	peers = need("PEERS ")
	for {
		line, ok := next()
		if !ok {
			break
		}
		if !strings.HasPrefix(line, "REC ") {
			fail("%s line %d: expected REC, got %q", path, n, line)
		}
		r := record{id: line}
		r.state = need("STATE ")
		r.event = need("EVENT ")
		if wantStatus {
			r.status = strings.TrimPrefix(need("STATUS "), "STATUS ")
		}
		r.header = need("SUCCESSORS ")
		var count int
		var isNil bool
		if _, err := fmt.Sscanf(r.header, "SUCCESSORS %d nil=%t", &count, &isNil); err != nil {
			fail("%s line %d: bad SUCCESSORS line %q", path, n, r.header)
		}
		for i := 0; i < count; i++ {
			s := successor{node: need("SUCC ")}
			var k int
			out := need("OUT ")
			if _, err := fmt.Sscanf(out, "OUT %d", &k); err != nil {
				fail("%s line %d: bad OUT line %q", path, n, out)
			}
			for j := 0; j < k; j++ {
				s.outbox = append(s.outbox, need("MSG "))
			}
			r.succ = append(r.succ, s)
		}
		if line := need("END"); line != "END" {
			fail("%s line %d: expected END, got %q", path, n, line)
		}
		records = append(records, r)
	}
	if err := sc.Err(); err != nil {
		fail("%s: %v", path, err)
	}
	return peers, records
}

func counts(list []successor) map[string]int {
	m := map[string]int{}
	for _, s := range list {
		m[s.text()]++
	}
	return m
}

func dump(side string, r record) {
	fmt.Printf("  %s %s\n", side, r.header)
	for i, s := range r.succ {
		fmt.Printf("  %s [%d] %s\n", side, i, s.node)
		fmt.Printf("  %s [%d] OUT %d\n", side, i, len(s.outbox))
		for _, m := range s.outbox {
			fmt.Printf("  %s [%d]   %s\n", side, i, m)
		}
	}
}

func main() {
	label := flag.String("label", "C", "name of the C variant, for the report")
	show := flag.Int("show", 3, "number of mismatching records to print in full")
	flag.Parse()
	if flag.NArg() != 2 {
		fail("usage: compare [-label L] [-show N] <go export> <c output>")
	}
	goPeers, goRecs := load(flag.Arg(0), false)
	cPeers, cRecs := load(flag.Arg(1), true)
	if goPeers != cPeers {
		fail("PEERS lines differ: %q vs %q", goPeers, cPeers)
	}
	if len(goRecs) != len(cRecs) {
		fail("record counts differ: go=%d c=%d", len(goRecs), len(cRecs))
	}

	var inputEqual, statusOK, setEqual, orderedEqual, multisetEqual, nilEqual, mismatches int
	var goOnly, cOnly int              // successors (distinct texts) present on one side only
	var recGoOnly, recCOnly int        // records with at least one such successor
	var countDiffers, nodeDiffers int  // classification of mismatching records
	var outboxOnly, statusMismatch int // classification of mismatching records
	var goTwo, cTwo, goSucc, cSucc int // totals
	var firstIDs []string
	shown := 0

	for i := range goRecs {
		g, c := goRecs[i], cRecs[i]
		if g.id != c.id {
			fail("record %d: ids differ: %q vs %q", i, g.id, c.id)
		}
		if g.state == c.state && g.event == c.event {
			inputEqual++
		}
		if c.status == "PAXOS_OK" {
			statusOK++
		}
		goSucc += len(g.succ)
		cSucc += len(c.succ)
		if len(g.succ) == 2 {
			goTwo++
		}
		if len(c.succ) == 2 {
			cTwo++
		}

		gm, cm := counts(g.succ), counts(c.succ)
		missingInC, missingInGo := 0, 0
		for k := range gm {
			if cm[k] == 0 {
				missingInC++
			}
		}
		for k := range cm {
			if gm[k] == 0 {
				missingInGo++
			}
		}
		isSetEqual := missingInC == 0 && missingInGo == 0
		isMultiset := isSetEqual && len(gm) == len(cm)
		if isMultiset {
			for k, v := range gm {
				if cm[k] != v {
					isMultiset = false
				}
			}
		}
		isOrdered := len(g.succ) == len(c.succ)
		nodesOrdered := isOrdered
		if isOrdered {
			for j := range g.succ {
				if g.succ[j].text() != c.succ[j].text() {
					isOrdered = false
				}
				if g.succ[j].node != c.succ[j].node {
					nodesOrdered = false
				}
			}
		}
		if isSetEqual {
			setEqual++
		}
		if isMultiset {
			multisetEqual++
		}
		if isOrdered {
			orderedEqual++
		}
		if g.header[strings.Index(g.header, "nil="):] == c.header[strings.Index(c.header, "nil="):] {
			nilEqual++
		}
		goOnly += missingInC
		cOnly += missingInGo
		if missingInC > 0 {
			recGoOnly++
		}
		if missingInGo > 0 {
			recCOnly++
		}

		if isSetEqual && c.status == "PAXOS_OK" {
			continue
		}
		mismatches++
		switch {
		case c.status != "PAXOS_OK":
			statusMismatch++
		case len(g.succ) != len(c.succ):
			countDiffers++
		case nodesOrdered:
			outboxOnly++
		default:
			nodeDiffers++
		}
		if len(firstIDs) < 10 {
			firstIDs = append(firstIDs, strings.TrimPrefix(g.id, "REC "))
		}
		if shown < *show {
			shown++
			fmt.Printf("MISMATCH %d of %s (%s): go_successors=%d c_successors=%d c_status=%s go_only=%d c_only=%d\n",
				shown, *label, g.id, len(g.succ), len(c.succ), c.status, missingInC, missingInGo)
			fmt.Printf("  %s\n  %s\n", g.state, g.event)
			dump("GO", g)
			dump("C ", c)
		}
	}

	n := len(goRecs)
	fmt.Printf("COMPARE label=%s records=%d input_lines_equal=%d c_status_ok=%d set_equal=%d ordered_equal=%d multiset_equal=%d nil_flag_equal=%d mismatching_records=%d\n",
		*label, n, inputEqual, statusOK, setEqual, orderedEqual, multisetEqual, nilEqual, mismatches)
	fmt.Printf("COMPARE_DIRECTIONS label=%s go_successors_missing_in_c=%d (in %d records) c_successors_missing_in_go=%d (in %d records)\n",
		*label, goOnly, recGoOnly, cOnly, recCOnly)
	fmt.Printf("COMPARE_TOTALS label=%s go_successors=%d c_successors=%d go_two_successor_records=%d c_two_successor_records=%d\n",
		*label, goSucc, cSucc, goTwo, cTwo)
	fmt.Printf("COMPARE_MISMATCH_KINDS label=%s status_not_ok=%d successor_count_differs=%d same_count_node_state_differs=%d same_count_same_node_states_outbox_differs=%d first_ids=%s\n",
		*label, statusMismatch, countDiffers, nodeDiffers, outboxOnly, strings.Join(firstIDs, ","))

	if inputEqual != n {
		fail("%d records do not repeat the Go STATE/EVENT lines", n-inputEqual)
	}
	if mismatches != 0 {
		os.Exit(1)
	}
}
