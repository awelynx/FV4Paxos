/* H2: the same proposer can run two sessions with the same proposal number n
 * and different values (n = n_p + 1 is recomputed from the acceptor field,
 * which only moves when the node's own request is delivered back to it).
 * Suspected consequence: AcceptRequest(n, v1) and AcceptRequest(n, v2). */
#include "harness.h"

int main(void)
{
    Cluster c;
    h_init(&c, V("v1"), V(NULL), V(NULL));

    h_timer(&c, 0); /* session 1, n = 1, value v1 */
    h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 0, 1, CONSUME, PICK_FIRST);
    h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 0, 2, CONSUME, PICK_FIRST);
    h_deliver_first(&c, PAXOS_PROPOSE_RESPONSE, 1, 0, CONSUME, PICK_FIRST);
    size_t successors = h_deliver_first(&c, PAXOS_PROPOSE_RESPONSE, 2, 0, CONSUME, PICK_FIRST);
    printf("second promise returned %zu successors; advancing one taken\n", successors);
    long a1 = h_find(&c, PAXOS_ACCEPT_REQUEST, 0, 1, 0);
    CHECK(a1 >= 0);
    printf("session 1 sent: ");
    h_print_msg(&c.pool[a1]);
    printf("s1 acceptor n_p is still %" PRId64 " (its own ProposeRequest is still in the pool)\n",
           c.node[0].attribute.n_p);

    h_command(&c, 0, V("v2")); /* session 2 */
    long p2 = h_find(&c, PAXOS_PROPOSE_REQUEST, 0, 1, 0);
    CHECK(p2 >= 0);
    printf("session 2 sent: ");
    h_print_msg(&c.pool[p2]);
    bool reused = c.pool[p2].data.propose_request.n == c.pool[a1].data.accept_request.n &&
                  c.pool[p2].session_id != c.pool[a1].session_id;
    printf("OBSERVED same n in two sessions of s1 with different intended values: %s\n",
           reused ? "yes" : "no");

    /* Give session 2 every chance: deliver all of its ProposeRequests and replies. */
    long index;
    while ((index = h_find(&c, PAXOS_PROPOSE_REQUEST, -1, -1, 0)) >= 0) {
        h_deliver(&c, (size_t)index, CONSUME, PICK_FIRST);
    }
    h_deliver_kind(&c, PAXOS_PROPOSE_RESPONSE, PICK_FIRST);
    bool conflict = false;
    for (size_t k = 0; k < c.npool; k++) {
        if (c.pool[k].kind == PAXOS_ACCEPT_REQUEST &&
            !paxos_value_equals(c.pool[k].data.accept_request.value, V("v1"))) {
            conflict = true;
        }
    }
    h_print_nodes(&c);
    printf("AcceptRequest(1, v2) produced: %s\n", conflict ? "YES" : "no");
    printf("RESULT: n reuse across sessions %s; conflicting AcceptRequest %s\n",
           reused ? "OBSERVED" : "not observed", conflict ? "OBSERVED" : "NOT produced");
    h_free(&c);
    return 0;
}
