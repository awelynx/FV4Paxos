/*
 * R23a: single-step contract of the acceptor for PAXOS_ACCEPT_REQUEST.
 * One call of the real paxos_message_handler on an arbitrary node
 * (contract.h, assumptions C1..C5) and an arbitrary accept request:
 * from/to any of the three peers, n and session id arbitrary int64, value
 * nil / "v1" / "v2".  No harness-specific assumption.
 */
#include "contract.h"

int main(void)
{
    PaxosServer server;
    arbitrary_server(&server);

    PaxosMessage msg = {0};
    msg.kind = PAXOS_ACCEPT_REQUEST;
    msg.from = any_peer();
    msg.to = any_peer();
    msg.session_id = nondet_paxos_int();
    msg.data.accept_request.n = nondet_paxos_int();
    msg.data.accept_request.value = any_value();

    const Snapshot pre = snapshot_of(&server);
    const PaxosMessage pre_msg = msg;
    const PaxosInt n = msg.data.accept_request.n;
    const PaxosValue value = msg.data.accept_request.value;
    const bool grant = n >= pre.attr.n_p;

    PaxosSuccessors out;
    PaxosStatus status = paxos_message_handler(&server, &msg, &out);

    CHECK(input_untouched(&server, &pre), "R23a input node untouched");
    CHECK(message_same(&msg, &pre_msg) && msg.data.accept_request.n == n &&
          same_value(msg.data.accept_request.value, value),
          "R23a input message untouched");
    CHECK(status == PAXOS_OK || (ALLOC_MAY_FAIL && status == PAXOS_NO_MEMORY),
          "R23a status is PAXOS_OK (or PAXOS_NO_MEMORY when allocation may fail)");

    if (status == PAXOS_OK) {
        CHECK(out.count == 1 && !out.is_nil, "R23a exactly one successor");
        const PaxosServer *next = &out.nodes[0];
        const PaxosServerAttribute *post = &next->attribute;

        CHECK(post->n_p >= pre.attr.n_p, "R23a n_p never decreases");
        if (grant) {
            CHECK(post->n_p == n, "R23a grant: n_p == msg.n");
            CHECK(post->n_a == n, "R23a grant: n_a == msg.n");
            CHECK(same_value(post->v_a, value), "R23a grant: v_a == msg.value");
        } else {
            CHECK(post->n_p == pre.attr.n_p && post->n_a == pre.attr.n_a &&
                  same_value(post->v_a, pre.attr.v_a),
                  "R23a reject: n_p, n_a, v_a unchanged");
        }

        CHECK(next->response.count == 1 && next->response.items != NULL,
              "R23a outbox has exactly one message");
        const PaxosMessage *reply = &next->response.items[0];
        CHECK(reply->kind == PAXOS_ACCEPT_RESPONSE, "R23a reply kind is ACCEPT_RESPONSE");
        CHECK(same_text(reply->from, pre_msg.to) && same_text(reply->to, pre_msg.from),
              "R23a reply goes from msg.to to msg.from");
        CHECK(reply->session_id == pre_msg.session_id, "R23a reply session id == msg session id");
        CHECK(reply->data.accept_response.ok == grant, "R23a reply.ok == (msg.n >= pre n_p)");
        CHECK(reply->data.accept_response.n_p == pre.attr.n_p,
              "R23a reply n_p equals pre-state n_p");

        CHECK(same_value(post->agreed_value, pre.attr.agreed_value),
              "R23a frame: agreed_value unchanged");
        CHECK(proposer_same(post, &pre), "R23a frame: all proposer fields unchanged");
        CHECK(identity_same(post, &pre), "R23a frame: me, peers, timer unchanged");
        CHECK(post->proposer.responses != pre.attr.proposer.responses,
              "R23a successor owns its own response bits");
        CHECK(owns_nothing(&out.nodes[1]), "R23a second successor slot owns no memory");
    } else {
        CHECK(out.count == 0 && owns_nothing(&out.nodes[0]) && owns_nothing(&out.nodes[1]),
              "R23a no-memory: no successor, nothing to free");
    }

    paxos_successors_free(&out);
    paxos_server_free(&server);

    COVER(status == PAXOS_OK && grant && n > pre.attr.n_p);
    COVER(status == PAXOS_OK && grant && n == pre.attr.n_p);
    COVER(status == PAXOS_OK && !grant);
    COVER(status == PAXOS_NO_MEMORY);
    COVER(status == PAXOS_OK && grant && value.kind == PAXOS_VALUE_STRING &&
          pre.attr.v_a.kind == PAXOS_VALUE_STRING && !same_value(value, pre.attr.v_a));
    COVER(status == PAXOS_OK && grant && pre.attr.agreed_value.kind != PAXOS_VALUE_NIL);
    COVER(1);
    return 0;
}
