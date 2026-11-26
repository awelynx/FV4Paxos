/* Evidence for the "unusual but not violating" list. No hypothesis label
 * depends on this file. */
#include "harness.h"

int main(void)
{
    /* (a) paxos_send_command with a nil value (outside the brief's value domain) */
    Cluster c;
    h_init(&c, V("v1"), V(NULL), V(NULL));
    h_timer(&c, 0);
    size_t before = c.npool;
    h_command(&c, 0, V(NULL));
    printf("(a) send_command(s1, nil): new messages=%zu, initial_value=%s, running round keeps "
           "value=%s phase=%s\n", c.npool - before,
           vname(c.node[0].attribute.proposer.initial_value),
           vname(c.node[0].attribute.proposer.value),
           paxos_phase_name(c.node[0].attribute.proposer.phase));
    h_drop_all_touching(&c, 1);
    h_drop_all_touching(&c, 2);
    h_run(&c, -1, PICK_FIRST);
    size_t produced = h_timer(&c, 0);
    printf("    later timer on s1 produces %zu messages (the node no longer retries)\n", produced);
    h_free(&c);

    /* (b) paxos_server_copy does not copy the outbox */
    PaxosServer s, copy;
    CHECK(paxos_new_server(&s, h_peers, 3, 0, V("v1")) == PAXOS_OK);
    CHECK(paxos_start_propose(&s) == PAXOS_OK);
    CHECK(paxos_server_copy(&s, &copy) == PAXOS_OK);
    printf("(b) outbox of original=%zu messages, outbox of paxos_server_copy()=%zu\n",
           s.response.count, copy.response.count);
    paxos_server_free(&copy);

    /* (c) the server hash contains the address of the timer object */
    printf("(c) paxos_server_hash of a fresh proposing s1 in this process: %016" PRIx64
           " (timer at %p)\n", paxos_server_hash(&s), (const void *)paxos_next_timer(&s));
    paxos_server_free(&s);

    /* (d) message kinds produced by a complete run */
    Cluster d;
    h_init(&d, V("v1"), V("v2"), V(NULL));
    h_timer(&d, 0);
    h_timer(&d, 1);
    h_run(&d, -1, PICK_FIRST);
    printf("(d) full run, messages sent per kind: ProposeRequest=%zu ProposeResponse=%zu "
           "AcceptRequest=%zu AcceptResponse=%zu DecideRequest=%zu DecideResponse=%zu\n",
           d.sent[1], d.sent[2], d.sent[3], d.sent[4], d.sent[5], d.sent[6]);
    /* (e) a proposer learns only through its own self-addressed DecideRequest */
    Cluster e;
    h_init(&e, V("v1"), V(NULL), V(NULL));
    h_timer(&e, 0);
    while (h_find(&e, PAXOS_DECIDE_REQUEST, 0, 0, 0) < 0) h_deliver(&e, 0, CONSUME, PICK_FIRST);
    printf("(e) s1 has broadcast DecideRequest(%s): proposer phase=%s, its own agreed_value=%s\n",
           vname(e.node[0].attribute.proposer.value),
           paxos_phase_name(e.node[0].attribute.proposer.phase),
           vname(e.node[0].attribute.agreed_value));
    h_free(&d);
    h_free(&e);
    return 0;
}
