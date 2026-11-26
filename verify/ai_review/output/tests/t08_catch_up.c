/* H8 (Q7): handle_reply() never reads the n_p carried by a rejection, and the
 * next proposal number is own n_p + 1. A proposer that is K behind therefore
 * needs K failed rounds before one can succeed. */
#include "harness.h"

static long rounds_needed(int gap)
{
    Cluster c;
    h_init(&c, V("v1"), V("v2"), V(NULL));
    /* s2 pushes n_p on s2 and s3 up to `gap`; s1 hears nothing of it. */
    for (int r = 0; r < gap; r++) {
        h_timer(&c, 1);
        h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 1, 1, CONSUME, PICK_FIRST);
        h_deliver_first(&c, PAXOS_PROPOSE_REQUEST, 1, 2, CONSUME, PICK_FIRST);
        while (c.npool > 0) {
            if (h_addr(c.pool[0].from) == h_addr(c.pool[0].to)) {
                h_deliver(&c, 0, CONSUME, PICK_LAST); /* self messages cannot be dropped */
            } else {
                h_drop(&c, 0);
            }
        }
    }
    CHECK(h_learned_count(&c) == 0);
    CHECK(c.node[1].attribute.n_p == gap && c.node[2].attribute.n_p == gap);
    CHECK(c.node[0].attribute.n_p == 0);

    /* From here on only s1 times out and every message is delivered. */
    long rounds = 0;
    while (h_learned_count(&c) == 0) {
        CHECK(rounds < 100000);
        h_timer(&c, 0);
        rounds++;
        if (gap == 5) {
            long index = h_find(&c, PAXOS_PROPOSE_REQUEST, 0, 1, 0);
            printf("  gap=5 round %ld: s1 proposes n=%" PRId64, rounds,
                   c.pool[index].data.propose_request.n);
            h_deliver(&c, (size_t)index, CONSUME, PICK_FIRST);
            index = h_find(&c, PAXOS_PROPOSE_RESPONSE, 1, 0, 0);
            printf(", s2 answers ok=%d n_p=%" PRId64 "\n", c.pool[index].data.propose_response.ok,
                   c.pool[index].data.propose_response.n_p);
        }
        h_run(&c, -1, PICK_FIRST);
    }
    CHECK(h_learned_count(&c) == 3);
    CHECK(paxos_value_equals(c.node[0].attribute.agreed_value, V("v1")));
    h_free(&c);
    return rounds;
}

int main(void)
{
    static const int gaps[] = {0, 1, 5, 50, 500};
    bool linear = true;
    for (size_t k = 0; k < sizeof gaps / sizeof gaps[0]; k++) {
        long rounds = rounds_needed(gaps[k]);
        printf("gap=%d -> rounds until the first node learns: %ld\n", gaps[k], rounds);
        linear = linear && rounds == gaps[k] + 1;
    }
    printf("RESULT: rounds == gap + 1 for every gap: %s (finite, so Q7 is delayed, not violated)\n",
           linear ? "OBSERVED" : "not observed");
    return 0;
}
