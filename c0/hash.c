#include "paxos.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

/* Go's hash/fnv.New64 is FNV-1, with multiplication before XOR. */
static uint64_t hash_bytes(uint64_t hash, const void *data, size_t length)
{
    const unsigned char *bytes = data;

    for (size_t i = 0; i < length; i++) {
        hash *= UINT64_C(1099511628211);
        hash ^= bytes[i];
    }
    return hash;
}

static uint64_t hash_string(uint64_t hash, const char *text)
{
    return hash_bytes(hash, text, strlen(text));
}

static uint64_t hash_text(uint64_t hash, PaxosString text)
{
    return hash_bytes(hash, text.data, text.length);
}

static uint64_t hash_integer(uint64_t hash, int64_t value)
{
    char digits[32];
    snprintf(digits, sizeof(digits), "%" PRId64, value);
    return hash_string(hash, digits);
}

static uint64_t hash_boolean(uint64_t hash, bool value)
{
    return hash_string(hash, value ? "true" : "false");
}

static uint64_t hash_value(uint64_t hash, PaxosValue value)
{
    switch (value.kind) {
    case PAXOS_VALUE_NIL:
        return hash_string(hash, "<nil>");
    case PAXOS_VALUE_STRING:
    case PAXOS_VALUE_ADDRESS:
        return hash_text(hash, value.data.text);
    case PAXOS_VALUE_INT:
        return hash_integer(hash, value.data.integer);
    case PAXOS_VALUE_BOOL:
        return hash_boolean(hash, value.data.boolean);
    }
    return hash;
}

uint64_t paxos_message_hash(const PaxosMessage *message)
{
    static const char *const prefixes[] = {
        [PAXOS_PROPOSE_REQUEST] = "propose-request",
        [PAXOS_PROPOSE_RESPONSE] = "propose-response",
        [PAXOS_ACCEPT_REQUEST] = "accept-request",
        [PAXOS_ACCEPT_RESPONSE] = "accept-response",
        [PAXOS_DECIDE_REQUEST] = "decide-request",
        [PAXOS_DECIDE_RESPONSE] = "decide-response",
    };
    const size_t kind = (size_t)message->kind;

    if (kind >= sizeof(prefixes) / sizeof(prefixes[0]) || prefixes[kind] == NULL) {
        return 0;
    }

    /* %v starts with the embedded CoreMessage, {{from to} ...}. */
    uint64_t hash = hash_string(UINT64_C(14695981039346656037), prefixes[kind]);
    hash = hash_string(hash, "{{");
    hash = hash_text(hash, message->from);
    hash = hash_string(hash, " ");
    hash = hash_text(hash, message->to);
    hash = hash_string(hash, "} ");

    switch (message->kind) {
    case PAXOS_PROPOSE_REQUEST:
        hash = hash_integer(hash, message->data.propose_request.n);
        break;
    case PAXOS_PROPOSE_RESPONSE:
        hash = hash_boolean(hash, message->data.propose_response.ok);
        hash = hash_string(hash, " ");
        hash = hash_integer(hash, message->data.propose_response.n_p);
        hash = hash_string(hash, " ");
        hash = hash_integer(hash, message->data.propose_response.n_a);
        hash = hash_string(hash, " ");
        hash = hash_value(hash, message->data.propose_response.v_a);
        break;
    case PAXOS_ACCEPT_REQUEST:
        hash = hash_integer(hash, message->data.accept_request.n);
        hash = hash_string(hash, " ");
        hash = hash_value(hash, message->data.accept_request.value);
        break;
    case PAXOS_ACCEPT_RESPONSE:
        hash = hash_boolean(hash, message->data.accept_response.ok);
        hash = hash_string(hash, " ");
        hash = hash_integer(hash, message->data.accept_response.n_p);
        break;
    case PAXOS_DECIDE_REQUEST:
        hash = hash_value(hash, message->data.decide_request.value);
        break;
    case PAXOS_DECIDE_RESPONSE:
        hash = hash_boolean(hash, message->data.decide_response.ok);
        break;
    case PAXOS_UNKNOWN_MESSAGE:
        return 0;
    }

    hash = hash_string(hash, " ");
    hash = hash_integer(hash, message->session_id);
    return hash_string(hash, "}");
}

uint64_t paxos_server_hash(const PaxosServer *server)
{
    const PaxosServerAttribute *attribute = &server->attribute;
    const PaxosProposer *proposer = &attribute->proposer;
    uint64_t hash = hash_string(UINT64_C(14695981039346656037), "paxos{[");

    for (size_t i = 0; i < attribute->peer_count; i++) {
        if (i != 0) {
            hash = hash_string(hash, " ");
        }
        hash = hash_text(hash, attribute->peers[i]);
    }
    hash = hash_string(hash, "] ");
    hash = hash_integer(hash, attribute->me);
    hash = hash_string(hash, " ");
    hash = hash_integer(hash, attribute->n_p);
    hash = hash_string(hash, " ");
    hash = hash_integer(hash, attribute->n_a);
    hash = hash_string(hash, " ");
    hash = hash_value(hash, attribute->v_a);
    hash = hash_string(hash, " ");
    hash = hash_value(hash, attribute->agreed_value);
    hash = hash_string(hash, " {");
    hash = hash_integer(hash, proposer->n);
    hash = hash_string(hash, " ");
    hash = hash_string(hash, paxos_phase_name(proposer->phase));
    hash = hash_string(hash, " ");
    hash = hash_integer(hash, proposer->n_a_max);
    hash = hash_string(hash, " ");
    hash = hash_value(hash, proposer->value);
    hash = hash_string(hash, " ");
    hash = hash_integer(hash, proposer->success_count);
    hash = hash_string(hash, " ");
    hash = hash_integer(hash, proposer->response_count);
    hash = hash_string(hash, " [");
    for (size_t i = 0; i < proposer->responses_count; i++) {
        if (i != 0) {
            hash = hash_string(hash, " ");
        }
        hash = hash_boolean(hash, proposer->responses[i]);
    }
    hash = hash_string(hash, "] ");
    hash = hash_integer(hash, proposer->session_id);
    hash = hash_string(hash, " ");
    hash = hash_value(hash, proposer->initial_value);
    hash = hash_string(hash, "} ");

    /* Go %v prints a nested timer as its address. Server hashes with an
       enabled timer can differ across processes and across languages. */
    if (attribute->timeout == NULL) {
        hash = hash_string(hash, "<nil>");
    } else {
        char address[2 + 2 * sizeof(uintptr_t) + 1];
        snprintf(address, sizeof(address), "0x%" PRIxPTR, (uintptr_t)attribute->timeout);
        hash = hash_string(hash, address);
    }
    return hash_string(hash, "}");
}
