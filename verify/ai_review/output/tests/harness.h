/*
 * harness.h - a tiny scheduler for directed scenario tests.
 * Three nodes s1,s2,s3; an explicit message pool; every step calls the real
 * functions from paxos.c. Header-only so that each test is a single file.
 */
#ifndef REVIEW_HARNESS_H
#define REVIEW_HARNESS_H

#include "paxos.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define POOL_CAP 4096

#pragma clang diagnostic ignored "-Wunused-function"

static const PaxosAddress h_peers[3] = {{"s1", 2}, {"s2", 2}, {"s3", 2}};

typedef struct {
    PaxosServer node[3];
    PaxosMessage pool[POOL_CAP];
    size_t npool;
    /* counters over the whole run */
    size_t sent[7];
    size_t delivered, dropped;
} Cluster;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            printf("CHECK FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            exit(1);                                                             \
        }                                                                        \
    } while (0)

static PaxosValue V(const char *text)
{
    return text == NULL ? paxos_nil() : paxos_string(paxos_text(text));
}

static const char *vname(PaxosValue v)
{
    static char buffers[8][16];
    static int next;
    if (v.kind == PAXOS_VALUE_NIL) return "nil";
    char *b = buffers[next++ % 8];
    snprintf(b, 16, "%.*s", (int)v.data.text.length, v.data.text.data);
    return b;
}

static int h_addr(PaxosAddress a)
{
    for (int i = 0; i < 3; i++) {
        if (a.length == 2 && memcmp(a.data, h_peers[i].data, 2) == 0) return i;
    }
    return -1;
}

static const char *h_kind(PaxosMessageKind k)
{
    static const char *const names[] = {"Unknown", "ProposeRequest", "ProposeResponse",
                                        "AcceptRequest", "AcceptResponse",
                                        "DecideRequest", "DecideResponse"};
    return names[k];
}

static void h_print_msg(const PaxosMessage *m)
{
    printf("%s s%d->s%d sess=%" PRId64, h_kind(m->kind), h_addr(m->from) + 1,
           h_addr(m->to) + 1, m->session_id);
    switch (m->kind) {
    case PAXOS_PROPOSE_REQUEST:
        printf(" n=%" PRId64, m->data.propose_request.n);
        break;
    case PAXOS_PROPOSE_RESPONSE:
        printf(" ok=%d n_p=%" PRId64 " n_a=%" PRId64 " v_a=%s", m->data.propose_response.ok,
               m->data.propose_response.n_p, m->data.propose_response.n_a,
               vname(m->data.propose_response.v_a));
        break;
    case PAXOS_ACCEPT_REQUEST:
        printf(" n=%" PRId64 " value=%s", m->data.accept_request.n,
               vname(m->data.accept_request.value));
        break;
    case PAXOS_ACCEPT_RESPONSE:
        printf(" ok=%d n_p=%" PRId64, m->data.accept_response.ok, m->data.accept_response.n_p);
        break;
    case PAXOS_DECIDE_REQUEST:
        printf(" value=%s", vname(m->data.decide_request.value));
        break;
    default:
        break;
    }
    printf("\n");
}

static void h_print_nodes(const Cluster *c)
{
    for (int i = 0; i < 3; i++) {
        const PaxosServerAttribute *a = &c->node[i].attribute;
        printf("  s%d: n_p=%" PRId64 " n_a=%" PRId64 " v_a=%s agreed=%s | proposer n=%" PRId64
               " phase=%s value=%s succ=%" PRId64 " resp=%" PRId64 " sess=%" PRId64 " init=%s\n",
               i + 1, a->n_p, a->n_a, vname(a->v_a), vname(a->agreed_value), a->proposer.n,
               a->proposer.phase == PAXOS_PHASE_NONE ? "none" : paxos_phase_name(a->proposer.phase),
               vname(a->proposer.value), a->proposer.success_count, a->proposer.response_count,
               a->proposer.session_id, vname(a->proposer.initial_value));
    }
}

static void h_init(Cluster *c, PaxosValue v1, PaxosValue v2, PaxosValue v3)
{
    memset(c, 0, sizeof *c);
    PaxosValue init[3] = {v1, v2, v3};
    for (int i = 0; i < 3; i++) {
        CHECK(paxos_new_server(&c->node[i], h_peers, 3, i, init[i]) == PAXOS_OK);
    }
}

static void h_free(Cluster *c)
{
    for (int i = 0; i < 3; i++) paxos_server_free(&c->node[i]);
}

/* Moves a list of outgoing messages into the pool. */
static void h_absorb(Cluster *c, PaxosMessageList *list)
{
    for (size_t k = 0; k < list->count; k++) {
        CHECK(c->npool < POOL_CAP);
        c->sent[list->items[k].kind]++;
        c->pool[c->npool++] = list->items[k];
    }
    paxos_message_list_free(list);
}

static void h_remove(Cluster *c, size_t index)
{
    CHECK(index < c->npool);
    memmove(&c->pool[index], &c->pool[index + 1], (c->npool - index - 1) * sizeof c->pool[0]);
    c->npool--;
}

/* Fires the timer of node i. Returns the number of messages it produced. */
static size_t h_timer(Cluster *c, int i)
{
    PaxosSuccessors succ;
    CHECK(paxos_trigger_timer(&c->node[i], &succ) == PAXOS_OK);
    CHECK(succ.count == 1 && !succ.is_nil);
    PaxosMessageList out = paxos_handler_response(&succ.nodes[0]);
    size_t produced = out.count;
    h_absorb(c, &out);
    paxos_server_free(&c->node[i]);
    c->node[i] = succ.nodes[0];
    return produced;
}

static void h_command(Cluster *c, int i, PaxosValue v)
{
    PaxosCommand cmd = {PAXOS_PROPOSE_COMMAND, v};
    PaxosMessageList out;
    CHECK(paxos_send_command(&c->node[i], &cmd, &out) == PAXOS_OK);
    h_absorb(c, &out);
}

enum { PICK_FIRST = 0, PICK_LAST = 1 };
enum { CONSUME = 0, KEEP = 1 };

/*
 * Delivers pool[index] to its destination. keep == KEEP leaves a copy in the
 * pool (duplication; refused for self-addressed messages as in the brief).
 * pick chooses the successor when the handler returns two: PICK_FIRST is
 * nodes[0] (the proposer advances), PICK_LAST is nodes[1] (it keeps waiting).
 * Returns the number of successors the handler returned.
 */
static size_t h_deliver(Cluster *c, size_t index, int keep, int pick)
{
    CHECK(index < c->npool);
    PaxosMessage m = c->pool[index];
    int to = h_addr(m.to);
    CHECK(to >= 0);
    if (keep == KEEP) {
        CHECK(h_addr(m.from) != to);
    } else {
        h_remove(c, index);
    }
    PaxosSuccessors succ;
    CHECK(paxos_message_handler(&c->node[to], &m, &succ) == PAXOS_OK);
    c->delivered++;
    size_t count = succ.count;
    if (count == 0) return 0;
    size_t chosen = (pick == PICK_LAST) ? count - 1 : 0;
    PaxosMessageList out = paxos_handler_response(&succ.nodes[chosen]);
    h_absorb(c, &out);
    paxos_server_free(&c->node[to]);
    c->node[to] = succ.nodes[chosen];
    succ.nodes[chosen] = (PaxosServer){0};
    for (size_t k = 0; k < count; k++) paxos_server_free(&succ.nodes[k]);
    return count;
}

static void h_drop(Cluster *c, size_t index)
{
    CHECK(h_addr(c->pool[index].from) != h_addr(c->pool[index].to));
    h_remove(c, index);
    c->dropped++;
}

/* First pool index >= start matching kind/from/to (-1 = wildcard), or -1. */
static long h_find(const Cluster *c, int kind, int from, int to, size_t start)
{
    for (size_t k = start; k < c->npool; k++) {
        const PaxosMessage *m = &c->pool[k];
        if ((kind < 0 || (int)m->kind == kind) && (from < 0 || h_addr(m->from) == from) &&
            (to < 0 || h_addr(m->to) == to)) {
            return (long)k;
        }
    }
    return -1;
}

/* Finds the first message matching kind/from/to and delivers it. */
static size_t h_deliver_first(Cluster *c, int kind, int from, int to, int keep, int pick)
{
    long index = h_find(c, kind, from, to, 0);
    CHECK(index >= 0);
    return h_deliver(c, (size_t)index, keep, pick);
}

/* Delivers (FIFO) every pending message of the given kind until none is left. */
static void h_deliver_kind(Cluster *c, int kind, int pick)
{
    long index;
    while ((index = h_find(c, kind, -1, -1, 0)) >= 0) h_deliver(c, (size_t)index, CONSUME, pick);
}

/* Drops every pending message that touches node x (x is partitioned away). */
static void h_drop_all_touching(Cluster *c, int x)
{
    for (size_t k = 0; k < c->npool;) {
        const PaxosMessage *m = &c->pool[k];
        int from = h_addr(m->from), to = h_addr(m->to);
        if ((from == x || to == x) && from != to) {
            h_drop(c, k);
        } else {
            k++;
        }
    }
}

/*
 * Delivers everything in FIFO order until the pool is empty. If isolated >= 0
 * every message from or to that node (other than its self messages) is dropped
 * instead. Uses the given successor pick.
 */
static void h_run(Cluster *c, int isolated, int pick)
{
    size_t guard = 0;
    while (c->npool > 0) {
        CHECK(++guard < 1000000);
        const PaxosMessage *m = &c->pool[0];
        int from = h_addr(m->from), to = h_addr(m->to);
        if (isolated >= 0 && from != to && (from == isolated || to == isolated)) {
            h_drop(c, 0);
        } else {
            h_deliver(c, 0, CONSUME, pick);
        }
    }
}

static int h_learned_count(const Cluster *c)
{
    int count = 0;
    for (int i = 0; i < 3; i++) count += c->node[i].attribute.agreed_value.kind != PAXOS_VALUE_NIL;
    return count;
}

#endif
