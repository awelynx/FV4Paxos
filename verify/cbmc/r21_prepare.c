/*
 * R21: single-step contract for the prepare (propose-request) handler.
 *
 * Granularity: ONE call of the real paxos_message_handler on an ARBITRARY
 * acceptor pre-state and an ARBITRARY prepare request.  Nothing here says the
 * pre-state is reachable from the initial state; the contract is checked for
 * every state the constructor below can produce.
 *
 * Build switches
 *   -DR21_NO_ALLOC_FAIL  the run is made with --no-malloc-may-fail, so the
 *                        handler must return PAXOS_OK (no PAXOS_NO_MEMORY).
 *   -DR21_COVER          add __CPROVER_cover goals (used with --cover cover).
 *
 * Every __CPROVER_assume in this file is tagged "ASSUME An" and listed in
 * RESULTS.md.
 */
#include "paxos.h"

#include <stdlib.h>

/* CBMC: a body-less function whose name starts with nondet_ returns an
 * unconstrained value of its return type. */
PaxosInt nondet_paxos_int(void);
unsigned char nondet_uchar(void);
bool nondet_bool(void);

#define CHECK(cond, text) __CPROVER_assert((cond), text)

#ifdef R21_COVER
#define COVER(cond) __CPROVER_cover(cond)
#else
#define COVER(cond) ((void)0)
#endif

/* Same peer table as fuzzing/schedule.c. */
static const PaxosAddress peers[3] = {
    {"s1", 2}, {"s2", 2}, {"s3", 2},
};

static PaxosAddress any_peer(void)
{
    unsigned char which = nondet_uchar();
    __CPROVER_assume(which < 3); /* ASSUME A4 */
    return peers[which];
}

/* nil, "v1" or "v2" */
static PaxosValue any_value(void)
{
    unsigned char which = nondet_uchar();
    __CPROVER_assume(which < 3); /* ASSUME A3 */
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

int main(void)
{
    /* ---------- arbitrary acceptor ---------- */
    PaxosInt me = nondet_paxos_int();
    __CPROVER_assume(me >= 0 && me <= 2); /* ASSUME A2 */

    PaxosServer server;
    PaxosStatus made = paxos_new_server(&server, peers, 3, me, any_value());
    /* The constructor calloc()s the response bits.  Its failure is not what
     * this experiment is about. */
    __CPROVER_assume(made == PAXOS_OK); /* ASSUME A1 */

    PaxosServerAttribute *attr = &server.attribute;
    attr->n_p = nondet_paxos_int();
    attr->n_a = nondet_paxos_int();
    attr->v_a = any_value();
    attr->agreed_value = any_value();

    PaxosProposer *proposer = &attr->proposer;
    proposer->n = nondet_paxos_int();
    unsigned char phase = nondet_uchar();
    __CPROVER_assume(phase <= (unsigned char)PAXOS_PHASE_DECIDE); /* ASSUME A5 */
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

    /* Shape the task asks for; these are checked, not assumed. */
    CHECK(attr->peers == peers && attr->peer_count == 3, "R21 setup: three fixed peers");
    CHECK(proposer->responses != NULL && proposer->responses_count == 3,
          "R21 setup: three response bits");
    CHECK(attr->timeout != NULL, "R21 setup: timer is non-NULL");
    CHECK(server.response.items == NULL && server.response.count == 0,
          "R21 setup: empty outbox");

    /* ---------- arbitrary prepare request ---------- */
    PaxosMessage msg = {0};
    msg.kind = PAXOS_PROPOSE_REQUEST;
    msg.from = any_peer();
    msg.to = any_peer();
    msg.session_id = nondet_paxos_int();
    msg.data.propose_request.n = nondet_paxos_int();

    /* ---------- pre-state snapshot ---------- */
    const PaxosServerAttribute pre = server.attribute;
    const bool pre_bits[3] = {
        proposer->responses[0], proposer->responses[1], proposer->responses[2],
    };
    const PaxosMessage pre_msg = msg;
    const bool grant = msg.data.propose_request.n > pre.n_p;

    /* ---------- one step of the real handler ---------- */
    PaxosSuccessors out;
    PaxosStatus status = paxos_message_handler(&server, &msg, &out);

    /* The handler takes const inputs: neither may change. */
    CHECK(server.attribute.n_p == pre.n_p && server.attribute.n_a == pre.n_a &&
          same_value(server.attribute.v_a, pre.v_a) &&
          same_value(server.attribute.agreed_value, pre.agreed_value) &&
          server.attribute.me == pre.me && server.attribute.peers == pre.peers &&
          server.attribute.peer_count == pre.peer_count &&
          server.attribute.timeout == pre.timeout,
          "R21 input node acceptor fields untouched");
    CHECK(server.attribute.proposer.responses == pre.proposer.responses &&
          server.attribute.proposer.responses_count == 3 &&
          server.attribute.proposer.responses[0] == pre_bits[0] &&
          server.attribute.proposer.responses[1] == pre_bits[1] &&
          server.attribute.proposer.responses[2] == pre_bits[2],
          "R21 input node response bits untouched");
    CHECK(server.response.items == NULL && server.response.count == 0,
          "R21 input node outbox untouched");
    CHECK(msg.kind == pre_msg.kind && msg.session_id == pre_msg.session_id &&
          msg.data.propose_request.n == pre_msg.data.propose_request.n &&
          same_text(msg.from, pre_msg.from) && same_text(msg.to, pre_msg.to),
          "R21 input message untouched");

#ifdef R21_NO_ALLOC_FAIL
    CHECK(status == PAXOS_OK, "R21 status is PAXOS_OK (allocation cannot fail)");
#else
    CHECK(status == PAXOS_OK || status == PAXOS_NO_MEMORY,
          "R21 status is PAXOS_OK or PAXOS_NO_MEMORY");
#endif

    if (status == PAXOS_OK) {
        CHECK(out.count == 1, "R21 exactly one successor");
        CHECK(!out.is_nil, "R21 successor list is not nil");

        const PaxosServer *next = &out.nodes[0];
        const PaxosServerAttribute *post = &next->attribute;
        const PaxosProposer *post_proposer = &post->proposer;

        /* H1, promise monotonicity */
        CHECK(post->n_p >= pre.n_p, "R21 H1 successor n_p >= pre n_p");
        if (grant) {
            CHECK(post->n_p == pre_msg.data.propose_request.n,
                  "R21 grant: successor n_p == msg.n");
        } else {
            CHECK(post->n_p == pre.n_p, "R21 reject: successor n_p == pre n_p");
        }

        /* outbox: exactly one reply */
        CHECK(next->response.count == 1, "R21 outbox has exactly one message");
        CHECK(next->response.items != NULL, "R21 outbox storage is non-NULL");
        const PaxosMessage *reply = &next->response.items[0];
        CHECK(reply->kind == PAXOS_PROPOSE_RESPONSE, "R21 reply kind is PROPOSE_RESPONSE");
        CHECK(same_text(reply->from, pre_msg.to), "R21 reply.from == msg.to");
        CHECK(same_text(reply->to, pre_msg.from), "R21 reply.to == msg.from");
        CHECK(reply->session_id == pre_msg.session_id, "R21 reply session id == msg session id");
        CHECK(reply->data.propose_response.ok == grant, "R21 reply.ok == (msg.n > pre n_p)");
        CHECK(reply->data.propose_response.n_p == pre.n_p, "R21 reply n_p equals pre-state n_p");
        CHECK(reply->data.propose_response.n_a == pre.n_a, "R21 reply n_a equals pre-state n_a");
        CHECK(same_value(reply->data.propose_response.v_a, pre.v_a),
              "R21 reply v_a equals pre-state v_a");

        /* frame: everything else is carried over */
        CHECK(post->n_a == pre.n_a, "R21 frame: n_a unchanged");
        CHECK(same_value(post->v_a, pre.v_a), "R21 frame: v_a unchanged");
        CHECK(same_value(post->agreed_value, pre.agreed_value),
              "R21 frame: agreed_value unchanged");
        CHECK(post->me == pre.me && post->peers == pre.peers &&
              post->peer_count == pre.peer_count && post->timeout == pre.timeout,
              "R21 frame: me, peers, timer unchanged");
        CHECK(post_proposer->n == pre.proposer.n, "R21 frame: proposer.n unchanged");
        CHECK(post_proposer->phase == pre.proposer.phase, "R21 frame: proposer.phase unchanged");
        CHECK(post_proposer->n_a_max == pre.proposer.n_a_max,
              "R21 frame: proposer.n_a_max unchanged");
        CHECK(same_value(post_proposer->value, pre.proposer.value),
              "R21 frame: proposer.value unchanged");
        CHECK(post_proposer->success_count == pre.proposer.success_count,
              "R21 frame: proposer.success_count unchanged");
        CHECK(post_proposer->response_count == pre.proposer.response_count,
              "R21 frame: proposer.response_count unchanged");
        CHECK(post_proposer->session_id == pre.proposer.session_id,
              "R21 frame: proposer.session_id unchanged");
        CHECK(same_value(post_proposer->initial_value, pre.proposer.initial_value),
              "R21 frame: proposer.initial_value unchanged");
        CHECK(post_proposer->responses_count == 3 && post_proposer->responses != NULL,
              "R21 frame: successor has three response bits");
        CHECK(post_proposer->responses != pre.proposer.responses,
              "R21 successor owns its own response bits");
        CHECK(post_proposer->responses[0] == pre_bits[0] &&
              post_proposer->responses[1] == pre_bits[1] &&
              post_proposer->responses[2] == pre_bits[2],
              "R21 frame: proposer.responses contents unchanged");

        /* the unused second slot owns nothing */
        CHECK(out.nodes[1].response.items == NULL &&
              out.nodes[1].attribute.proposer.responses == NULL,
              "R21 second successor slot owns no memory");
    } else {
        /* PAXOS_NO_MEMORY: no successor, and nothing left for the caller to
         * free.  The leak check below then proves nothing was leaked. */
        CHECK(out.count == 0, "R21 no-memory: no successor");
        CHECK(out.nodes[0].response.items == NULL &&
              out.nodes[0].attribute.proposer.responses == NULL &&
              out.nodes[1].response.items == NULL &&
              out.nodes[1].attribute.proposer.responses == NULL,
              "R21 no-memory: successor slots own no memory");
    }

    /* Release exactly what the API says the caller owns.  With
     * --memory-leak-check any object still allocated after this is reported. */
    paxos_successors_free(&out);
    paxos_server_free(&server);

    /* Reachability goals for the non-vacuity run (--cover cover). */
    COVER(status == PAXOS_OK && grant);
    COVER(status == PAXOS_OK && !grant);
    COVER(status == PAXOS_NO_MEMORY);
    COVER(status == PAXOS_OK && pre_msg.data.propose_request.n == pre.n_p);
    COVER(status == PAXOS_OK && grant && pre.v_a.kind == PAXOS_VALUE_STRING);
    COVER(status == PAXOS_OK && !grant && pre.v_a.kind == PAXOS_VALUE_NIL);
    COVER(status == PAXOS_OK && pre.n_a > pre.n_p);
    COVER(status == PAXOS_OK && pre_bits[0] && !pre_bits[1] && pre_bits[2]);
    COVER(status == PAXOS_OK && pre.me == 2 && !same_text(pre_msg.to, peers[2]));
    COVER(1);
    return 0;
}
