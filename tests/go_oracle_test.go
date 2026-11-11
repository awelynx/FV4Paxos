package paxos

import (
	"bufio"
	"coms4113/hw5/pkg/base"
	"fmt"
	"io"
	"os"
	"runtime"
	"strconv"
	"strings"
	"testing"
)

type traceWriter struct{ io.Writer }

func TestPaxosSnapshotLifetime(t *testing.T) {
	peers := []base.Address{"s1", "s2", "s3"}
	server := NewServer(peers, 0, "v1")
	server.StartPropose()
	acceptor := server.MessageHandler(server.Response[0])[0].(*Server)
	proposer := acceptor.MessageHandler(acceptor.Response[0])[0].(*Server)
	snapshot := proposer.Attribute().(ServerAttribute)
	if !snapshot.proposer.Responses[0] || snapshot.proposer.SessionId != 1 {
		t.Fatal("snapshot did not capture the first round reply")
	}
	proposer.StartPropose()
	if proposer.proposer.Responses[0] || proposer.proposer.SessionId != 2 {
		t.Fatal("restart did not reset the live reply bits")
	}
	server, acceptor, proposer = nil, nil, nil
	runtime.GC()
	if !snapshot.proposer.Responses[0] || snapshot.proposer.SessionId != 1 {
		t.Fatal("old snapshot changed after restart and collection")
	}
}

func (w traceWriter) line(format string, args ...interface{}) {
	fmt.Fprintf(w.Writer, "PAXOS_TRACE "+format+"\n", args...)
}

func traceValue(value interface{}) string {
	switch v := value.(type) {
	case nil:
		return "nil"
	case string:
		return "s:" + v
	case base.Address:
		return "a:" + string(v)
	case int:
		return fmt.Sprintf("i:%d", v)
	case bool:
		return fmt.Sprintf("b:%t", v)
	default:
		panic(fmt.Sprintf("unsupported trace value %T", v))
	}
}

func (w traceWriter) server(label string, node *Server) {
	proposer := node.proposer
	hashNode := *node
	hashNode.timeout = nil // Compare the Go format without process-specific pointer addresses.
	var peers, bits strings.Builder
	for _, address := range node.peers {
		peers.WriteByte(',')
		peers.WriteString(string(address))
	}
	for _, seen := range proposer.Responses {
		if seen {
			bits.WriteByte('1')
		} else {
			bits.WriteByte('0')
		}
	}
	w.line("%s me=%d peers=%s np=%d na=%d va=%s agreed=%s n=%d phase=%s max=%d value=%s success=%d responses=%d bits=%s session=%d initial=%s timer=%t hash_without_timer=%016x",
		label, node.me, peers.String(), node.n_p, node.n_a, traceValue(node.v_a),
		traceValue(node.agreedValue), proposer.N, proposer.Phase, proposer.N_a_max,
		traceValue(proposer.V), proposer.SuccessCount, proposer.ResponseCount, bits.String(),
		proposer.SessionId, traceValue(proposer.InitialValue), node.timeout != nil, hashNode.Hash())
}

func (w traceWriter) message(label string, msg base.Message) {
	switch m := msg.(type) {
	case *ProposeRequest:
		w.line("%s PRQ %s %s %d %d hash=%016x", label, m.From(), m.To(), m.SessionId, m.N, m.Hash())
	case *ProposeResponse:
		w.line("%s PRS %s %s %d %t %d %d %s hash=%016x", label, m.From(), m.To(), m.SessionId, m.Ok, m.N_p, m.N_a, traceValue(m.V_a), m.Hash())
	case *AcceptRequest:
		w.line("%s ARQ %s %s %d %d %s hash=%016x", label, m.From(), m.To(), m.SessionId, m.N, traceValue(m.V), m.Hash())
	case *AcceptResponse:
		w.line("%s ARS %s %s %d %t %d hash=%016x", label, m.From(), m.To(), m.SessionId, m.Ok, m.N_p, m.Hash())
	case *DecideRequest:
		w.line("%s DRQ %s %s %d %s hash=%016x", label, m.From(), m.To(), m.SessionId, traceValue(m.V), m.Hash())
	case *DecideResponse:
		w.line("%s DRS %s %s %d %t hash=%016x", label, m.From(), m.To(), m.SessionId, m.Ok, m.Hash())
	default:
		panic(fmt.Sprintf("unsupported trace message %T", m))
	}
}

func (w traceWriter) outbox(messages []base.Message) {
	w.line("OUT %d", len(messages))
	for _, msg := range messages {
		w.message("MESSAGE", msg)
	}
}

func traceFixtureValue(value string) interface{} {
	if value == "-" {
		return nil
	}
	return value
}

type traceOutput struct {
	messages  []base.Message
	delivered []bool
}

// Run this test through go test -overlay so the HW5 package stays untouched.
func TestPaxosTranslationTrace(t *testing.T) {
	w := traceWriter{os.Stdout}
	zero := &Server{}
	disabled := zero.TriggerTimer()
	ignored := zero.MessageHandler(&DecideResponse{})
	w.line("EMPTY disabled=%d/%t ignored=%d/%t",
		len(disabled), disabled == nil, len(ignored), ignored == nil)

	f, err := os.Open(os.Getenv("PAXOS_TRACE_FIXTURE"))
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()

	allPeers := []base.Address{"s1", "s2", "s3", "s4"}
	var nodes []*Server
	var outputs []traceOutput
	scanner := bufio.NewScanner(f)
	for line := 1; scanner.Scan(); line++ {
		fields := strings.Fields(scanner.Text())
		if len(fields) == 0 || strings.HasPrefix(fields[0], "#") {
			continue
		}
		number := func(field int) int {
			n, err := strconv.Atoi(fields[field])
			if err != nil || n < 0 {
				t.Fatalf("fixture line %d: bad index %q", line, fields[field])
			}
			return n
		}
		if fields[0] == "init" {
			count := len(fields) - 2
			if count < 1 || count > len(allPeers) {
				t.Fatalf("fixture line %d: bad init", line)
			}
			w.line("CASE %s", fields[1])
			peers := allPeers[:count]
			nodes = make([]*Server, count)
			outputs = nil
			for i := range nodes {
				nodes[i] = NewServer(peers, i, traceFixtureValue(fields[i+2]))
				w.server("INITIAL", nodes[i])
			}
			continue
		}

		w.line("STEP %s", strings.Join(fields, " "))
		if len(fields) < 4 || number(1) != len(outputs) {
			t.Fatalf("fixture line %d: bad step", line)
		}
		var successors []base.Node
		var target, branch int
		switch fields[0] {
		case "command":
			target = number(2)
			state := base.NewState(0, false, false)
			nodes[target].SendCommand(state, ProposeCommand{Value: traceFixtureValue(fields[3])})
			w.server("COMMAND", nodes[target])
			w.outbox(state.Network)
			outputs = append(outputs, traceOutput{state.Network, make([]bool, len(state.Network))})
			continue
		case "timer":
			target, branch = number(2), number(3)
			successors = nodes[target].TriggerTimer()
		case "deliver", "duplicate":
			if len(fields) != 5 {
				t.Fatalf("fixture line %d: bad delivery", line)
			}
			index := number(3)
			output := outputs[number(2)]
			if output.delivered[index] {
				t.Fatalf("fixture line %d: message was already removed", line)
			}
			output.delivered[index] = fields[0] == "deliver"
			msg := output.messages[index]
			target, branch = nodes[0].serverIndex(msg.To()), number(4)
			w.message("INPUT", msg)
			successors = nodes[target].MessageHandler(msg)
		default:
			t.Fatalf("fixture line %d: unknown action %q", line, fields[0])
		}

		w.server("PARENT", nodes[target])
		w.outbox(nodes[target].Response)
		w.line("SUCCESSORS %d", len(successors))
		for _, successor := range successors {
			node := successor.(*Server)
			w.server("SUCCESSOR", node)
			w.outbox(node.Response)
		}
		if branch >= len(successors) {
			t.Fatalf("fixture line %d: missing successor %d", line, branch)
		}
		nodes[target] = successors[branch].(*Server)
		messages := nodes[target].HandlerResponse()
		outputs = append(outputs, traceOutput{messages, make([]bool, len(messages))})
	}
	if err := scanner.Err(); err != nil {
		t.Fatal(err)
	}
}
