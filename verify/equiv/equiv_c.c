/*
 * Experiment R02 (C side).
 *
 * Reads the local transitions exported by equiv_s0_test.go. For every record
 * it decodes the canonical node state and event, rebuilds a PaxosServer,
 * calls the real handler from paxos.c, and writes the successors in the same
 * canonical text format. It never looks at the Go successors: those lines are
 * skipped. The comparison is done afterwards by compare/main.go.
 *
 * Round trip: the decoded state and event are encoded again with the same
 * encoder that prints the successors, and the text must be identical to the
 * input line.
 *
 * usage: equiv_c <go export> <c output>
 * exit:  0 ok, 2 bad input or I/O error, 3 round-trip failure
 *
 * -DEQUIV_LEAK_SELFTEST deliberately skips one free per record. run.sh uses
 * it only to show that its leak check is able to fail.
 */
#include "equiv_codec.h"

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: equiv_c <go export> <c output>\n");
        return 2;
    }
    input_name = argv[1];
    FILE *in = fopen(argv[1], "r");
    if (in == NULL) {
        perror(argv[1]);
        return 2;
    }
    FILE *out = fopen(argv[2], "w");
    if (out == NULL) {
        perror(argv[2]);
        fclose(in);
        return 2;
    }

    char *line = NULL;
    size_t capacity = 0;

    if (!read_line(in, &line, &capacity) || strcmp(line, "EQUIV_FORMAT 1") != 0) {
        die("missing EQUIV_FORMAT 1 header");
    }
    if (!read_line(in, &line, &capacity)) {
        die("missing PEERS header");
    }
    Tokens peer_tokens;
    tokens_split(&peer_tokens, after(line, "PEERS "));
    if (peer_tokens.count > MAX_PEERS) {
        die("too many peers");
    }
    PaxosAddress peers[MAX_PEERS];
    size_t peer_count = peer_tokens.count;
    fputs("EQUIV_FORMAT 1\nPEERS", out);
    for (size_t i = 0; i < peer_count; ++i) {
        peers[i] = (PaxosAddress){peer_tokens.items[i], strlen(peer_tokens.items[i])};
        fputc(' ', out);
        encode_text(out, peers[i]);
    }
    fputc('\n', out);

    size_t records = 0, roundtrip_ok = 0, roundtrip_fail = 0, status_ok = 0, status_other = 0;
    size_t timers = 0, deliveries = 0, two_successors = 0;

    while (read_line(in, &line, &capacity)) {
        const char *record_id = after(line, "REC ");
        fprintf(out, "REC %s\n", record_id);
        char *id_copy = must(strdup(record_id));

        /* STATE */
        if (!read_line(in, &line, &capacity)) {
            die("truncated record");
        }
        char *state_in = must(strdup(after(line, "STATE ")));
        Tokens state_tokens;
        tokens_split(&state_tokens, state_in);
        PaxosServer server;
        decode_server(&state_tokens, peers, peer_count, &server);

        /* EVENT */
        if (!read_line(in, &line, &capacity)) {
            die("truncated record");
        }
        char *event_in = must(strdup(after(line, "EVENT ")));
        Tokens event_tokens;
        tokens_split(&event_tokens, event_in);
        bool is_timer = event_tokens.count == 1 && strcmp(event_tokens.items[0], "TIMER") == 0;
        PaxosMessage message = {0};
        if (!is_timer) {
            if (strcmp(event_tokens.items[0], "MSG") != 0) {
                die("bad event");
            }
            decode_message(&event_tokens, 1, &message);
        }

        /* Round trip: decode, then encode, must reproduce the input text. */
        char *state_out = server_text(&server);
        char *event_out = event_text(is_timer, &message);
        if (strcmp(state_in, state_out) == 0 && strcmp(event_in, event_out) == 0) {
            ++roundtrip_ok;
        } else {
            ++roundtrip_fail;
            fprintf(stderr, "equiv_c: ROUND TRIP FAILED record %s\n  in  STATE %s\n  out STATE %s\n"
                            "  in  EVENT %s\n  out EVENT %s\n",
                    id_copy, state_in, state_out, event_in, event_out);
        }
        fprintf(out, "STATE %s\nEVENT %s\n", state_out, event_out);

        /* The real handler. */
        PaxosSuccessors successors;
        PaxosStatus status;
        if (is_timer) {
            ++timers;
            status = paxos_trigger_timer(&server, &successors);
        } else {
            ++deliveries;
            status = paxos_message_handler(&server, &message, &successors);
        }
        if (status == PAXOS_OK) {
            ++status_ok;
        } else {
            ++status_other;
        }
        if (successors.count == 2) {
            ++two_successors;
        }
        encode_result(out, status, &successors);
        fputs("END\n", out);
        paxos_successors_free(&successors);
#ifndef EQUIV_LEAK_SELFTEST
        paxos_server_free(&server);
#endif

        /* Skip the Go successors of this record without interpreting them. */
        for (;;) {
            if (!read_line(in, &line, &capacity)) {
                die("record without END");
            }
            if (strcmp(line, "END") == 0) {
                break;
            }
        }

        free(state_out);
        free(event_out);
        tokens_free(&state_tokens);
        tokens_free(&event_tokens);
        free(state_in);
        free(event_in);
        free(id_copy);
        ++records;
    }

    bool read_error = ferror(in) != 0;
    tokens_free(&peer_tokens);
    free(line);
    fclose(in);
    if (fclose(out) != 0 || read_error) {
        fprintf(stderr, "equiv_c: I/O error\n");
        return 2;
    }

    printf("EQUIV_C records=%zu timer_events=%zu delivery_events=%zu status_ok=%zu status_other=%zu "
           "two_successor_records=%zu roundtrip_ok=%zu roundtrip_fail=%zu\n",
           records, timers, deliveries, status_ok, status_other, two_successors,
           roundtrip_ok, roundtrip_fail);
    return roundtrip_fail == 0 ? 0 : 3;
}
