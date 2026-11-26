/* H14 (Q8/Q4): paxos_trigger_timer() starts a new round even when the node
 * has already learned. After every node has learned, rounds keep running
 * forever; proposal numbers and session ids grow without bound. Checked here:
 * the traffic never stops, and agreed_value stays put (Q4) while it does. */
#include "harness.h"

int main(void)
{
    enum { ROUNDS = 1000 };
    Cluster c;
    h_init(&c, V("v1"), V("v2"), V("v2"));
    h_timer(&c, 0);
    h_run(&c, -1, PICK_FIRST);
    CHECK(h_learned_count(&c) == 3);
    printf("all three learned %s; messages sent so far=%zu\n",
           vname(c.node[0].attribute.agreed_value),
           c.sent[1] + c.sent[2] + c.sent[3] + c.sent[4] + c.sent[5]);

    bool stable = true, foreign_decide = false;
    size_t quiet_rounds = 0;
    for (int r = 1; r <= ROUNDS; r++) {
        size_t produced = h_timer(&c, r % 3);
        quiet_rounds += produced == 0;
        while (c.npool > 0) {
            if (c.pool[0].kind == PAXOS_DECIDE_REQUEST &&
                !paxos_value_equals(c.pool[0].data.decide_request.value, V("v1"))) {
                foreign_decide = true;
            }
            h_deliver(&c, 0, CONSUME, PICK_FIRST);
            for (int i = 0; i < 3; i++) {
                stable = stable && paxos_value_equals(c.node[i].attribute.agreed_value, V("v1"));
            }
        }
    }
    h_print_nodes(&c);
    printf("extra rounds=%d rounds in which the timer sent nothing=%zu DecideRequests sent=%zu "
           "ProposeRequests sent=%zu\n", ROUNDS, quiet_rounds, c.sent[PAXOS_DECIDE_REQUEST],
           c.sent[PAXOS_PROPOSE_REQUEST]);
    printf("agreed_value stable on all nodes throughout: %d; a DecideRequest with another value "
           "seen: %d\n", stable, foreign_decide);
    printf("RESULT: rounds continue after the decision (never quiescent): %s; Q4 held: %s\n",
           quiet_rounds == 0 ? "OBSERVED" : "not observed", stable && !foreign_decide ? "yes" : "NO");
    h_free(&c);
    return 0;
}
