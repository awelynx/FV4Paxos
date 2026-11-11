#include "paxos.h"

#include <stdio.h>
#include <stdlib.h>

static void check(bool condition, const char *failure)
{
    if (!condition) {
        fprintf(stderr, "snapshot regression: %s\n", failure);
        exit(EXIT_FAILURE);
    }
}

static void test_retained_snapshot(void)
{
    const PaxosAddress peers[] = {paxos_text("s1"), paxos_text("s2"), paxos_text("s3")};
    const PaxosValue value = paxos_string(paxos_text("v1"));
    PaxosServer server;
    check(paxos_new_server(&server, peers, 3, 0, value) == PAXOS_OK, "create proposer");
    check(paxos_start_propose(&server) == PAXOS_OK && server.response.count == 3,
          "start first round");

    PaxosSuccessors accepts_prepare;
    check(paxos_message_handler(&server, &server.response.items[0], &accepts_prepare) == PAXOS_OK &&
          accepts_prepare.count == 1 && accepts_prepare.nodes[0].response.count == 1,
          "deliver the proposer's own Prepare");
    PaxosServer *acceptor = &accepts_prepare.nodes[0];
    PaxosSuccessors records_reply;
    check(paxos_message_handler(acceptor, &acceptor->response.items[0], &records_reply) == PAXOS_OK &&
          records_reply.count == 1, "record one successful Prepare response");
    PaxosServer *proposer = &records_reply.nodes[0];

    PaxosServerAttribute snapshot;
    check(paxos_server_attribute(proposer, &snapshot) == PAXOS_OK, "take attribute snapshot");
    check(snapshot.proposer.responses_count == 3 && snapshot.proposer.responses != NULL &&
          snapshot.proposer.responses[0] && !snapshot.proposer.responses[1] &&
          !snapshot.proposer.responses[2] && snapshot.proposer.response_count == 1,
          "capture the first round's reply bits and count");

    check(paxos_start_propose(proposer) == PAXOS_OK, "restart proposer");
    check(!proposer->attribute.proposer.responses[0] && proposer->attribute.proposer.session_id == 2,
          "restart resets the reply bit and advances the live session");
    check(snapshot.proposer.responses[0] && snapshot.proposer.session_id == 1,
          "old reply bit and session survive restart");

    paxos_successors_free(&records_reply);
    paxos_successors_free(&accepts_prepare);
    paxos_server_free(&server);
    check(snapshot.proposer.responses[0] && paxos_value_equals(snapshot.proposer.initial_value, value),
          "snapshot remains readable after the server is freed");
    paxos_server_attribute_free(&snapshot);
}

static void test_empty_response_bits(void)
{
    const PaxosServer zero = {0};
    PaxosServerAttribute snapshot;
    check(paxos_server_attribute(&zero, &snapshot) == PAXOS_OK &&
          snapshot.proposer.responses_count == 0 && snapshot.proposer.responses == NULL,
          "zero server keeps a nil response array");
    paxos_server_attribute_free(&snapshot);

    PaxosServer empty;
    check(paxos_new_server(&empty, NULL, 0, 0, paxos_nil()) == PAXOS_OK,
          "create a server with a non-nil, empty response array");
    check(paxos_server_attribute(&empty, &snapshot) == PAXOS_OK &&
          snapshot.proposer.responses_count == 0 && snapshot.proposer.responses != NULL,
          "snapshot keeps a non-nil, empty response array");
    paxos_server_attribute_free(&snapshot);
    paxos_server_free(&empty);
}

int main(void)
{
    test_retained_snapshot();
    test_empty_response_bits();
    puts("Snapshot regressions passed.");
    return EXIT_SUCCESS;
}
