/* H11 (Q7): DecideRequest is broadcast once per successful round and is never
 * retransmitted by itself. A node outside the connected majority does not
 * learn, however long the single proposer keeps timing out; it learns only
 * through a complete new round after it is reachable again. */
#include "harness.h"

int main(void)
{
    Cluster c;
    h_init(&c, V("v1"), V(NULL), V(NULL));
    h_timer(&c, 0);
    h_run(&c, 2, PICK_FIRST);
    printf("round 1 with s3 unreachable: learned=%d, s3 agreed=%s, pending messages=%zu\n",
           h_learned_count(&c), vname(c.node[2].attribute.agreed_value), c.npool);
    CHECK(h_learned_count(&c) == 2 && c.npool == 0);

    enum { ROUNDS = 500 };
    for (int r = 0; r < ROUNDS; r++) {
        h_timer(&c, 0);
        h_run(&c, 2, PICK_FIRST);
    }
    bool never = c.node[2].attribute.agreed_value.kind == PAXOS_VALUE_NIL;
    printf("after %d more rounds of the single proposer (majority {s1,s2} always delivered): "
           "s3 agreed=%s, DecideRequests sent=%zu\n",
           ROUNDS, vname(c.node[2].attribute.agreed_value), c.sent[PAXOS_DECIDE_REQUEST]);

    /* s3 becomes reachable. Nothing is pending for it. */
    printf("s3 reachable again, before any timer: pending messages=%zu\n", c.npool);
    size_t before = c.sent[PAXOS_PROPOSE_REQUEST];
    h_timer(&c, 0);
    h_run(&c, -1, PICK_FIRST);
    printf("one more timer on s1 -> full new round (%zu new ProposeRequests): s3 agreed=%s\n",
           c.sent[PAXOS_PROPOSE_REQUEST] - before, vname(c.node[2].attribute.agreed_value));
    bool later = paxos_value_equals(c.node[2].attribute.agreed_value, V("v1"));
    printf("RESULT: node outside the majority never learns while unreachable: %s; "
           "learns only via a whole new round: %s\n",
           never ? "OBSERVED" : "not observed", later ? "OBSERVED" : "not observed");
    h_free(&c);
    return 0;
}
