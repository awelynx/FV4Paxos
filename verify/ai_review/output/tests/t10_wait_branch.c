/* H10 (Q7): when the quorum is reached with one answer still missing,
 * handle_reply() returns two successors: nodes[0] advances, nodes[1] keeps
 * waiting. If the third node is silent and the scheduler always picks
 * nodes[1], a single proposer with a connected majority never advances. */
#include "harness.h"

int main(void)
{
    enum { ROUNDS = 1000 };
    Cluster c;
    h_init(&c, V("v1"), V(NULL), V(NULL));
    size_t two_successor_steps = 0;
    for (int r = 1; r <= ROUNDS; r++) {
        h_timer(&c, 0);
        while (c.npool > 0) {
            int from = h_addr(c.pool[0].from), to = h_addr(c.pool[0].to);
            if (from != to && (from == 2 || to == 2)) {
                h_drop(&c, 0); /* s3 is outside the connected majority */
            } else {
                two_successor_steps += h_deliver(&c, 0, CONSUME, PICK_LAST) == 2;
            }
        }
        if (r == 1 || r == ROUNDS) {
            printf("after round %d:\n", r);
            h_print_nodes(&c);
        }
    }
    printf("rounds=%d steps with two successors=%zu AcceptRequests sent=%zu learned=%d\n", ROUNDS,
           two_successor_steps, c.sent[PAXOS_ACCEPT_REQUEST], h_learned_count(&c));
    bool stuck = h_learned_count(&c) == 0 && c.sent[PAXOS_ACCEPT_REQUEST] == 0 &&
                 two_successor_steps == ROUNDS;
    h_free(&c);

    Cluster d;
    h_init(&d, V("v1"), V(NULL), V(NULL));
    h_timer(&d, 0);
    h_run(&d, 2, PICK_FIRST);
    printf("control, same schedule but nodes[0] picked: learned=%d after 1 round\n",
           h_learned_count(&d));
    CHECK(h_learned_count(&d) == 2);
    h_free(&d);

    printf("RESULT: single proposer, majority {s1,s2} fully connected, waiting successor always "
           "picked, no node learns in %d rounds: %s\n", ROUNDS, stuck ? "OBSERVED" : "not observed");
    return 0;
}
