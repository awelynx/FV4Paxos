/*
 * R24: single-step contract of the proposer for PAXOS_PROPOSE_RESPONSE and
 * PAXOS_ACCEPT_RESPONSE (handle_reply and advance_proposer in c1/paxos.c).
 *
 * One call of the real paxos_message_handler on an arbitrary node
 * (contract.h, assumptions C1..C5) and an arbitrary reply:
 *   kind      PROPOSE_RESPONSE or ACCEPT_RESPONSE
 *   from      one of the three peers, or "s9" (right length, not a peer),
 *             or "s" (wrong length)                         (ASSUME D1)
 *   to        any peer (the handler never reads it)
 *   session   arbitrary int64
 *   payload   ok arbitrary; n_p, n_a arbitrary int64; v_a nil / "v1" / "v2"
 *
 * The contract is stated in the form the code has:
 *   - counters move by next_int, which wraps INT64_MAX to INT64_MIN;
 *   - the proposer advances when the NEW success_count is >= 2;
 *   - the "keep waiting" successor is dropped when the NEW response_count
 *     is == 3.
 *
 * Build switches (besides those of contract.h)
 *   -DR24_INVARIANTS  assume the two counter invariants that
 *                     paxos_schedule_consistent also checks:
 *                       I1  response_count == number of set bits   (ASSUME D2)
 *                       I2  0 <= success_count <= response_count   (ASSUME D3)
 *   -DR24_NARRATIVE   additionally assert the plain-language reading:
 *                       N1  response_count increases by exactly one
 *                       N2  with a majority, the waiting successor exists
 *                           exactly when the new response_count < 3
 *                       N3  the new success_count that triggers the advance
 *                           is 2 or 3
 *                     These need I1 and I2; without -DR24_INVARIANTS they are
 *                     expected to FAIL (run r24_narrative_noinv).
 *   Always asserted:    P   if the pre-state satisfies I1 and I2, so does
 *                           every successor.
 */
#include "contract.h"

static bool counters_consistent(PaxosInt response_count, PaxosInt success_count,
                                bool b0, bool b1, bool b2)
{
    PaxosInt seen = (PaxosInt)b0 + (PaxosInt)b1 + (PaxosInt)b2;
    return response_count == seen && success_count >= 0 && success_count <= seen;
}

static bool node_consistent(const PaxosServer *node)
{
    const PaxosProposer *p = &node->attribute.proposer;
    return counters_consistent(p->response_count, p->success_count, p->responses[0],
                               p->responses[1], p->responses[2]);
}

/* message i of the broadcast that follows a majority */
static bool request_matches(const PaxosMessage *m, size_t i, bool preparing, const Snapshot *pre,
                            PaxosValue value)
{
    if (!same_text(m->from, peers[pre->attr.me]) || !same_text(m->to, peers[i]) ||
        m->session_id != pre->attr.proposer.session_id) {
        return false;
    }
    if (preparing) {
        return m->kind == PAXOS_ACCEPT_REQUEST &&
               m->data.accept_request.n == pre->attr.proposer.n &&
               same_value(m->data.accept_request.value, value);
    }
    return m->kind == PAXOS_DECIDE_REQUEST && same_value(m->data.decide_request.value, value);
}

int main(void)
{
    PaxosServer server;
    arbitrary_server(&server);

#ifdef R24_INVARIANTS
    {
        const PaxosProposer *p = &server.attribute.proposer;
        PaxosInt seen = (PaxosInt)p->responses[0] + (PaxosInt)p->responses[1] +
                        (PaxosInt)p->responses[2];
        __CPROVER_assume(p->response_count == seen);                          /* ASSUME D2 (I1) */
        __CPROVER_assume(p->success_count >= 0 && p->success_count <= seen);  /* ASSUME D3 (I2) */
    }
#endif

    /* ---------- arbitrary reply ---------- */
    const bool preparing = nondet_bool();
    unsigned char sender = nondet_uchar();
    __CPROVER_assume(sender < 5); /* ASSUME D1 */
    const bool is_peer = sender < 3;

    PaxosMessage msg = {0};
    msg.kind = preparing ? PAXOS_PROPOSE_RESPONSE : PAXOS_ACCEPT_RESPONSE;
    if (is_peer) {
        msg.from = peers[sender];
    } else if (sender == 3) {
        msg.from = (PaxosAddress){"s9", 2};
    } else {
        msg.from = (PaxosAddress){"s", 1};
    }
    msg.to = any_peer();
    msg.session_id = nondet_paxos_int();
    const bool ok = nondet_bool();
    const PaxosInt reply_n_a = nondet_paxos_int();
    const PaxosValue reply_v_a = any_value();
    if (preparing) {
        msg.data.propose_response.ok = ok;
        msg.data.propose_response.n_p = nondet_paxos_int();
        msg.data.propose_response.n_a = reply_n_a;
        msg.data.propose_response.v_a = reply_v_a;
    } else {
        msg.data.accept_response.ok = ok;
        msg.data.accept_response.n_p = nondet_paxos_int();
    }

    /* ---------- pre-state ---------- */
    const Snapshot pre = snapshot_of(&server);
    const PaxosMessage pre_msg = msg;
    const PaxosProposer *old = &pre.attr.proposer;
    const bool pre_consistent = counters_consistent(old->response_count, old->success_count,
                                                    pre.bits[0], pre.bits[1], pre.bits[2]);
    const PaxosPhase expected_phase = preparing ? PAXOS_PHASE_PROPOSE : PAXOS_PHASE_ACCEPT;
    const bool relevant = old->phase == expected_phase && msg.session_id == old->session_id;

    /* what the contract predicts when the reply is counted */
    const PaxosInt new_response = wrapping_next(old->response_count);
    const PaxosInt new_success = ok ? wrapping_next(old->success_count) : old->success_count;
    const bool adopt = preparing && ok && reply_n_a > old->n_a_max;
    const PaxosInt new_n_a_max = adopt ? reply_n_a : old->n_a_max;
    const PaxosValue new_value = adopt ? reply_v_a : old->value;
    const bool advance = new_success >= 2;
    const bool keep = !advance || new_response != 3;

    /* ---------- one step of the real handler ---------- */
    PaxosSuccessors out;
    PaxosStatus status = paxos_message_handler(&server, &msg, &out);

    CHECK(input_untouched(&server, &pre), "R24 input node untouched");
    CHECK(message_same(&msg, &pre_msg), "R24 input message untouched");
    CHECK(!out.is_nil, "R24 successor list is never the nil list");

    bool counted = false; /* the reply was a new, relevant reply from a peer */

    if (status == PAXOS_NO_MEMORY) {
        CHECK(ALLOC_MAY_FAIL, "R24 PAXOS_NO_MEMORY only when allocation may fail");
        CHECK(out.count == 0 && owns_nothing(&out.nodes[0]) && owns_nothing(&out.nodes[1]),
              "R24 no-memory: no successor, nothing to free");
    } else if (!relevant) {
        CHECK(status == PAXOS_OK, "R24 wrong phase or session: PAXOS_OK");
        CHECK(out.count == 1 && unchanged_copy(&out.nodes[0], &pre) && owns_nothing(&out.nodes[1]),
              "R24 wrong phase or session: one unchanged successor, no message");
    } else if (!is_peer) {
        CHECK(status == PAXOS_PANIC, "R24 sender is not a peer: PAXOS_PANIC");
        CHECK(out.count == 0 && owns_nothing(&out.nodes[0]) && owns_nothing(&out.nodes[1]),
              "R24 sender is not a peer: no successor, nothing to free");
    } else if (pre.bits[sender]) {
        CHECK(status == PAXOS_OK, "R24 duplicate reply: PAXOS_OK");
        CHECK(out.count == 1 && unchanged_copy(&out.nodes[0], &pre) && owns_nothing(&out.nodes[1]),
              "R24 duplicate reply: one unchanged successor, no message");
    } else {
        counted = true;
        CHECK(status == PAXOS_OK, "R24 counted reply: PAXOS_OK");
        CHECK(out.count == (size_t)advance + (size_t)keep,
              "R24 counted reply: successor count is advance + keep");

        if (status == PAXOS_OK && advance && out.count >= 1) {
            const PaxosServer *moved = &out.nodes[0];
            const PaxosProposer *p = &moved->attribute.proposer;
            CHECK(p->phase == (preparing ? PAXOS_PHASE_ACCEPT : PAXOS_PHASE_DECIDE),
                  "R24 advance: next phase");
            CHECK(p->response_count == 0 && p->success_count == 0 &&
                  bits_are(p, false, false, false),
                  "R24 advance: counters and bits cleared");
            CHECK(p->n_a_max == new_n_a_max && same_value(p->value, new_value),
                  "R24 advance: n_a_max and value as after counting the reply");
            CHECK(p->n == old->n && p->session_id == old->session_id &&
                  same_value(p->initial_value, old->initial_value),
                  "R24 advance: n, session id, initial value unchanged");
            CHECK(acceptor_same(&moved->attribute, &pre) && identity_same(&moved->attribute, &pre),
                  "R24 advance: acceptor fields, me, peers, timer unchanged");
            CHECK(p->responses != old->responses, "R24 advance: successor owns its own bits");
            CHECK(moved->response.count == 3 && moved->response.items != NULL,
                  "R24 advance: exactly three outgoing messages");
            if (moved->response.count == 3 && moved->response.items != NULL) {
                CHECK(request_matches(&moved->response.items[0], 0, preparing, &pre, new_value) &&
                      request_matches(&moved->response.items[1], 1, preparing, &pre, new_value) &&
                      request_matches(&moved->response.items[2], 2, preparing, &pre, new_value),
                      "R24 advance: one request per peer with the session id, n and value");
            }
        }
        if (status == PAXOS_OK && keep && out.count == (size_t)advance + 1) {
            const PaxosServer *waiting = &out.nodes[advance ? 1 : 0];
            const PaxosProposer *p = &waiting->attribute.proposer;
            CHECK(p->phase == old->phase, "R24 waiting: phase unchanged");
            CHECK(p->response_count == new_response, "R24 waiting: response_count is next_int(old)");
            CHECK(bits_are(p, pre.bits[0] || sender == 0, pre.bits[1] || sender == 1,
                           pre.bits[2] || sender == 2),
                  "R24 waiting: the sender's bit is set, the others are unchanged");
            CHECK(p->success_count == new_success,
                  "R24 waiting: success_count moves only when the reply is ok");
            CHECK(p->n_a_max == new_n_a_max && same_value(p->value, new_value),
                  "R24 waiting: value and n_a_max replaced exactly when prepare, ok, n_a > old n_a_max");
            CHECK(p->n == old->n && p->session_id == old->session_id &&
                  same_value(p->initial_value, old->initial_value),
                  "R24 waiting: n, session id, initial value unchanged");
            CHECK(acceptor_same(&waiting->attribute, &pre) && identity_same(&waiting->attribute, &pre),
                  "R24 waiting: acceptor fields, me, peers, timer unchanged");
            CHECK(p->responses != old->responses, "R24 waiting: successor owns its own bits");
            CHECK(waiting->response.items == NULL && waiting->response.count == 0,
                  "R24 waiting: no outgoing message");
        }
        if (!(advance && keep)) {
            CHECK(out.count == 2 || owns_nothing(&out.nodes[1]),
                  "R24 counted reply: an unused second slot owns no memory");
        }

#ifdef R24_NARRATIVE
        CHECK(old->response_count != INT64_MAX && new_response == old->response_count + 1,
              "R24 N1 response_count increases by exactly one");
        CHECK(!advance || (keep == (new_response < 3)),
              "R24 N2 with a majority the waiting successor exists exactly when response_count < 3");
        CHECK(!advance || new_success == 2 || new_success == 3,
              "R24 N3 the success_count that triggers the advance is 2 or 3");
#endif
    }

    /* P: the handler preserves the counter invariants I1 and I2 */
    if (status == PAXOS_OK && pre_consistent) {
        CHECK(out.count < 1 || node_consistent(&out.nodes[0]),
              "R24 P first successor satisfies I1 and I2 when the pre-state does");
        CHECK(out.count < 2 || node_consistent(&out.nodes[1]),
              "R24 P second successor satisfies I1 and I2 when the pre-state does");
    }

    paxos_successors_free(&out);
    paxos_server_free(&server);

    /* ---------- reachability goals ---------- */
    COVER(status == PAXOS_OK && !relevant && old->phase != expected_phase);
    COVER(status == PAXOS_OK && !relevant && old->phase == expected_phase);
    COVER(status == PAXOS_PANIC && sender == 3);
    COVER(status == PAXOS_PANIC && sender == 4);
    COVER(status == PAXOS_OK && relevant && is_peer && !counted);
    COVER(status == PAXOS_OK && counted && !advance);
    COVER(status == PAXOS_OK && counted && !advance && !ok);
    COVER(status == PAXOS_OK && counted && advance && keep && preparing);
    COVER(status == PAXOS_OK && counted && advance && !keep && preparing);
    COVER(status == PAXOS_OK && counted && advance && keep && !preparing);
    COVER(status == PAXOS_OK && counted && advance && !keep && !preparing);
    COVER(status == PAXOS_OK && counted && adopt);
    COVER(status == PAXOS_OK && counted && preparing && ok && !adopt);
    COVER(status == PAXOS_OK && counted && advance && !ok);
    COVER(status == PAXOS_OK && counted && pre_consistent && advance && new_success == 3);
    COVER(status == PAXOS_OK && counted && old->response_count == INT64_MAX);
    COVER(status == PAXOS_NO_MEMORY && relevant && is_peer);
    /* a stale reply from a non-peer is ignored, it does not panic */
    COVER(status == PAXOS_OK && !relevant && !is_peer);
    COVER(1);
    return 0;
}
