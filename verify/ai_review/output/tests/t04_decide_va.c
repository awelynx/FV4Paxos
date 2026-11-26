/* H4: the DecideRequest handler writes v_a but not n_a. An acceptor can end
 * up advertising a pair (n_a, v_a) that it never accepted and that no
 * AcceptRequest ever carried. */
#include "harness.h"

int main(void)
{
    Cluster c;
    h_init(&c, V("v1"), V("v2"), V(NULL));

    /* s2 runs proposal 1 with v2; only s3 accepts it. */
    h_timer(&c, 1);
    h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 1, 0, CONSUME, PICK_FIRST); /* s1.n_p = 1 */
    h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 1, 1, CONSUME, PICK_FIRST);
    h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 1, 2, CONSUME, PICK_FIRST);
    h_deliver_first(&c, PAXOS_PROPOSE_RESPONSE, 1, 1, CONSUME, PICK_FIRST);
    h_deliver_first(&c, PAXOS_PROPOSE_RESPONSE, 2, 1, CONSUME, PICK_FIRST); /* s2 advances */
    h_deliver_first(&c, PAXOS_ACCEPT_REQUEST, 1, 2, CONSUME, PICK_FIRST);   /* s3 accepts (1,v2) */
    printf("s3 after accepting proposal 1: n_a=%" PRId64 " v_a=%s\n", c.node[2].attribute.n_a,
           vname(c.node[2].attribute.v_a));
    CHECK(c.node[2].attribute.n_a == 1 && paxos_value_equals(c.node[2].attribute.v_a, V("v2")));

    /* s1 runs proposal 2 with v1; promises from s1 and s2 only (s2 has accepted nothing). */
    h_timer(&c, 0);
    CHECK(c.node[0].attribute.proposer.n == 2);
    h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 0, 0, CONSUME, PICK_FIRST);
    h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 0, 1, CONSUME, PICK_FIRST);
    h_deliver_first(&c, PAXOS_PROPOSE_RESPONSE, 0, 0, CONSUME, PICK_FIRST);
    h_deliver_first(&c, PAXOS_PROPOSE_RESPONSE, 1, 0, CONSUME, PICK_FIRST); /* s1 advances, v1 */
    h_deliver_first(&c, PAXOS_ACCEPT_REQUEST, 0, 0, CONSUME, PICK_FIRST);
    h_deliver_first(&c, PAXOS_ACCEPT_REQUEST, 0, 1, CONSUME, PICK_FIRST);
    h_deliver_first(&c, PAXOS_ACCEPT_RESPONSE, 0, 0, CONSUME, PICK_FIRST);
    h_deliver_first(&c, PAXOS_ACCEPT_RESPONSE, 1, 0, CONSUME, PICK_FIRST); /* (2,v1) chosen */
    h_deliver_first(&c, PAXOS_DECIDE_REQUEST, 0, 2, CONSUME, PICK_FIRST);  /* s3 learns v1 */

    const PaxosServerAttribute *a = &c.node[2].attribute;
    printf("s3 after DecideRequest(v1): n_a=%" PRId64 " v_a=%s agreed=%s\n", a->n_a, vname(a->v_a),
           vname(a->agreed_value));
    bool phantom = a->n_a == 1 && paxos_value_equals(a->v_a, V("v1"));
    printf("s3 now advertises (n_a=1, v_a=v1); proposal 1 only ever carried v2: %s\n",
           phantom ? "yes" : "no");

    /* What it tells the next proposer. */
    h_timer(&c, 1);
    long index = h_find(&c, PAXOS_PROPOSE_REQUEST, 1, 2, 0);
    CHECK(index >= 0);
    h_deliver(&c, (size_t)index, CONSUME, PICK_FIRST);
    index = h_find(&c, PAXOS_PROPOSE_RESPONSE, 2, 1, 0);
    CHECK(index >= 0);
    printf("s3's next promise: ");
    h_print_msg(&c.pool[index]);

    /* Second shape: a node that never accepted anything learns. */
    Cluster d;
    h_init(&d, V("v1"), V(NULL), V(NULL));
    h_timer(&d, 0);
    long k;
    while ((k = h_find(&d, PAXOS_ACCEPT_REQUEST, 0, 2, 0)) < 0) {
        long any = h_find(&d, -1, -1, -1, 0);
        CHECK(any >= 0);
        h_deliver(&d, (size_t)any, CONSUME, PICK_FIRST);
    }
    h_drop(&d, (size_t)k); /* s3 never sees the AcceptRequest */
    h_run(&d, -1, PICK_FIRST);
    const PaxosServerAttribute *b = &d.node[2].attribute;
    printf("node that never accepted, after learning: n_a=%" PRId64 " v_a=%s agreed=%s\n", b->n_a,
           vname(b->v_a), vname(b->agreed_value));
    bool zero = b->n_a == 0 && b->v_a.kind != PAXOS_VALUE_NIL;

    printf("RESULT: phantom (n_a, v_a) pair %s; non-nil v_a with n_a == 0 %s\n",
           phantom ? "OBSERVED" : "not observed", zero ? "OBSERVED" : "not observed");
    h_free(&c);
    h_free(&d);
    return 0;
}
