/* H3: handle_request() case PAXOS_DECIDE_REQUEST assigns agreed_value without
 * looking at the old value. Part A is OUTSIDE the brief's model (it forges a
 * second DecideRequest) and only shows that the handler has no guard.
 * The in-model question (can two different DecideRequests ever exist) is
 * answered by the explorer runs. */
#include "harness.h"

int main(void)
{
    Cluster c;
    h_init(&c, V("v1"), V("v2"), V(NULL));
    h_timer(&c, 0);
    h_run(&c, -1, PICK_FIRST);
    CHECK(h_learned_count(&c) == 3);
    printf("after a normal round: s3 agreed=%s\n", vname(c.node[2].attribute.agreed_value));

    PaxosMessage forged = {.kind = PAXOS_DECIDE_REQUEST, .from = h_peers[1], .to = h_peers[2],
                           .session_id = 7};
    forged.data.decide_request.value = V("v2");
    PaxosSuccessors succ;
    CHECK(paxos_message_handler(&c.node[2], &forged, &succ) == PAXOS_OK);
    CHECK(succ.count == 1);
    printf("[out of model] after a forged DecideRequest(v2): s3 agreed=%s v_a=%s\n",
           vname(succ.nodes[0].attribute.agreed_value), vname(succ.nodes[0].attribute.v_a));
    bool overwritten = paxos_value_equals(succ.nodes[0].attribute.agreed_value, V("v2"));
    paxos_successors_free(&succ);

    forged.data.decide_request.value = V(NULL);
    CHECK(paxos_message_handler(&c.node[2], &forged, &succ) == PAXOS_OK);
    bool cleared = succ.nodes[0].attribute.agreed_value.kind == PAXOS_VALUE_NIL;
    printf("[out of model] after a forged DecideRequest(nil): s3 agreed=%s\n",
           vname(succ.nodes[0].attribute.agreed_value));
    paxos_successors_free(&succ);

    printf("RESULT: handler-level guard missing (overwrite=%s, clear=%s); "
           "this needs a forged message, so it is not a violation inside the model\n",
           overwritten ? "yes" : "no", cleared ? "yes" : "no");
    h_free(&c);
    return 0;
}
