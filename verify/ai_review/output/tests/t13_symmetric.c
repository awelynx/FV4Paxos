/* H13 (Q8): proposal numbers carry no node id (n = n_p + 1). Two proposers
 * that time out together pick the same n. With s3 unreachable, each one
 * promises to itself first and then refuses the other's equal number, so
 * neither reaches a quorum, round after round, even though no timer
 * interrupts a round and every s1<->s2 message is delivered. */
#include "harness.h"

int main(void)
{
    enum { ROUNDS = 1000 };
    Cluster c;
    h_init(&c, V("v1"), V("v2"), V(NULL));
    bool always_equal = true;
    for (int r = 1; r <= ROUNDS; r++) {
        h_timer(&c, 0);
        h_timer(&c, 1);
        always_equal = always_equal &&
                       c.node[0].attribute.proposer.n == c.node[1].attribute.proposer.n;
        h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 0, 0, CONSUME, PICK_FIRST);
        h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 1, 1, CONSUME, PICK_FIRST);
        h_run(&c, 2, PICK_FIRST); /* the round runs to completion before the next timers */
        if (r <= 2 || r == ROUNDS) {
            printf("after round %d:\n", r);
            h_print_nodes(&c);
        }
    }
    printf("rounds=%d same n on both proposers in every round=%d AcceptRequests sent=%zu "
           "learned=%d\n", ROUNDS, always_equal, c.sent[PAXOS_ACCEPT_REQUEST], h_learned_count(&c));
    bool livelock = always_equal && c.sent[PAXOS_ACCEPT_REQUEST] == 0 && h_learned_count(&c) == 0;
    h_free(&c);

    /* Control 1: the same order with s3 reachable. */
    Cluster d;
    h_init(&d, V("v1"), V("v2"), V(NULL));
    h_timer(&d, 0);
    h_timer(&d, 1);
    h_deliver_first(&d, PAXOS_PROPOSE_REQUEST, 0, 0, CONSUME, PICK_FIRST);
    h_deliver_first(&d, PAXOS_PROPOSE_REQUEST, 1, 1, CONSUME, PICK_FIRST);
    h_run(&d, -1, PICK_FIRST);
    printf("control 1 (s3 reachable, same order): learned=%d value=%s\n", h_learned_count(&d),
           vname(d.node[0].attribute.agreed_value));
    h_free(&d);

    /* Control 2: s3 unreachable but only s1 times out. */
    Cluster e;
    h_init(&e, V("v1"), V("v2"), V(NULL));
    h_timer(&e, 0);
    h_run(&e, 2, PICK_FIRST);
    printf("control 2 (s3 unreachable, single proposer): learned=%d\n", h_learned_count(&e));
    h_free(&e);

    printf("RESULT: equal-number livelock between two proposers for %d rounds: %s\n", ROUNDS,
           livelock ? "OBSERVED" : "not observed");
    return 0;
}
