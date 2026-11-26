/* H15: paxos_server_equals() does not compare agreed_value or the proposer's
 * session_id, while paxos_server_hash() covers both. Two states that the
 * properties must tell apart (learned / not learned) compare equal. */
#include "harness.h"

int main(void)
{
    Cluster c;
    h_init(&c, V("v1"), V(NULL), V(NULL));
    h_timer(&c, 0);
    /* run the round, but hold back the DecideRequest for s2 */
    for (;;) {
        long index = -1;
        for (size_t k = 0; k < c.npool; k++) {
            if (!(c.pool[k].kind == PAXOS_DECIDE_REQUEST && h_addr(c.pool[k].to) == 1)) {
                index = (long)k;
                break;
            }
        }
        if (index < 0) break;
        h_deliver(&c, (size_t)index, CONSUME, PICK_FIRST);
    }
    CHECK(c.npool == 1);
    PaxosServer before;
    CHECK(paxos_server_copy(&c.node[1], &before) == PAXOS_OK);
    h_deliver(&c, 0, CONSUME, PICK_FIRST);

    bool equal = false;
    CHECK(paxos_server_equals(&before, &c.node[1], &equal) == PAXOS_OK);
    printf("s2 before DecideRequest: agreed=%s v_a=%s n_a=%" PRId64 "\n",
           vname(before.attribute.agreed_value), vname(before.attribute.v_a), before.attribute.n_a);
    printf("s2 after  DecideRequest: agreed=%s v_a=%s n_a=%" PRId64 "\n",
           vname(c.node[1].attribute.agreed_value), vname(c.node[1].attribute.v_a),
           c.node[1].attribute.n_a);
    printf("paxos_server_equals(before, after) = %d ; hashes %016" PRIx64 " vs %016" PRIx64 "\n",
           equal, paxos_server_hash(&before), paxos_server_hash(&c.node[1]));
    bool agreed_ignored = equal && paxos_server_hash(&before) != paxos_server_hash(&c.node[1]);
    paxos_server_free(&before);

    /* session_id: fire the timer twice with nothing delivered in between */
    Cluster d;
    h_init(&d, V("v1"), V(NULL), V(NULL));
    h_timer(&d, 0);
    PaxosServer first;
    CHECK(paxos_server_copy(&d.node[0], &first) == PAXOS_OK);
    h_timer(&d, 0);
    CHECK(paxos_server_equals(&first, &d.node[0], &equal) == PAXOS_OK);
    printf("s1 after 1 timer: n=%" PRId64 " session=%" PRId64 "; after 2 timers: n=%" PRId64
           " session=%" PRId64 "; equals=%d; hashes equal=%d\n",
           first.attribute.proposer.n, first.attribute.proposer.session_id,
           d.node[0].attribute.proposer.n, d.node[0].attribute.proposer.session_id, equal,
           paxos_server_hash(&first) == paxos_server_hash(&d.node[0]));
    bool session_ignored = equal && first.attribute.proposer.session_id !=
                                        d.node[0].attribute.proposer.session_id;
    /* the two states react differently to the same message */
    PaxosMessage reply = {.kind = PAXOS_PROPOSE_RESPONSE, .from = h_peers[1], .to = h_peers[0],
                          .session_id = 1};
    reply.data.propose_response.ok = true;
    PaxosSuccessors s1, s2;
    CHECK(paxos_message_handler(&first, &reply, &s1) == PAXOS_OK);
    CHECK(paxos_message_handler(&d.node[0], &reply, &s2) == PAXOS_OK);
    printf("same session-1 promise delivered to both: success_count %" PRId64 " vs %" PRId64 "\n",
           s1.nodes[0].attribute.proposer.success_count,
           s2.nodes[0].attribute.proposer.success_count);
    paxos_successors_free(&s1);
    paxos_successors_free(&s2);
    paxos_server_free(&first);

    /* message equality ignores n_p of a ProposeResponse, the hash does not */
    PaxosMessage m1 = reply, m2 = reply;
    m1.data.propose_response.n_p = 1;
    m2.data.propose_response.n_p = 9;
    printf("ProposeResponse n_p=1 vs n_p=9: equals=%d hashes equal=%d\n",
           paxos_message_equals(&m1, &m2), paxos_message_hash(&m1) == paxos_message_hash(&m2));

    printf("RESULT: equals ignores agreed_value: %s; equals ignores session_id: %s\n",
           agreed_ignored ? "OBSERVED" : "not observed",
           session_ignored ? "OBSERVED" : "not observed");
    h_free(&c);
    h_free(&d);
    return 0;
}
