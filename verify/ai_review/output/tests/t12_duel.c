/* H12 (Q8): duelling proposers. s1 and s2 alternate; each new prepare is
 * delivered before the other's AcceptRequests. Nothing is dropped, nothing is
 * duplicated, every message is eventually delivered, nobody ever learns. */
#include "harness.h"

int main(void)
{
    enum { ITERATIONS = 2000 };
    Cluster c;
    h_init(&c, V("v1"), V("v2"), V(NULL));
    for (int r = 1; r <= ITERATIONS; r++) {
        int a = (r % 2 == 1) ? 0 : 1; /* this iteration's proposer */
        h_timer(&c, a);
        h_deliver_kind(&c, PAXOS_PROPOSE_REQUEST, PICK_FIRST);
        h_deliver_kind(&c, PAXOS_PROPOSE_RESPONSE, PICK_FIRST); /* a sends AcceptRequests */
        /* now the other proposer's older AcceptRequests arrive and are refused */
        long index;
        while ((index = h_find(&c, PAXOS_ACCEPT_REQUEST, 1 - a, -1, 0)) >= 0) {
            h_deliver(&c, (size_t)index, CONSUME, PICK_FIRST);
        }
        h_deliver_kind(&c, PAXOS_ACCEPT_RESPONSE, PICK_FIRST);
        CHECK(h_learned_count(&c) == 0);
        CHECK(c.npool == 3); /* only a's three AcceptRequests are in flight */
        if (r <= 3 || r == ITERATIONS) {
            printf("iteration %d (proposer s%d): n=%" PRId64 "  n_p on s1/s2/s3 = %" PRId64
                   "/%" PRId64 "/%" PRId64 "\n",
                   r, a + 1, c.node[a].attribute.proposer.n, c.node[0].attribute.n_p,
                   c.node[1].attribute.n_p, c.node[2].attribute.n_p);
        }
    }
    printf("iterations=%d dropped=%zu delivered=%zu AcceptRequests sent=%zu "
           "DecideRequests sent=%zu learned=%d\n",
           ITERATIONS, c.dropped, c.delivered, c.sent[PAXOS_ACCEPT_REQUEST],
           c.sent[PAXOS_DECIDE_REQUEST], h_learned_count(&c));
    bool livelock = h_learned_count(&c) == 0 && c.sent[PAXOS_DECIDE_REQUEST] == 0 && c.dropped == 0;
    printf("RESULT: duelling-proposer livelock for %d iterations: %s\n", ITERATIONS,
           livelock ? "OBSERVED" : "not observed");
    h_free(&c);
    return 0;
}
