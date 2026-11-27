#include "../../c1/paxos.c"

int main(void)
{
    const PaxosAddress peers[] = {
        paxos_text("s1"), paxos_text("s2"), paxos_text("s3")
    };
    PaxosServer server;
    if (paxos_new_server(&server, peers, 3, 0,
                         paxos_string(paxos_text("v1"))) != PAXOS_OK) {
        return 0;
    }
    if (paxos_start_propose(&server) != PAXOS_OK) {
        paxos_server_free(&server);
        return 0;
    }

    PaxosServerAttribute snapshot;
    if (paxos_server_attribute(&server, &snapshot) != PAXOS_OK) {
        paxos_server_free(&server);
        return 0;
    }
    paxos_server_free(&server);

    /* C1 owns an independent reply bitmap until the matching free call. */
    int result = snapshot.proposer.responses[0] ? 0 : 1;
    paxos_server_attribute_free(&snapshot);
    return result;
}
