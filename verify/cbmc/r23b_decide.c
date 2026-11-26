/*
 * R23b: single-step contract for PAXOS_DECIDE_REQUEST.
 * One call of the real paxos_message_handler on an arbitrary node
 * (contract.h, assumptions C1..C5) and an arbitrary decide request:
 * from/to any of the three peers, session id arbitrary int64, value
 * nil / "v1" / "v2".  No harness-specific assumption.
 */
#include "contract.h"

int main(void)
{
    PaxosServer server;
    arbitrary_server(&server);

    PaxosMessage msg = {0};
    msg.kind = PAXOS_DECIDE_REQUEST;
    msg.from = any_peer();
    msg.to = any_peer();
    msg.session_id = nondet_paxos_int();
    msg.data.decide_request.value = any_value();

    const Snapshot pre = snapshot_of(&server);
    const PaxosMessage pre_msg = msg;
    const PaxosValue value = msg.data.decide_request.value;

    PaxosSuccessors out;
    PaxosStatus status = paxos_message_handler(&server, &msg, &out);

    CHECK(input_untouched(&server, &pre), "R23b input node untouched");
    CHECK(message_same(&msg, &pre_msg) && same_value(msg.data.decide_request.value, value),
          "R23b input message untouched");
    CHECK(status == PAXOS_OK || (ALLOC_MAY_FAIL && status == PAXOS_NO_MEMORY),
          "R23b status is PAXOS_OK (or PAXOS_NO_MEMORY when allocation may fail)");

    if (status == PAXOS_OK) {
        CHECK(out.count == 1 && !out.is_nil, "R23b exactly one successor");
        const PaxosServer *next = &out.nodes[0];
        const PaxosServerAttribute *post = &next->attribute;

        CHECK(same_value(post->agreed_value, value), "R23b agreed_value == msg.value");
        CHECK(same_value(post->v_a, value), "R23b v_a == msg.value");
        CHECK(post->n_p == pre.attr.n_p && post->n_a == pre.attr.n_a,
              "R23b frame: n_p and n_a unchanged");
        CHECK(proposer_same(post, &pre), "R23b frame: all proposer fields unchanged");
        CHECK(identity_same(post, &pre), "R23b frame: me, peers, timer unchanged");
        CHECK(next->response.items == NULL && next->response.count == 0,
              "R23b no outgoing message");
        CHECK(post->proposer.responses != pre.attr.proposer.responses,
              "R23b successor owns its own response bits");
        CHECK(owns_nothing(&out.nodes[1]), "R23b second successor slot owns no memory");
    } else {
        CHECK(out.count == 0 && owns_nothing(&out.nodes[0]) && owns_nothing(&out.nodes[1]),
              "R23b no-memory: no successor, nothing to free");
    }

    paxos_successors_free(&out);
    paxos_server_free(&server);

    COVER(status == PAXOS_OK);
    COVER(status == PAXOS_NO_MEMORY);
    COVER(status == PAXOS_OK && value.kind == PAXOS_VALUE_NIL);
    /* the handler overwrites an already agreed, different value */
    COVER(status == PAXOS_OK && pre.attr.agreed_value.kind == PAXOS_VALUE_STRING &&
          value.kind == PAXOS_VALUE_STRING && !same_value(value, pre.attr.agreed_value));
    COVER(1);
    return 0;
}
