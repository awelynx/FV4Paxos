#include "trace_format.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

const char *trace_boolean(bool value)
{
    return value ? "true" : "false";
}

static void print_text(PaxosString text)
{
    if (text.length != 0) {
        fwrite(text.data, 1, text.length, stdout);
    }
}

static void print_value(PaxosValue value)
{
    switch (value.kind) {
    case PAXOS_VALUE_NIL:
        printf("nil");
        break;
    case PAXOS_VALUE_STRING:
        printf("s:");
        print_text(value.data.text);
        break;
    case PAXOS_VALUE_ADDRESS:
        printf("a:");
        print_text(value.data.text);
        break;
    case PAXOS_VALUE_INT:
        printf("i:%" PRId64, value.data.integer);
        break;
    case PAXOS_VALUE_BOOL:
        printf("b:%s", trace_boolean(value.data.boolean));
        break;
    }
}

void trace_server(const char *label, const PaxosServer *node)
{
    const PaxosServerAttribute *attr = &node->attribute;
    const PaxosProposer *p = &attr->proposer;
    PaxosServer hash_node = *node;
    hash_node.attribute.timeout = NULL;
    printf("PAXOS_TRACE %s me=%" PRId64 " peers=", label, attr->me);
    for (size_t i = 0; i < attr->peer_count; ++i) {
        putchar(',');
        print_text(attr->peers[i]);
    }
    printf(" np=%" PRId64 " na=%" PRId64 " va=", attr->n_p, attr->n_a);
    print_value(attr->v_a);
    printf(" agreed=");
    print_value(attr->agreed_value);
    printf(" n=%" PRId64 " phase=%s max=%" PRId64 " value=",
           p->n, paxos_phase_name(p->phase), p->n_a_max);
    print_value(p->value);
    printf(" success=%" PRId64 " responses=%" PRId64 " bits=",
           p->success_count, p->response_count);
    for (size_t i = 0; i < p->responses_count; ++i) {
        putchar(p->responses[i] ? '1' : '0');
    }
    printf(" session=%" PRId64 " initial=", p->session_id);
    print_value(p->initial_value);
    printf(" timer=%s hash_without_timer=%016" PRIx64 "\n",
           trace_boolean(attr->timeout != NULL), paxos_server_hash(&hash_node));
}

void trace_message(const char *label, const PaxosMessage *msg)
{
    static const char *const kinds[] = {
        [PAXOS_PROPOSE_REQUEST] = "PRQ",
        [PAXOS_PROPOSE_RESPONSE] = "PRS",
        [PAXOS_ACCEPT_REQUEST] = "ARQ",
        [PAXOS_ACCEPT_RESPONSE] = "ARS",
        [PAXOS_DECIDE_REQUEST] = "DRQ",
        [PAXOS_DECIDE_RESPONSE] = "DRS",
    };
    printf("PAXOS_TRACE %s %s ", label, kinds[msg->kind]);
    print_text(msg->from);
    putchar(' ');
    print_text(msg->to);
    printf(" %" PRId64, msg->session_id);
    switch (msg->kind) {
    case PAXOS_PROPOSE_REQUEST:
        printf(" %" PRId64, msg->data.propose_request.n);
        break;
    case PAXOS_PROPOSE_RESPONSE:
        printf(" %s %" PRId64 " %" PRId64 " ",
               trace_boolean(msg->data.propose_response.ok),
               msg->data.propose_response.n_p, msg->data.propose_response.n_a);
        print_value(msg->data.propose_response.v_a);
        break;
    case PAXOS_ACCEPT_REQUEST:
        printf(" %" PRId64 " ", msg->data.accept_request.n);
        print_value(msg->data.accept_request.value);
        break;
    case PAXOS_ACCEPT_RESPONSE:
        printf(" %s %" PRId64, trace_boolean(msg->data.accept_response.ok),
               msg->data.accept_response.n_p);
        break;
    case PAXOS_DECIDE_REQUEST:
        putchar(' ');
        print_value(msg->data.decide_request.value);
        break;
    case PAXOS_DECIDE_RESPONSE:
        printf(" %s", trace_boolean(msg->data.decide_response.ok));
        break;
    default:
        abort();
    }
    printf(" hash=%016" PRIx64 "\n", paxos_message_hash(msg));
}

void trace_outbox(PaxosMessageList outbox)
{
    printf("PAXOS_TRACE OUT %zu\n", outbox.count);
    for (size_t i = 0; i < outbox.count; ++i) {
        trace_message("MESSAGE", &outbox.items[i]);
    }
}
