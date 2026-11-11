package paxos

import (
	"bufio"
	"coms4113/hw5/pkg/base"
	"encoding/hex"
	"os"
	"testing"
)

const (
	corpusDeliver = iota
	corpusDuplicate
	corpusDrop
	corpusTimeout
	corpusProposeV1
	corpusProposeV2
	corpusEventKinds
)

const corpusStepLimit = 64

type corpusEvent struct {
	kind, index int
	second      bool
}

func decodeCorpusEvent(opcode, selector byte, pending []base.Message, nodeCount int) corpusEvent {
	kind := int(opcode) % corpusEventKinds
	second := int(opcode)/corpusEventKinds%2 != 0
	if kind == corpusDeliver || kind == corpusDuplicate || kind == corpusDrop {
		indices := make([]int, 0, len(pending))
		for i, message := range pending {
			if kind == corpusDeliver || message.From() != message.To() {
				indices = append(indices, i)
			}
		}
		if len(indices) > 0 {
			return corpusEvent{kind, indices[int(selector)%len(indices)], second}
		}
		kind = corpusTimeout
	}
	return corpusEvent{kind, int(selector) % nodeCount, second}
}

func (w traceWriter) corpusState(state *base.State, peers []base.Address) {
	for _, peer := range peers {
		node := state.GetNode(peer).(*Server)
		w.server("NODE", node)
		w.outbox(node.Response)
	}
	w.line("QUEUE %d", len(state.Network))
	for _, message := range state.Network {
		w.message("PENDING", message)
	}
}

func (w traceWriter) corpusSuccessors(nodes []base.Node, second bool) int {
	chosen := 0
	if len(nodes) == 2 && second {
		chosen = 1
	}
	w.line("SUCCESSORS %d/%t chosen=%d", len(nodes), nodes == nil, chosen)
	for _, candidate := range nodes {
		node := candidate.(*Server)
		w.server("SUCCESSOR", node)
		w.outbox(node.Response)
	}
	return chosen
}

func (w traceWriter) runCorpusCase(t *testing.T, index int, data []byte) {
	peers := []base.Address{"s1", "s2", "s3"}
	state := base.NewState(0, true, true)
	state.AddNode(peers[0], NewServer(peers, 0, "v1"), nil)
	state.AddNode(peers[1], NewServer(peers, 1, nil), nil)
	state.AddNode(peers[2], NewServer(peers, 2, nil), nil)
	w.line("CASE %d bytes=%d", index, len(data))
	w.corpusState(state, peers)

	for offset := 0; offset+1 < len(data) && offset/2 < corpusStepLimit; offset += 2 {
		opcode, selector := data[offset], data[offset+1]
		event := decodeCorpusEvent(opcode, selector, state.Network, len(peers))
		w.line("STEP %d opcode=%d selector=%d kind=%d index=%d second=%t",
			offset/2, opcode, selector, event.kind, event.index, event.second)
		var states []*base.State
		var chosen int
		switch event.kind {
		case corpusDrop:
			message := state.Network[event.index]
			w.message("INPUT", message)
			state = state.Inherit(base.DropOffEvent(message))
			state.DeleteMessage(event.index)
		case corpusDeliver, corpusDuplicate:
			message := state.Network[event.index]
			w.message("INPUT", message)
			node := state.GetNode(message.To())
			chosen = w.corpusSuccessors(node.MessageHandler(message), event.second)
			states = state.HandleMessage(event.index, event.kind == corpusDeliver)
		case corpusTimeout:
			peer := peers[event.index]
			node := state.GetNode(peer)
			chosen = w.corpusSuccessors(node.TriggerTimer(), event.second)
			states = state.TriggerNodeTimer(peer, node)
		case corpusProposeV1, corpusProposeV2:
			value := "v1"
			if event.kind == corpusProposeV2 {
				value = "v2"
			}
			state.GetNode(peers[event.index]).(*Server).SendCommand(state, ProposeCommand{Value: value})
		}
		if event.kind == corpusDeliver || event.kind == corpusDuplicate || event.kind == corpusTimeout {
			if chosen >= len(states) {
				t.Fatalf("case %d, step %d: successor %d unavailable", index, offset/2, chosen)
			}
			state = states[chosen]
		}
		w.corpusState(state, peers)
	}
}

// TestPaxosCorpusTrace is loaded via -overlay next to the original HW5 tests.
func TestPaxosCorpusTrace(t *testing.T) {
	input, err := os.Open(os.Getenv("PAXOS_TRACE_FIXTURE"))
	if err != nil {
		t.Fatal(err)
	}
	defer input.Close()
	output, err := os.Create(os.Getenv("PAXOS_CORPUS_TRACE"))
	if err != nil {
		t.Fatal(err)
	}
	defer output.Close()

	writer := bufio.NewWriter(output)
	trace := traceWriter{writer}
	scanner := bufio.NewScanner(input)
	for index := 0; scanner.Scan(); index++ {
		data, err := hex.DecodeString(scanner.Text())
		if err != nil {
			t.Fatalf("case %d: %v", index, err)
		}
		trace.runCorpusCase(t, index, data)
	}
	if err := scanner.Err(); err != nil {
		t.Fatal(err)
	}
	if err := writer.Flush(); err != nil {
		t.Fatal(err)
	}
}
