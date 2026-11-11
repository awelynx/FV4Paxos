#include "../c0/paxos.h"

#include <stdio.h>
#include <stdlib.h>

/* A reachable old-snapshot read. Run with ASan; failure is expected for C0. */
static void check(bool condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "C0 snapshot setup failed: %s\n", message);
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    const PaxosAddress peers[] = {paxos_text("s1"), paxos_text("s2"), paxos_text("s3")};
    PaxosServer server;
    check(paxos_new_server(&server, peers, 3, 0, paxos_string(paxos_text("v1"))) == PAXOS_OK,
          "create proposer");
    check(paxos_start_propose(&server) == PAXOS_OK, "start first round");
    PaxosSuccessors accepts_prepare;
    check(paxos_message_handler(&server, &server.response.items[0], &accepts_prepare) == PAXOS_OK &&
          accepts_prepare.count == 1 && accepts_prepare.nodes[0].response.count == 1,
          "accept own Prepare");
    PaxosServer *acceptor = &accepts_prepare.nodes[0];
    PaxosSuccessors records_reply;
    check(paxos_message_handler(acceptor, &acceptor->response.items[0], &records_reply) == PAXOS_OK &&
          records_reply.count == 1, "record Prepare response");
    PaxosServer *proposer = &records_reply.nodes[0];
    PaxosServerAttribute snapshot = paxos_server_attribute(proposer);
    check(snapshot.proposer.responses[0], "capture reply bit");
    check(paxos_start_propose(proposer) == PAXOS_OK, "restart proposer");
    /* C0 has freed this bitmap. Go keeps its old slice live; C1 copies it. */
    volatile bool old_reply = snapshot.proposer.responses[0];
    printf("Old reply bit: %d\n", (int)old_reply);
    paxos_successors_free(&records_reply);
    paxos_successors_free(&accepts_prepare);
    paxos_server_free(&server);
    return EXIT_SUCCESS;
}
