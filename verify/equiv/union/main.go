// Bookkeeping over several Go exports of local transitions. Standard library
// only; run with
//
//	go run verify/equiv/union/main.go [-write FILE] [-sameset] LABEL=FILE ...
//
// Files are taken in the order given. For each one it prints the number of
// records and how many of their (STATE, EVENT) keys are NEW relative to the
// union of the files before it. It fails (exit 1) if the same key ever has a
// different successor text in two files, because the Go handler must be a
// function of (state, event).
//
// -write FILE writes the union, renumbered, in the same format.
// -sameset    additionally requires all files to hold the same set of records
//
//	(used to compare the full and lean engines on one scenario).
package main

import (
	"bufio"
	"flag"
	"fmt"
	"os"
	"strings"
)

type record struct{ state, event, body string }

func fail(format string, args ...interface{}) {
	fmt.Fprintf(os.Stderr, "union: "+format+"\n", args...)
	os.Exit(2)
}

func load(path string) (header string, records []record) {
	f, err := os.Open(path)
	if err != nil {
		fail("%v", err)
	}
	defer f.Close()
	sc := bufio.NewScanner(f)
	sc.Buffer(make([]byte, 1<<20), 1<<20)
	var lines []string
	for sc.Scan() {
		lines = append(lines, sc.Text())
	}
	if err := sc.Err(); err != nil {
		fail("%s: %v", path, err)
	}
	if len(lines) < 2 || lines[0] != "EQUIV_FORMAT 1" || !strings.HasPrefix(lines[1], "PEERS ") {
		fail("%s: bad header", path)
	}
	header = lines[0] + "\n" + lines[1] + "\n"
	for i := 2; i < len(lines); {
		if !strings.HasPrefix(lines[i], "REC ") || i+2 >= len(lines) ||
			!strings.HasPrefix(lines[i+1], "STATE ") || !strings.HasPrefix(lines[i+2], "EVENT ") {
			fail("%s line %d: malformed record", path, i+1)
		}
		r := record{state: lines[i+1], event: lines[i+2]}
		j := i + 3
		var body strings.Builder
		for ; j < len(lines) && lines[j] != "END"; j++ {
			body.WriteString(lines[j])
			body.WriteByte('\n')
		}
		if j == len(lines) {
			fail("%s line %d: record without END", path, i+1)
		}
		r.body = body.String()
		records = append(records, r)
		i = j + 1
	}
	return header, records
}

func kind(event string) string {
	f := strings.Fields(event)
	if len(f) >= 3 {
		return f[2]
	}
	return f[1]
}

func main() {
	write := flag.String("write", "", "write the union to this file")
	sameSet := flag.Bool("sameset", false, "require every file to hold the same record set")
	flag.Parse()
	if flag.NArg() == 0 {
		fail("usage: union [-write FILE] [-sameset] LABEL=FILE ...")
	}
	union := map[string]string{}
	var order []record
	var header string
	conflicts := 0
	firstSize := -1
	sameOK := true
	for _, arg := range flag.Args() {
		eq := strings.IndexByte(arg, '=')
		if eq <= 0 {
			fail("argument %q is not LABEL=FILE", arg)
		}
		label, path := arg[:eq], arg[eq+1:]
		h, records := load(path)
		if header == "" {
			header = h
		} else if h != header {
			fail("%s: header differs", path)
		}
		fresh := 0
		newByKind := map[string]int{}
		own := map[string]bool{}
		for _, r := range records {
			key := r.state + "\n" + r.event
			if own[key] {
				fail("%s: duplicate key inside one file:\n%s", path, key)
			}
			own[key] = true
			if body, ok := union[key]; ok {
				if body != r.body {
					conflicts++
					fmt.Printf("CONFLICT in %s:\n%s\n--- earlier\n%s--- here\n%s", label, key, body, r.body)
				}
				continue
			}
			union[key] = r.body
			order = append(order, r)
			fresh++
			newByKind[kind(r.event)]++
		}
		if firstSize < 0 {
			firstSize = len(records)
		} else if *sameSet && (fresh != 0 || len(records) != firstSize) {
			sameOK = false
		}
		fmt.Printf("UNION label=%s records=%d new=%d union_after=%d new_TIMER=%d new_PRQ=%d new_PRS=%d new_ARQ=%d new_ARS=%d new_DRQ=%d\n",
			label, len(records), fresh, len(union), newByKind["TIMER"], newByKind["PRQ"], newByKind["PRS"],
			newByKind["ARQ"], newByKind["ARS"], newByKind["DRQ"])
	}
	fmt.Printf("UNION_TOTAL distinct=%d conflicts=%d\n", len(union), conflicts)
	if *sameSet {
		fmt.Printf("UNION_SAMESET %t\n", sameOK)
	}
	if *write != "" {
		f, err := os.Create(*write)
		if err != nil {
			fail("%v", err)
		}
		w := bufio.NewWriter(f)
		w.WriteString(header)
		for i, r := range order {
			fmt.Fprintf(w, "REC %d\n%s\n%s\n%sEND\n", i, r.state, r.event, r.body)
		}
		if err := w.Flush(); err != nil {
			fail("%v", err)
		}
		if err := f.Close(); err != nil {
			fail("%v", err)
		}
	}
	if conflicts != 0 || (*sameSet && !sameOK) {
		os.Exit(1)
	}
}
