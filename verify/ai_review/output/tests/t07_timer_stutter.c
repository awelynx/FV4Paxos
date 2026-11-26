/* H7 (Q6): paxos_trigger_timer() on a node without a proposed value reports
 * one successor that is identical to the current state and sends nothing.
 * With no proposal anywhere, the only "enabled" events are such no-ops. */
#include "harness.h"

int main(void)
{
    Cluster c;
    h_init(&c, V(NULL), V(NULL), V(NULL));
    bool all_noop = true;
    for (int i = 0; i < 3; i++) {
        PaxosSuccessors succ;
        CHECK(paxos_trigger_timer(&c.node[i], &succ) == PAXOS_OK);
        bool equal = false;
        CHECK(succ.count == 1);
        CHECK(paxos_server_equals(&c.node[i], &succ.nodes[0], &equal) == PAXOS_OK);
        bool same_hash = paxos_server_hash(&c.node[i]) == paxos_server_hash(&succ.nodes[0]);
        printf("timer(s%d): successors=%zu is_nil=%d outbox=%zu equals=%d same_hash=%d "
               "phase='%s' session=%" PRId64 "\n",
               i + 1, succ.count, succ.is_nil, succ.nodes[0].response.count, equal, same_hash,
               paxos_phase_name(succ.nodes[0].attribute.proposer.phase),
               succ.nodes[0].attribute.proposer.session_id);
        all_noop = all_noop && equal && same_hash && succ.nodes[0].response.count == 0 &&
                   !succ.is_nil;
        paxos_successors_free(&succ);
    }
    printf("pending messages: %zu, nodes that learned: %d\n", c.npool, h_learned_count(&c));
    printf("paxos_next_timer(s1) != NULL: %d (the is_nil branch is never taken through the API)\n",
           paxos_next_timer(&c.node[0]) != NULL);
    printf("RESULT: timer on a value-less node is an enabled no-op self-loop: %s\n",
           all_noop ? "OBSERVED" : "not observed");
    h_free(&c);
    return 0;
}
