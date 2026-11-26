/* H9 (Q7): an acceptor answers a duplicated ProposeRequest(n) with ok=false
 * (the test is n > n_p), and the proposer keeps only the first answer per
 * sender. A scheduler that duplicates the request and delivers the "false"
 * answer first makes every round of a single proposer fail, although every
 * message is delivered and nothing is dropped. */
#include "harness.h"

static long reject_index(const Cluster *c, int from)
{
    for (size_t k = 0; k < c->npool; k++) {
        const PaxosMessage *m = &c->pool[k];
        if (m->kind == PAXOS_PROPOSE_RESPONSE && h_addr(m->from) == from &&
            !m->data.propose_response.ok) {
            return (long)k;
        }
    }
    return -1;
}

int main(void)
{
    enum { ROUNDS = 1000 };
    Cluster c;
    h_init(&c, V("v1"), V(NULL), V(NULL));
    for (int r = 1; r <= ROUNDS; r++) {
        h_timer(&c, 0);
        h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 0, 0, CONSUME, PICK_FIRST);
        for (int x = 1; x <= 2; x++) {
            h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 0, x, KEEP, PICK_FIRST);    /* ok=true  */
            h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 0, x, CONSUME, PICK_FIRST); /* ok=false */
            long index = reject_index(&c, x);
            CHECK(index >= 0);
            h_deliver(&c, (size_t)index, CONSUME, PICK_FIRST); /* the rejection arrives first */
        }
        if (r == 1) {
            printf("round 1, replies still pending after the rejections were delivered:\n");
            for (size_t k = 0; k < c.npool; k++) {
                printf("  ");
                h_print_msg(&c.pool[k]);
            }
        }
        h_run(&c, -1, PICK_FIRST); /* everything else is delivered too */
        CHECK(c.npool == 0);
        if (r == 1 || r == ROUNDS) {
            printf("after round %d:\n", r);
            h_print_nodes(&c);
        }
    }
    printf("rounds=%d dropped=%zu delivered=%zu AcceptRequests sent=%zu DecideRequests sent=%zu "
           "learned=%d\n",
           ROUNDS, c.dropped, c.delivered, c.sent[PAXOS_ACCEPT_REQUEST],
           c.sent[PAXOS_DECIDE_REQUEST], h_learned_count(&c));
    bool stuck = h_learned_count(&c) == 0 && c.sent[PAXOS_ACCEPT_REQUEST] == 0 && c.dropped == 0;
    h_free(&c);

    /* Control: the same schedule without the duplication decides in one round. */
    Cluster d;
    h_init(&d, V("v1"), V(NULL), V(NULL));
    h_timer(&d, 0);
    h_run(&d, -1, PICK_FIRST);
    printf("control without duplication: learned=%d after 1 round\n", h_learned_count(&d));
    CHECK(h_learned_count(&d) == 3);
    h_free(&d);

    printf("RESULT: single proposer, no drops, all messages delivered, no node learns in %d "
           "rounds: %s\n", ROUNDS, stuck ? "OBSERVED" : "not observed");
    return 0;
}
