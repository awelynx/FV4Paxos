/* H5 (Q5a/Q5b): after the quorum is reached the "waiting" successor keeps
 * success_count >= quorum, so the next answer of any kind, even a rejection,
 * makes it advance. Suspected: a DecideRequest sent on the strength of a
 * rejection, without a majority having accepted (b, v). */
#include "harness.h"

static long find_reply(const Cluster *c, int kind, int from, bool ok)
{
    for (size_t k = 0; k < c->npool; k++) {
        const PaxosMessage *m = &c->pool[k];
        if ((int)m->kind != kind || h_addr(m->from) != from) continue;
        bool flag = kind == PAXOS_PROPOSE_RESPONSE ? m->data.propose_response.ok
                                                   : m->data.accept_response.ok;
        if (flag == ok) return (long)k;
    }
    return -1;
}

int main(void)
{
    Cluster c;
    h_init(&c, V("v1"), V("v2"), V(NULL));
    int accepted_1_v1 = 0; /* nodes that answered AcceptRequest(1, v1) with ok */

    h_timer(&c, 0); /* s1: n = 1, v1 */
    h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 0, 0, CONSUME, PICK_FIRST);
    h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 0, 1, CONSUME, PICK_FIRST);
    h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 0, 2, KEEP, PICK_FIRST);    /* duplicate ...   */
    h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 0, 2, CONSUME, PICK_FIRST); /* ... is refused  */
    h_deliver_first(&c, PAXOS_PROPOSE_RESPONSE, 0, 0, CONSUME, PICK_LAST);
    size_t n = h_deliver_first(&c, PAXOS_PROPOSE_RESPONSE, 1, 0, CONSUME, PICK_LAST);
    printf("2nd promise: %zu successors, waiting one taken; phase=%s succ=%" PRId64 "\n", n,
           paxos_phase_name(c.node[0].attribute.proposer.phase),
           c.node[0].attribute.proposer.success_count);
    long index = find_reply(&c, PAXOS_PROPOSE_RESPONSE, 2, false);
    CHECK(index >= 0);
    n = h_deliver(&c, (size_t)index, CONSUME, PICK_LAST);
    printf("3rd answer is a rejection: %zu successor, phase=%s, AcceptRequests sent=%zu\n", n,
           paxos_phase_name(c.node[0].attribute.proposer.phase), c.sent[PAXOS_ACCEPT_REQUEST]);
    CHECK(c.node[0].attribute.proposer.phase == PAXOS_PHASE_ACCEPT);

    /* accept phase: s1 and s2 accept, s3 is made to refuse */
    for (int x = 0; x <= 1; x++) {
        h_deliver_first(&c, PAXOS_ACCEPT_REQUEST, 0, x, CONSUME, PICK_FIRST);
        index = find_reply(&c, PAXOS_ACCEPT_RESPONSE, x, true);
        CHECK(index >= 0);
        accepted_1_v1++;
        n = h_deliver(&c, (size_t)index, CONSUME, PICK_LAST);
    }
    printf("2nd accept-ok: %zu successors, waiting one taken; phase=%s DecideRequests sent=%zu\n",
           n, paxos_phase_name(c.node[0].attribute.proposer.phase), c.sent[PAXOS_DECIDE_REQUEST]);
    CHECK(c.sent[PAXOS_DECIDE_REQUEST] == 0);
    h_timer(&c, 1); /* s2 starts n = 2 and s3 promises it */
    h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 1, 2, CONSUME, PICK_FIRST);
    h_deliver_first(&c, PAXOS_ACCEPT_REQUEST, 0, 2, CONSUME, PICK_FIRST);
    index = find_reply(&c, PAXOS_ACCEPT_RESPONSE, 2, false);
    CHECK(index >= 0);
    n = h_deliver(&c, (size_t)index, CONSUME, PICK_LAST);
    long decide = h_find(&c, PAXOS_DECIDE_REQUEST, 0, -1, 0);
    CHECK(decide >= 0);
    printf("3rd answer is a rejection: %zu successor, phase=%s; sent: ", n,
           paxos_phase_name(c.node[0].attribute.proposer.phase));
    h_print_msg(&c.pool[decide]);
    printf("nodes that had accepted (1, v1) when the DecideRequest was sent: %d of 3\n",
           accepted_1_v1);
    bool certificate = accepted_1_v1 >= 2 &&
                       paxos_value_equals(c.pool[decide].data.decide_request.value, V("v1")) &&
                       c.node[0].attribute.proposer.n == 1;

    /* let everything finish, including s2's competing round */
    h_run(&c, -1, PICK_FIRST);
    h_print_nodes(&c);
    bool agree = h_learned_count(&c) == 3;
    for (int i = 0; i < 3; i++) {
        agree = agree && paxos_value_equals(c.node[i].attribute.agreed_value, V("v1"));
    }
    printf("RESULT: advance triggered by a rejection: OBSERVED (both phases); DecideRequest "
           "without certificate: %s; all learned v1 afterwards: %s\n",
           certificate ? "NOT observed" : "OBSERVED", agree ? "yes" : "no");
    h_free(&c);
    return 0;
}
