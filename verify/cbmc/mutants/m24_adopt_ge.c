#include "paxos.h"

#include <stdlib.h>
#include <string.h>

/* TimeoutTimer is an empty, stateless type in Go. */
struct PaxosTimeoutTimer {
    unsigned char unused;
};

static const PaxosTimeoutTimer timeout_timer = {0};

PaxosString paxos_text(const char *text)
{
    return (PaxosString){text, strlen(text)};
}

PaxosValue paxos_nil(void)
{
    return (PaxosValue){.kind = PAXOS_VALUE_NIL};
}

PaxosValue paxos_string(PaxosString text)
{
    return (PaxosValue){.kind = PAXOS_VALUE_STRING, .data.text = text};
}

PaxosValue paxos_address_value(PaxosAddress address)
{
    return (PaxosValue){.kind = PAXOS_VALUE_ADDRESS, .data.text = address};
}

PaxosValue paxos_int(PaxosInt integer)
{
    return (PaxosValue){.kind = PAXOS_VALUE_INT, .data.integer = integer};
}

PaxosValue paxos_bool(bool boolean)
{
    return (PaxosValue){.kind = PAXOS_VALUE_BOOL, .data.boolean = boolean};
}

static bool text_equals(PaxosString left, PaxosString right)
{
    return left.length == right.length &&
           (left.length == 0 || memcmp(left.data, right.data, left.length) == 0);
}

bool paxos_value_equals(PaxosValue left, PaxosValue right)
{
    if (left.kind != right.kind) {
        return false;
    }
    switch (left.kind) {
    case PAXOS_VALUE_NIL:
        return true;
    case PAXOS_VALUE_STRING:
    case PAXOS_VALUE_ADDRESS:
        return text_equals(left.data.text, right.data.text);
    case PAXOS_VALUE_INT:
        return left.data.integer == right.data.integer;
    case PAXOS_VALUE_BOOL:
        return left.data.boolean == right.data.boolean;
    }
    return false;
}

static bool *new_responses(size_t count)
{
    /* Even make([]bool, 0) is a non-nil slice. */
    return calloc(count == 0 ? 1 : count, sizeof(bool));
}

PaxosStatus paxos_new_server(PaxosServer *out, const PaxosAddress *peers,
                             size_t peer_count, PaxosInt me, PaxosValue proposed_value)
{
    *out = (PaxosServer){0};
    if (peer_count > INT64_MAX) {
        return PAXOS_NO_MEMORY;
    }
    bool *responses = new_responses(peer_count);
    if (responses == NULL) {
        return PAXOS_NO_MEMORY;
    }
    out->attribute.peers = peers;
    out->attribute.peer_count = peer_count;
    out->attribute.me = me;
    out->attribute.proposer.responses = responses;
    out->attribute.proposer.responses_count = peer_count;
    out->attribute.proposer.initial_value = proposed_value;
    out->attribute.timeout = &timeout_timer;
    return PAXOS_OK;
}

PaxosStatus paxos_server_copy(const PaxosServer *server, PaxosServer *out)
{
    *out = (PaxosServer){0};
    PaxosServerAttribute copy = server->attribute;
    size_t original_count = copy.proposer.responses_count;
    if (original_count > copy.peer_count) {
        return PAXOS_PANIC;
    }
    bool *responses = new_responses(copy.peer_count);
    if (responses == NULL) {
        return PAXOS_NO_MEMORY;
    }
    if (original_count != 0) {
        memcpy(responses, copy.proposer.responses, original_count * sizeof(*responses));
    }
    copy.proposer.responses = responses;
    copy.proposer.responses_count = copy.peer_count;
    out->attribute = copy;
    return PAXOS_OK;
}

PaxosMessageList paxos_handler_response(PaxosServer *server)
{
    PaxosMessageList result = server->response;
    server->response = (PaxosMessageList){0};
    return result;
}

PaxosStatus paxos_set_response(PaxosServer *server, const PaxosMessageList *response)
{
    size_t count = response->count;
    if (count > SIZE_MAX / sizeof(PaxosMessage)) {
        return PAXOS_NO_MEMORY;
    }
    PaxosMessage *items = malloc((count == 0 ? 1 : count) * sizeof(*items));
    if (items == NULL) {
        return PAXOS_NO_MEMORY;
    }
    if (count != 0) {
        memcpy(items, response->items, count * sizeof(*items));
    }
    paxos_message_list_free(&server->response);
    server->response = (PaxosMessageList){items, count};
    return PAXOS_OK;
}

void paxos_message_list_free(PaxosMessageList *list)
{
    free(list->items);
    *list = (PaxosMessageList){0};
}

void paxos_server_free(PaxosServer *server)
{
    paxos_message_list_free(&server->response);
    free(server->attribute.proposer.responses);
    *server = (PaxosServer){0};
}

void paxos_successors_free(PaxosSuccessors *successors)
{
    for (size_t i = 0; i < successors->count; ++i) {
        paxos_server_free(&successors->nodes[i]);
    }
    *successors = (PaxosSuccessors){0};
}

PaxosStatus paxos_address(const PaxosServer *server, PaxosAddress *address)
{
    PaxosInt me = server->attribute.me;
    if (me < 0 || (uint64_t)me >= server->attribute.peer_count) {
        return PAXOS_PANIC;
    }
    *address = server->attribute.peers[me];
    return PAXOS_OK;
}

PaxosStatus paxos_server_attribute(const PaxosServer *server, PaxosServerAttribute *out)
{
    *out = (PaxosServerAttribute){0};
    PaxosServerAttribute snapshot = server->attribute;
    if (snapshot.proposer.responses != NULL) {
        size_t count = snapshot.proposer.responses_count;
        bool *responses = new_responses(count);
        if (responses == NULL) {
            return PAXOS_NO_MEMORY;
        }
        memcpy(responses, snapshot.proposer.responses, count * sizeof(*responses));
        snapshot.proposer.responses = responses;
    }
    *out = snapshot;
    return PAXOS_OK;
}

void paxos_server_attribute_free(PaxosServerAttribute *attribute)
{
    free(attribute->proposer.responses);
    *attribute = (PaxosServerAttribute){0};
}

const char *paxos_phase_name(PaxosPhase phase)
{
    switch (phase) {
    case PAXOS_PHASE_NONE:    return "";
    case PAXOS_PHASE_PROPOSE: return "propose";
    case PAXOS_PHASE_ACCEPT:  return "accept";
    case PAXOS_PHASE_DECIDE:  return "decide";
    }
    return "";
}

static PaxosInt next_int(PaxosInt number)
{
    /* Go signed integer arithmetic wraps; C signed overflow is undefined. */
    return number == INT64_MAX ? INT64_MIN : number + 1;
}

static PaxosStatus broadcast(PaxosServer *server, PaxosMessage message)
{
    PaxosStatus status = paxos_address(server, &message.from);
    if (status != PAXOS_OK) {
        return status;
    }
    size_t old_count = server->response.count;
    size_t peer_count = server->attribute.peer_count;
    size_t max_count = SIZE_MAX / sizeof(message);
    if (old_count > max_count || peer_count > max_count - old_count) {
        return PAXOS_NO_MEMORY;
    }
    size_t count = old_count + peer_count;
    PaxosMessage *items = realloc(server->response.items, count * sizeof(*items));
    if (items == NULL) {
        return PAXOS_NO_MEMORY;
    }
    for (size_t i = 0; i < peer_count; ++i) {
        message.to = server->attribute.peers[i];
        items[old_count + i] = message;
    }
    server->response = (PaxosMessageList){items, count};
    return PAXOS_OK;
}

PaxosStatus paxos_start_propose(PaxosServer *server)
{
    PaxosProposer *proposer = &server->attribute.proposer;
    if (proposer->initial_value.kind == PAXOS_VALUE_NIL) {
        return PAXOS_OK;
    }
    PaxosInt new_n = next_int(server->attribute.n_p);
    PaxosInt new_session = next_int(proposer->session_id);
    bool *responses = new_responses(server->attribute.peer_count);
    if (responses == NULL) {
        return PAXOS_NO_MEMORY;
    }
    PaxosMessage request = {
        .kind = PAXOS_PROPOSE_REQUEST,
        .session_id = new_session,
        .data.propose_request.n = new_n
    };
    PaxosStatus status = broadcast(server, request);
    if (status == PAXOS_NO_MEMORY) {
        free(responses);
        return status;
    }
    /* Go updates the proposer even when its address lookup then panics. */
    free(proposer->responses);
    proposer->n = new_n;
    proposer->phase = PAXOS_PHASE_PROPOSE;
    proposer->success_count = 0;
    proposer->response_count = 0;
    proposer->responses = responses;
    proposer->responses_count = server->attribute.peer_count;
    proposer->session_id = new_session;
    proposer->n_a_max = 0;
    proposer->value = proposer->initial_value;
    return status;
}

PaxosStatus paxos_send_command(PaxosServer *server, const PaxosCommand *command,
                               PaxosMessageList *network_output)
{
    *network_output = (PaxosMessageList){0};
    if (command == NULL || command->kind != PAXOS_PROPOSE_COMMAND) {
        return PAXOS_OK;
    }
    PaxosValue previous = server->attribute.proposer.initial_value;
    server->attribute.proposer.initial_value = command->value;
    PaxosStatus status = paxos_start_propose(server);
    if (status == PAXOS_OK) {
        *network_output = paxos_handler_response(server);
    } else if (status == PAXOS_NO_MEMORY) {
        server->attribute.proposer.initial_value = previous;
    }
    return status;
}

const PaxosTimeoutTimer *paxos_next_timer(const PaxosServer *server)
{
    return server->attribute.timeout;
}

PaxosInt paxos_timer_remaining_time(const PaxosTimeoutTimer *timer)
{
    (void)timer;
    return 0;
}

void paxos_timer_wait(const PaxosTimeoutTimer *timer, PaxosInt elapsed)
{
    (void)timer;
    (void)elapsed;
}

PaxosStatus paxos_trigger_timer(const PaxosServer *server, PaxosSuccessors *out)
{
    *out = (PaxosSuccessors){0};
    if (server->attribute.timeout == NULL) {
        out->is_nil = true;
        return PAXOS_OK;
    }
    PaxosStatus status = paxos_server_copy(server, &out->nodes[0]);
    if (status != PAXOS_OK) {
        return status;
    }
    /* The source triggers a retry even when agreed_value is already set. */
    status = paxos_start_propose(&out->nodes[0]);
    if (status != PAXOS_OK) {
        paxos_server_free(&out->nodes[0]);
        return status;
    }
    out->count = 1;
    return PAXOS_OK;
}

static PaxosStatus handle_request(const PaxosServer *server, const PaxosMessage *message,
                                  PaxosSuccessors *out)
{
    PaxosServer *node = &out->nodes[0];
    PaxosStatus status = paxos_server_copy(server, node);
    if (status != PAXOS_OK) {
        return status;
    }
    PaxosServerAttribute *attr = &node->attribute;
    PaxosMessage reply = {
        .from = message->to,
        .to = message->from,
        .session_id = message->session_id
    };
    switch (message->kind) {
    case PAXOS_PROPOSE_REQUEST:
        reply.kind = PAXOS_PROPOSE_RESPONSE;
        reply.data.propose_response.n_p = attr->n_p;
        reply.data.propose_response.n_a = attr->n_a;
        reply.data.propose_response.v_a = attr->v_a;
        if (message->data.propose_request.n > attr->n_p) {
            attr->n_p = message->data.propose_request.n;
            reply.data.propose_response.ok = true;
        }
        break;
    case PAXOS_ACCEPT_REQUEST:
        reply.kind = PAXOS_ACCEPT_RESPONSE;
        reply.data.accept_response.n_p = attr->n_p;
        if (message->data.accept_request.n >= attr->n_p) {
            attr->n_p = message->data.accept_request.n;
            attr->n_a = message->data.accept_request.n;
            attr->v_a = message->data.accept_request.value;
            reply.data.accept_response.ok = true;
        }
        break;
    case PAXOS_DECIDE_REQUEST:
        attr->agreed_value = message->data.decide_request.value;
        attr->v_a = message->data.decide_request.value;
        out->count = 1;
        return PAXOS_OK;
    default:
        paxos_server_free(node);
        return PAXOS_OK;
    }
    status = paxos_set_response(node, &(PaxosMessageList){&reply, 1});
    if (status != PAXOS_OK) {
        paxos_server_free(node);
        return status;
    }
    out->count = 1;
    return PAXOS_OK;
}

static size_t server_index(const PaxosServerAttribute *attr, PaxosAddress address)
{
    for (size_t i = 0; i < attr->peer_count; ++i) {
        if (text_equals(attr->peers[i], address)) {
            return i;
        }
    }
    return SIZE_MAX;
}

static PaxosStatus advance_proposer(const PaxosServer *current, bool preparing,
                                    PaxosServer *moving)
{
    PaxosStatus status = paxos_server_copy(current, moving);
    if (status != PAXOS_OK) {
        return status;
    }
    PaxosProposer *proposer = &moving->attribute.proposer;
    proposer->phase = preparing ? PAXOS_PHASE_ACCEPT : PAXOS_PHASE_DECIDE;
    proposer->response_count = 0;
    proposer->success_count = 0;
    memset(proposer->responses, 0, proposer->responses_count * sizeof(*proposer->responses));

    PaxosMessage request = {.session_id = proposer->session_id};
    if (preparing) {
        request.kind = PAXOS_ACCEPT_REQUEST;
        request.data.accept_request.n = proposer->n;
        request.data.accept_request.value = proposer->value;
    } else {
        request.kind = PAXOS_DECIDE_REQUEST;
        request.data.decide_request.value = proposer->value;
    }
    status = broadcast(moving, request);
    if (status != PAXOS_OK) {
        paxos_server_free(moving);
    }
    return status;
}

static PaxosStatus handle_reply(const PaxosServer *server, const PaxosMessage *message,
                                PaxosSuccessors *out)
{
    PaxosServer current;
    PaxosStatus status = paxos_server_copy(server, &current);
    if (status != PAXOS_OK) {
        return status;
    }
    PaxosProposer *proposer = &current.attribute.proposer;
    bool preparing = message->kind == PAXOS_PROPOSE_RESPONSE;
    PaxosPhase expected_phase = preparing ? PAXOS_PHASE_PROPOSE : PAXOS_PHASE_ACCEPT;
    if (proposer->phase != expected_phase || message->session_id != proposer->session_id) {
        out->nodes[out->count++] = current;
        return PAXOS_OK;
    }

    size_t from = server_index(&current.attribute, message->from);
    size_t total = proposer->responses_count;
    if (from >= total) {
        paxos_server_free(&current);
        return PAXOS_PANIC;
    }
    if (proposer->responses[from]) {
        out->nodes[out->count++] = current;
        return PAXOS_OK;
    }
    proposer->response_count = next_int(proposer->response_count);
    proposer->responses[from] = true;
    if (preparing && message->data.propose_response.ok) {
        proposer->success_count = next_int(proposer->success_count);
        /* MUTANT m24_adopt_ge: the value is adopted also when n_a == n_a_max. */
        if (message->data.propose_response.n_a >= proposer->n_a_max) {
            proposer->n_a_max = message->data.propose_response.n_a;
            proposer->value = message->data.propose_response.v_a;
        }
    } else if (!preparing && message->data.accept_response.ok) {
        proposer->success_count = next_int(proposer->success_count);
    }

    if (proposer->success_count >= (PaxosInt)(total / 2) + 1) {
        status = advance_proposer(&current, preparing, &out->nodes[0]);
        if (status != PAXOS_OK) {
            paxos_server_free(&current);
            return status;
        }
        out->count = 1;
        if (proposer->response_count == (PaxosInt)total) {
            paxos_server_free(&current);
            return PAXOS_OK;
        }
    }
    out->nodes[out->count++] = current;
    return PAXOS_OK;
}

PaxosStatus paxos_message_handler(const PaxosServer *server, const PaxosMessage *message,
                                  PaxosSuccessors *out)
{
    *out = (PaxosSuccessors){0};
    if (message == NULL) {
        return PAXOS_OK;
    }
    switch (message->kind) {
    case PAXOS_PROPOSE_REQUEST:
    case PAXOS_ACCEPT_REQUEST:
    case PAXOS_DECIDE_REQUEST:
        return handle_request(server, message, out);
    case PAXOS_PROPOSE_RESPONSE:
    case PAXOS_ACCEPT_RESPONSE:
        return handle_reply(server, message, out);
    case PAXOS_DECIDE_RESPONSE:
    case PAXOS_UNKNOWN_MESSAGE:
        return PAXOS_OK;
    }
    return PAXOS_OK;
}

bool paxos_message_equals(const PaxosMessage *left, const PaxosMessage *right)
{
    if (right == NULL || left->kind != right->kind ||
        !text_equals(left->from, right->from) || !text_equals(left->to, right->to)) {
        return false;
    }
    switch (left->kind) {
    case PAXOS_PROPOSE_REQUEST:
        return left->data.propose_request.n == right->data.propose_request.n &&
               left->session_id == right->session_id;
    case PAXOS_PROPOSE_RESPONSE:
        /* Go omits N_p here, although Hash includes it. */
        return left->data.propose_response.ok == right->data.propose_response.ok &&
               left->data.propose_response.n_a == right->data.propose_response.n_a &&
               paxos_value_equals(left->data.propose_response.v_a, right->data.propose_response.v_a) &&
               left->session_id == right->session_id;
    case PAXOS_ACCEPT_REQUEST:
        return left->data.accept_request.n == right->data.accept_request.n &&
               paxos_value_equals(left->data.accept_request.value, right->data.accept_request.value) &&
               left->session_id == right->session_id;
    case PAXOS_ACCEPT_RESPONSE:
        return left->data.accept_response.ok == right->data.accept_response.ok &&
               left->data.accept_response.n_p == right->data.accept_response.n_p &&
               left->session_id == right->session_id;
    case PAXOS_DECIDE_REQUEST:
        return paxos_value_equals(left->data.decide_request.value, right->data.decide_request.value) &&
               left->session_id == right->session_id;
    case PAXOS_DECIDE_RESPONSE:
        return left->data.decide_response.ok == right->data.decide_response.ok &&
               left->session_id == right->session_id;
    case PAXOS_UNKNOWN_MESSAGE:
        return false;
    }
    return false;
}

PaxosStatus paxos_server_equals(const PaxosServer *server, const PaxosServer *other, bool *equal)
{
    *equal = false;
    if (other == NULL) {
        return PAXOS_OK;
    }
    const PaxosServerAttribute *left = &server->attribute;
    const PaxosServerAttribute *right = &other->attribute;
    if (left->me != right->me || left->n_p != right->n_p || left->n_a != right->n_a ||
        !paxos_value_equals(left->v_a, right->v_a) ||
        (left->timeout == NULL) != (right->timeout == NULL)) {
        return PAXOS_OK;
    }
    const PaxosProposer *a = &left->proposer;
    const PaxosProposer *b = &right->proposer;
    if (a->n != b->n || !paxos_value_equals(a->value, b->value) ||
        a->n_a_max != b->n_a_max || a->phase != b->phase ||
        !paxos_value_equals(a->initial_value, b->initial_value) ||
        a->success_count != b->success_count || a->response_count != b->response_count) {
        return PAXOS_OK;
    }
    /* Go iterates the left response slice without comparing lengths. */
    for (size_t i = 0; i < a->responses_count; ++i) {
        if (i >= b->responses_count) {
            return PAXOS_PANIC;
        }
        if (a->responses[i] != b->responses[i]) {
            return PAXOS_OK;
        }
    }
    *equal = true;
    return PAXOS_OK;
}
