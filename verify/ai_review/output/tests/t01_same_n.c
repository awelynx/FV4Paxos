/* H1 (Q2a): proposal numbers are not unique per node (n = n_p + 1). Two
 * proposers that start together both use n = 1 with different values.
 * Suspected: both reach a promise quorum for n = 1 and both send
 * AcceptRequest(1, .) with different values.
 * This test enumerates all 720 delivery orders of the six ProposeRequests
 * (everything else FIFO) and records which AcceptRequests appear. The
 * explorer covers the remaining interleavings. */
#include "harness.h"

static int order[6];
static long both, one, none, decided_runs, same_n_runs;

static void run_order(void)
{
    Cluster c;
    h_init(&c, V("v1"), V("v2"), V(NULL));
    h_timer(&c, 0);
    h_timer(&c, 1);
    if (c.node[0].attribute.proposer.n == c.node[1].attribute.proposer.n) same_n_runs++;
    for (int k = 0; k < 6; k++) {
        int from = order[k] / 3, to = order[k] % 3;
        h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, from, to, CONSUME, PICK_FIRST);
    }
    bool saw[3] = {false, false, false}; /* values carried by AcceptRequest(1, .) */
    while (c.npool > 0) {
        const PaxosMessage *m = &c.pool[0];
        if (m->kind == PAXOS_ACCEPT_REQUEST) {
            CHECK(m->data.accept_request.n == 1);
            saw[paxos_value_equals(m->data.accept_request.value, V("v1")) ? 1 : 2] = true;
        }
        h_deliver(&c, 0, CONSUME, PICK_FIRST);
    }
    if (saw[1] && saw[2]) both++;
    else if (saw[1] || saw[2]) one++;
    else none++;
    int learned = h_learned_count(&c);
    decided_runs += learned > 0;
    if (learned > 1) {
        for (int i = 1; i < 3; i++) {
            const PaxosValue *a = &c.node[0].attribute.agreed_value, *b = &c.node[i].attribute.agreed_value;
            if (a->kind != PAXOS_VALUE_NIL && b->kind != PAXOS_VALUE_NIL) CHECK(paxos_value_equals(*a, *b));
        }
    }
    h_free(&c);
}

static void permute(int depth)
{
    if (depth == 6) {
        run_order();
        return;
    }
    for (int k = depth; k < 6; k++) {
        int t = order[depth]; order[depth] = order[k]; order[k] = t;
        permute(depth + 1);
        t = order[depth]; order[depth] = order[k]; order[k] = t;
    }
}

int main(void)
{
    for (int k = 0; k < 6; k++) order[k] = k; /* from*3 + to, from in {s1,s2} */
    permute(0);
    printf("orders tried=%ld, both proposers used n=1 in %ld of them\n", both + one + none,
           same_n_runs);
    printf("orders where AcceptRequest(1,v1) and AcceptRequest(1,v2) both appear: %ld\n", both);
    printf("orders where exactly one proposer reaches the accept phase: %ld\n", one);
    printf("orders where neither does: %ld\n", none);
    printf("orders that end with at least one learner: %ld\n", decided_runs);
    printf("RESULT: two different values under the same proposal number: %s\n",
           both > 0 ? "OBSERVED" : "NOT observed");
    return 0;
}
