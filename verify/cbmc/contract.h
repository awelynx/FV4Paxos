/*
 * Shared scaffolding for the single-step contract harnesses R23a, R23b, R24
 * and R25 (r21_prepare.c predates this file and carries its own copy).
 *
 * Granularity of every harness that includes this file: ONE call of a real
 * handler of c1/paxos.c on an ARBITRARY pre-state.  Nothing says the
 * pre-state is reachable from the initial state.
 *
 * Every __CPROVER_assume is tagged "ASSUME <id>" and listed in RESULTS.md.
 *   C1..C5 live here; harness-specific ones are tagged in the harness.
 *
 * Build switches common to all harnesses
 *   -DCONTRACT_NO_ALLOC_FAIL  the run uses --no-malloc-may-fail, so the handler
 *                             must not return PAXOS_NO_MEMORY.
 *   -DCONTRACT_COVER          add __CPROVER_cover goals (--cover cover).
 */
#ifndef FV4PAXOS_VERIFY_CONTRACT_H
#define FV4PAXOS_VERIFY_CONTRACT_H

#include "paxos.h"

#include <stdlib.h>

/* CBMC: a body-less function whose name starts with nondet_ returns an
 * unconstrained value of its return type. */
PaxosInt nondet_paxos_int(void);
unsigned char nondet_uchar(void);
bool nondet_bool(void);

#define CHECK(cond, text) __CPROVER_assert((cond), text)

#ifdef CONTRACT_COVER
#define COVER(cond) __CPROVER_cover(cond)
#else
#define COVER(cond) ((void)0)
#endif

#ifdef CONTRACT_NO_ALLOC_FAIL
#define ALLOC_MAY_FAIL 0
#else
#define ALLOC_MAY_FAIL 1
#endif

/* Same peer table as fuzzing/schedule.c. */
static const PaxosAddress peers[3] = {
    {"s1", 2}, {"s2", 2}, {"s3", 2},
};

static PaxosAddress any_peer(void)
{
    unsigned char which = nondet_uchar();
    __CPROVER_assume(which < 3); /* ASSUME C4 */
    return peers[which];
}

/* nil, "v1" or "v2" */
static PaxosValue any_value(void)
{
    unsigned char which = nondet_uchar();
    __CPROVER_assume(which < 3); /* ASSUME C3 */
    if (which == 0) {
        return paxos_nil();
    }
    return paxos_string((PaxosString){which == 1 ? "v1" : "v2", 2});
}

/* Borrowed bytes are immutable, so "same pointer and same length" is the
 * strongest equality available and needs no memcmp loop. */
static bool same_text(PaxosString left, PaxosString right)
{
    return left.data == right.data && left.length == right.length;
}

static bool same_value(PaxosValue left, PaxosValue right)
{
    if (left.kind != right.kind) {
        return false;
    }
    if (left.kind == PAXOS_VALUE_NIL) {
        return true;
    }
    return same_text(left.data.text, right.data.text);
}

/* INT64_MAX wraps to INT64_MIN, as next_int in c1/paxos.c does on purpose. */
static PaxosInt wrapping_next(PaxosInt number)
{
    return number == INT64_MAX ? INT64_MIN : number + 1;
}

/*
 * An arbitrary node: three fixed peers, me in 0..2, every integer field an
 * arbitrary int64, every value nil / "v1" / "v2", an arbitrary phase, three
 * arbitrary response bits, a non-NULL timer and an empty outbox.
 */
static void arbitrary_server(PaxosServer *server)
{
    PaxosInt me = nondet_paxos_int();
    __CPROVER_assume(me >= 0 && me <= 2); /* ASSUME C2 */

    PaxosStatus made = paxos_new_server(server, peers, 3, me, any_value());
    __CPROVER_assume(made == PAXOS_OK); /* ASSUME C1 */

    PaxosServerAttribute *attr = &server->attribute;
    attr->n_p = nondet_paxos_int();
    attr->n_a = nondet_paxos_int();
    attr->v_a = any_value();
    attr->agreed_value = any_value();

    PaxosProposer *proposer = &attr->proposer;
    proposer->n = nondet_paxos_int();
    unsigned char phase = nondet_uchar();
    __CPROVER_assume(phase <= (unsigned char)PAXOS_PHASE_DECIDE); /* ASSUME C5 */
    proposer->phase = (PaxosPhase)phase;
    proposer->n_a_max = nondet_paxos_int();
    proposer->value = any_value();
    proposer->success_count = nondet_paxos_int();
    proposer->response_count = nondet_paxos_int();
    proposer->session_id = nondet_paxos_int();
    /* initial_value was set (nondeterministically) through the constructor */
    proposer->responses[0] = nondet_bool();
    proposer->responses[1] = nondet_bool();
    proposer->responses[2] = nondet_bool();

    /* the shape, checked rather than assumed */
    CHECK(attr->peers == peers && attr->peer_count == 3 && proposer->responses != NULL &&
          proposer->responses_count == 3 && attr->timeout != NULL &&
          server->response.items == NULL && server->response.count == 0,
          "setup: three peers, three response bits, timer set, empty outbox");
}

typedef struct {
    PaxosServerAttribute attr; /* attr.proposer.responses is the INPUT node's pointer */
    bool bits[3];
} Snapshot;

static Snapshot snapshot_of(const PaxosServer *server)
{
    Snapshot snap;
    snap.attr = server->attribute;
    snap.bits[0] = server->attribute.proposer.responses[0];
    snap.bits[1] = server->attribute.proposer.responses[1];
    snap.bits[2] = server->attribute.proposer.responses[2];
    return snap;
}

/* me, peers, peer_count, timer */
static bool identity_same(const PaxosServerAttribute *now, const Snapshot *pre)
{
    return now->me == pre->attr.me && now->peers == pre->attr.peers &&
           now->peer_count == pre->attr.peer_count && now->timeout == pre->attr.timeout;
}

/* n_p, n_a, v_a, agreed_value */
static bool acceptor_same(const PaxosServerAttribute *now, const Snapshot *pre)
{
    return now->n_p == pre->attr.n_p && now->n_a == pre->attr.n_a &&
           same_value(now->v_a, pre->attr.v_a) &&
           same_value(now->agreed_value, pre->attr.agreed_value);
}

static bool bits_are(const PaxosProposer *proposer, bool b0, bool b1, bool b2)
{
    return proposer->responses != NULL && proposer->responses_count == 3 &&
           proposer->responses[0] == b0 && proposer->responses[1] == b1 &&
           proposer->responses[2] == b2;
}

/* every proposer field, including the contents of the three response bits */
static bool proposer_same(const PaxosServerAttribute *now, const Snapshot *pre)
{
    const PaxosProposer *p = &now->proposer;
    const PaxosProposer *q = &pre->attr.proposer;
    return p->n == q->n && p->phase == q->phase && p->n_a_max == q->n_a_max &&
           same_value(p->value, q->value) && p->success_count == q->success_count &&
           p->response_count == q->response_count && p->session_id == q->session_id &&
           same_value(p->initial_value, q->initial_value) &&
           bits_are(p, pre->bits[0], pre->bits[1], pre->bits[2]);
}

/* The handler's const input node: nothing changed, not even the pointer to
 * its response bits, and its outbox is still empty. */
static bool input_untouched(const PaxosServer *server, const Snapshot *pre)
{
    return identity_same(&server->attribute, pre) && acceptor_same(&server->attribute, pre) &&
           proposer_same(&server->attribute, pre) &&
           server->attribute.proposer.responses == pre->attr.proposer.responses &&
           server->response.items == NULL && server->response.count == 0;
}

/* A successor that is a faithful copy of the pre-state with its own bits and
 * nothing to send. */
static bool unchanged_copy(const PaxosServer *next, const Snapshot *pre)
{
    return identity_same(&next->attribute, pre) && acceptor_same(&next->attribute, pre) &&
           proposer_same(&next->attribute, pre) &&
           next->attribute.proposer.responses != pre->attr.proposer.responses &&
           next->response.items == NULL && next->response.count == 0;
}

static bool owns_nothing(const PaxosServer *slot)
{
    return slot->response.items == NULL && slot->attribute.proposer.responses == NULL;
}

static bool message_same(const PaxosMessage *now, const PaxosMessage *pre)
{
    return now->kind == pre->kind && now->session_id == pre->session_id &&
           same_text(now->from, pre->from) && same_text(now->to, pre->to);
}

#endif
