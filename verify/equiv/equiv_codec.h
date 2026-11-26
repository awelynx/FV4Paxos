/*
 * Shared by equiv_c.c (R02), equiv_replay.c (R10) and equiv_eq.c (R11):
 * the canonical text codec for node states and messages, on top of the
 * public structs of c1/paxos.h. One encoder is used for everything a C
 * program prints, and it mirrors eqNode / eqMsg of equiv_s0_test.go.
 */
#ifndef FV4PAXOS_EQUIV_CODEC_H
#define FV4PAXOS_EQUIV_CODEC_H

#define _POSIX_C_SOURCE 200809L

#include "paxos.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_PEERS = 8, MAX_TOKENS = 32 };

static const char *input_name = "?";
static size_t line_number = 0;

static inline void die(const char *reason)
{
    fprintf(stderr, "equiv: %s line %zu: %s\n", input_name, line_number, reason);
    exit(2);
}

static inline void *must(void *pointer)
{
    if (pointer == NULL) {
        fprintf(stderr, "equiv: out of memory\n");
        exit(2);
    }
    return pointer;
}

/* ---- tokens ------------------------------------------------------------ */

typedef struct {
    char *storage; /* owned copy of the line; tokens point into it */
    char *items[MAX_TOKENS];
    size_t count;
} Tokens;

/* Splits on single spaces. Go prints exactly one space between fields, and an
 * empty phase gives the token "phase=", so no token is ever empty. */
static inline void tokens_split(Tokens *tokens, const char *text)
{
    tokens->storage = must(strdup(text));
    tokens->count = 0;
    char *cursor = tokens->storage;
    for (;;) {
        if (tokens->count == MAX_TOKENS) {
            die("too many fields");
        }
        tokens->items[tokens->count++] = cursor;
        char *space = strchr(cursor, ' ');
        if (space == NULL) {
            break;
        }
        *space = '\0';
        cursor = space + 1;
    }
}

static inline void tokens_free(Tokens *tokens)
{
    free(tokens->storage);
    *tokens = (Tokens){0};
}

/* ---- decoding ---------------------------------------------------------- */

static inline PaxosInt decode_int(const char *text)
{
    if (*text == '\0' || *text == '+' || *text == ' ') {
        die("bad integer");
    }
    char *end = NULL;
    errno = 0;
    long long value = strtoll(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0') {
        die("bad integer");
    }
    return (PaxosInt)value;
}

static inline bool decode_bool(const char *text)
{
    if (strcmp(text, "true") == 0) {
        return true;
    }
    if (strcmp(text, "false") != 0) {
        die("bad boolean");
    }
    return false;
}

/* String and address values borrow the bytes of the token. */
static inline PaxosValue decode_value(const char *text)
{
    if (strcmp(text, "nil") == 0) {
        return paxos_nil();
    }
    if (strncmp(text, "s:", 2) == 0) {
        return paxos_string((PaxosString){text + 2, strlen(text + 2)});
    }
    if (strncmp(text, "a:", 2) == 0) {
        return paxos_address_value((PaxosAddress){text + 2, strlen(text + 2)});
    }
    if (strncmp(text, "i:", 2) == 0) {
        return paxos_int(decode_int(text + 2));
    }
    if (strncmp(text, "b:", 2) == 0) {
        return paxos_bool(decode_bool(text + 2));
    }
    die("bad value");
    return paxos_nil();
}

static inline PaxosPhase decode_phase(const char *text)
{
    static const PaxosPhase phases[] = {
        PAXOS_PHASE_NONE, PAXOS_PHASE_PROPOSE, PAXOS_PHASE_ACCEPT, PAXOS_PHASE_DECIDE
    };
    for (size_t i = 0; i < sizeof(phases) / sizeof(phases[0]); ++i) {
        if (strcmp(text, paxos_phase_name(phases[i])) == 0) {
            return phases[i];
        }
    }
    die("bad phase");
    return PAXOS_PHASE_NONE;
}

/* Returns the text after "key=" and insists on the expected key. */
static inline const char *field(const Tokens *tokens, size_t index, const char *key)
{
    size_t length = strlen(key);
    if (index >= tokens->count || strncmp(tokens->items[index], key, length) != 0 ||
        tokens->items[index][length] != '=') {
        die("unexpected state field");
    }
    return tokens->items[index] + length + 1;
}

/*
 * Rebuilds a server from the 15 canonical fields. paxos_new_server supplies
 * the peer table, the response array and the only non-NULL timer value the
 * library can produce (the timer type is opaque); every protocol field is
 * then overwritten from the text. Value bytes are borrowed from `tokens`.
 */
static inline void decode_server(const Tokens *tokens, const PaxosAddress *peers, size_t peer_count,
                          PaxosServer *out)
{
    if (tokens->count != 15) {
        die("state must have 15 fields");
    }
    PaxosInt me = decode_int(field(tokens, 0, "me"));
    if (paxos_new_server(out, peers, peer_count, me, paxos_nil()) != PAXOS_OK) {
        die("paxos_new_server failed");
    }
    PaxosServerAttribute *attr = &out->attribute;
    PaxosProposer *p = &attr->proposer;
    attr->n_p = decode_int(field(tokens, 1, "np"));
    attr->n_a = decode_int(field(tokens, 2, "na"));
    attr->v_a = decode_value(field(tokens, 3, "va"));
    attr->agreed_value = decode_value(field(tokens, 4, "agreed"));
    p->n = decode_int(field(tokens, 5, "n"));
    p->phase = decode_phase(field(tokens, 6, "phase"));
    p->n_a_max = decode_int(field(tokens, 7, "max"));
    p->value = decode_value(field(tokens, 8, "value"));
    p->success_count = decode_int(field(tokens, 9, "success"));
    p->response_count = decode_int(field(tokens, 10, "responses"));
    const char *bits = field(tokens, 11, "bits");
    size_t bit_count = strlen(bits);
    free(p->responses);
    p->responses = must(calloc(bit_count == 0 ? 1 : bit_count, sizeof(bool)));
    p->responses_count = bit_count;
    for (size_t i = 0; i < bit_count; ++i) {
        if (bits[i] != '0' && bits[i] != '1') {
            die("bad response bit");
        }
        p->responses[i] = bits[i] == '1';
    }
    p->session_id = decode_int(field(tokens, 12, "session"));
    p->initial_value = decode_value(field(tokens, 13, "initial"));
    if (!decode_bool(field(tokens, 14, "timer"))) {
        attr->timeout = NULL;
    } else if (attr->timeout == NULL) {
        die("paxos_new_server returned no timer");
    }
}

static const char *const kind_names[] = {
    [PAXOS_PROPOSE_REQUEST] = "PRQ",
    [PAXOS_PROPOSE_RESPONSE] = "PRS",
    [PAXOS_ACCEPT_REQUEST] = "ARQ",
    [PAXOS_ACCEPT_RESPONSE] = "ARS",
    [PAXOS_DECIDE_REQUEST] = "DRQ",
    [PAXOS_DECIDE_RESPONSE] = "DRS",
};

/* tokens[first..] = kind from to session payload... */
static inline void decode_message(const Tokens *tokens, size_t first, PaxosMessage *out)
{
    size_t count = tokens->count - first;
    char *const *t = tokens->items + first;
    if (count < 4) {
        die("short message");
    }
    *out = (PaxosMessage){0};
    for (int kind = PAXOS_PROPOSE_REQUEST; kind <= PAXOS_DECIDE_RESPONSE; ++kind) {
        if (strcmp(t[0], kind_names[kind]) == 0) {
            out->kind = (PaxosMessageKind)kind;
        }
    }
    out->from = (PaxosAddress){t[1], strlen(t[1])};
    out->to = (PaxosAddress){t[2], strlen(t[2])};
    out->session_id = decode_int(t[3]);
    size_t payload = 0;
    switch (out->kind) {
    case PAXOS_PROPOSE_REQUEST:   payload = 1; break;
    case PAXOS_PROPOSE_RESPONSE:  payload = 4; break;
    case PAXOS_ACCEPT_REQUEST:    payload = 2; break;
    case PAXOS_ACCEPT_RESPONSE:   payload = 2; break;
    case PAXOS_DECIDE_REQUEST:    payload = 1; break;
    case PAXOS_DECIDE_RESPONSE:   payload = 1; break;
    case PAXOS_UNKNOWN_MESSAGE:   die("unknown message kind");
    }
    if (count != 4 + payload) {
        die("wrong number of message fields");
    }
    switch (out->kind) {
    case PAXOS_PROPOSE_REQUEST:
        out->data.propose_request.n = decode_int(t[4]);
        break;
    case PAXOS_PROPOSE_RESPONSE:
        out->data.propose_response.ok = decode_bool(t[4]);
        out->data.propose_response.n_p = decode_int(t[5]);
        out->data.propose_response.n_a = decode_int(t[6]);
        out->data.propose_response.v_a = decode_value(t[7]);
        break;
    case PAXOS_ACCEPT_REQUEST:
        out->data.accept_request.n = decode_int(t[4]);
        out->data.accept_request.value = decode_value(t[5]);
        break;
    case PAXOS_ACCEPT_RESPONSE:
        out->data.accept_response.ok = decode_bool(t[4]);
        out->data.accept_response.n_p = decode_int(t[5]);
        break;
    case PAXOS_DECIDE_REQUEST:
        out->data.decide_request.value = decode_value(t[4]);
        break;
    case PAXOS_DECIDE_RESPONSE:
        out->data.decide_response.ok = decode_bool(t[4]);
        break;
    case PAXOS_UNKNOWN_MESSAGE:
        break;
    }
}

/* ---- encoding ---------------------------------------------------------- */

static inline const char *encode_bool(bool value)
{
    return value ? "true" : "false";
}

static inline void encode_text(FILE *out, PaxosString text)
{
    if (text.length != 0) {
        fwrite(text.data, 1, text.length, out);
    }
}

static inline void encode_value(FILE *out, PaxosValue value)
{
    switch (value.kind) {
    case PAXOS_VALUE_NIL:
        fputs("nil", out);
        return;
    case PAXOS_VALUE_STRING:
        fputs("s:", out);
        encode_text(out, value.data.text);
        return;
    case PAXOS_VALUE_ADDRESS:
        fputs("a:", out);
        encode_text(out, value.data.text);
        return;
    case PAXOS_VALUE_INT:
        fprintf(out, "i:%" PRId64, value.data.integer);
        return;
    case PAXOS_VALUE_BOOL:
        fprintf(out, "b:%s", encode_bool(value.data.boolean));
        return;
    }
    fputs("?", out);
}

/* The 15 canonical fields, no label and no newline. */
static inline void encode_server(FILE *out, const PaxosServer *node)
{
    const PaxosServerAttribute *attr = &node->attribute;
    const PaxosProposer *p = &attr->proposer;
    fprintf(out, "me=%" PRId64 " np=%" PRId64 " na=%" PRId64 " va=", attr->me, attr->n_p, attr->n_a);
    encode_value(out, attr->v_a);
    fputs(" agreed=", out);
    encode_value(out, attr->agreed_value);
    fprintf(out, " n=%" PRId64 " phase=%s max=%" PRId64 " value=",
            p->n, paxos_phase_name(p->phase), p->n_a_max);
    encode_value(out, p->value);
    fprintf(out, " success=%" PRId64 " responses=%" PRId64 " bits=",
            p->success_count, p->response_count);
    for (size_t i = 0; i < p->responses_count; ++i) {
        fputc(p->responses[i] ? '1' : '0', out);
    }
    fprintf(out, " session=%" PRId64 " initial=", p->session_id);
    encode_value(out, p->initial_value);
    fprintf(out, " timer=%s", encode_bool(attr->timeout != NULL));
}

/* kind from to session payload..., no label and no newline. */
static inline void encode_message(FILE *out, const PaxosMessage *msg)
{
    const char *kind = "UNKNOWN";
    if (msg->kind >= PAXOS_PROPOSE_REQUEST && msg->kind <= PAXOS_DECIDE_RESPONSE) {
        kind = kind_names[msg->kind];
    }
    fprintf(out, "%s ", kind);
    encode_text(out, msg->from);
    fputc(' ', out);
    encode_text(out, msg->to);
    fprintf(out, " %" PRId64, msg->session_id);
    switch (msg->kind) {
    case PAXOS_PROPOSE_REQUEST:
        fprintf(out, " %" PRId64, msg->data.propose_request.n);
        break;
    case PAXOS_PROPOSE_RESPONSE:
        fprintf(out, " %s %" PRId64 " %" PRId64 " ", encode_bool(msg->data.propose_response.ok),
                msg->data.propose_response.n_p, msg->data.propose_response.n_a);
        encode_value(out, msg->data.propose_response.v_a);
        break;
    case PAXOS_ACCEPT_REQUEST:
        fprintf(out, " %" PRId64 " ", msg->data.accept_request.n);
        encode_value(out, msg->data.accept_request.value);
        break;
    case PAXOS_ACCEPT_RESPONSE:
        fprintf(out, " %s %" PRId64, encode_bool(msg->data.accept_response.ok),
                msg->data.accept_response.n_p);
        break;
    case PAXOS_DECIDE_REQUEST:
        fputc(' ', out);
        encode_value(out, msg->data.decide_request.value);
        break;
    case PAXOS_DECIDE_RESPONSE:
        fprintf(out, " %s", encode_bool(msg->data.decide_response.ok));
        break;
    case PAXOS_UNKNOWN_MESSAGE:
        break;
    }
}

static inline const char *status_name(PaxosStatus status)
{
    switch (status) {
    case PAXOS_OK:        return "PAXOS_OK";
    case PAXOS_NO_MEMORY: return "PAXOS_NO_MEMORY";
    case PAXOS_PANIC:     return "PAXOS_PANIC";
    }
    return "PAXOS_UNKNOWN_STATUS";
}

/* ---- lines and text ---------------------------------------------------- */

/* Reads one line without its newline; returns false at end of file. */
static inline bool read_line(FILE *in, char **line, size_t *capacity)
{
    ssize_t length = getline(line, capacity, in);
    if (length < 0) {
        return false;
    }
    ++line_number;
    if (length > 0 && (*line)[length - 1] == '\n') {
        (*line)[length - 1] = '\0';
    }
    return true;
}

static inline const char *after(const char *line, const char *prefix)
{
    size_t length = strlen(prefix);
    if (strncmp(line, prefix, length) != 0) {
        die("unexpected line");
    }
    return line + length;
}

/* Encodes into a fresh heap string that the caller frees. */
static inline char *server_text(const PaxosServer *node)
{
    char *text = NULL;
    size_t size = 0;
    FILE *memory = must(open_memstream(&text, &size));
    encode_server(memory, node);
    if (fclose(memory) != 0) {
        die("memory stream failed");
    }
    return must(text);
}

static inline char *event_text(bool is_timer, const PaxosMessage *message)
{
    char *text = NULL;
    size_t size = 0;
    FILE *memory = must(open_memstream(&text, &size));
    if (is_timer) {
        fputs("TIMER", memory);
    } else {
        fputs("MSG ", memory);
        encode_message(memory, message);
    }
    if (fclose(memory) != 0) {
        die("memory stream failed");
    }
    return must(text);
}

/*
 * The result of one handler call: status, then every successor with its
 * ordered outbox. Outboxes are taken with paxos_handler_response, as the Go
 * framework does, so the successors are left with empty outboxes.
 */
static inline void encode_result(FILE *out, PaxosStatus status, PaxosSuccessors *successors)
{
    fprintf(out, "STATUS %s\nSUCCESSORS %zu nil=%s\n", status_name(status),
            successors->count, encode_bool(successors->is_nil));
    for (size_t i = 0; i < successors->count; ++i) {
        fputs("SUCC ", out);
        encode_server(out, &successors->nodes[i]);
        fputc('\n', out);
        PaxosMessageList outbox = paxos_handler_response(&successors->nodes[i]);
        fprintf(out, "OUT %zu\n", outbox.count);
        for (size_t j = 0; j < outbox.count; ++j) {
            fputs("MSG ", out);
            encode_message(out, &outbox.items[j]);
            fputc('\n', out);
        }
        paxos_message_list_free(&outbox);
    }
}

static inline char *message_text(const PaxosMessage *message)
{
    char *text = NULL;
    size_t size = 0;
    FILE *memory = must(open_memstream(&text, &size));
    encode_message(memory, message);
    if (fclose(memory) != 0) {
        die("memory stream failed");
    }
    return must(text);
}

static inline char *result_text(PaxosStatus status, PaxosSuccessors *successors)
{
    char *text = NULL;
    size_t size = 0;
    FILE *memory = must(open_memstream(&text, &size));
    encode_result(memory, status, successors);
    if (fclose(memory) != 0) {
        die("memory stream failed");
    }
    return must(text);
}

#endif
