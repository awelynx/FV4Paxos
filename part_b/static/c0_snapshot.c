#include "../../c0/paxos.c"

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

    PaxosServerAttribute snapshot = paxos_server_attribute(&server);
    paxos_server_free(&server);

    /* C0 returns a shallow copy, so the server free invalidates this pointer. */
    return snapshot.proposer.responses[0] ? 0 : 1;
}
