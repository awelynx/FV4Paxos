#include "schedule.h"

#include <string.h>

static const PaxosAddress peers[PAXOS_SCHEDULE_NODES] = {
    {"s1", 2}, {"s2", 2}, {"s3", 2},
};

static PaxosValue proposal_value(PaxosScheduleEventKind kind)
{
    return paxos_string(paxos_text(kind == PAXOS_EVENT_PROPOSE_V1 ? "v1" : "v2"));
}

PaxosStatus paxos_schedule_init(PaxosSchedule *schedule)
{
    *schedule = (PaxosSchedule){0};
    for (size_t i = 0; i < PAXOS_SCHEDULE_NODES; ++i) {
        PaxosValue initial = i == 0 ? proposal_value(PAXOS_EVENT_PROPOSE_V1) : paxos_nil();
        PaxosStatus status = paxos_new_server(&schedule->nodes[i], peers, PAXOS_SCHEDULE_NODES,
                                             (PaxosInt)i, initial);
        if (status != PAXOS_OK) {
            paxos_schedule_free(schedule);
            return status;
        }
    }
    return PAXOS_OK;
}

void paxos_schedule_free(PaxosSchedule *schedule)
{
    for (size_t i = 0; i < PAXOS_SCHEDULE_NODES; ++i) {
        paxos_server_free(&schedule->nodes[i]);
    }
    schedule->pending_count = 0;
    schedule->steps = 0;
}

static bool same_address(PaxosAddress left, PaxosAddress right)
{
    return left.length == right.length &&
           (left.length == 0 || (left.data != NULL && right.data != NULL &&
                                 memcmp(left.data, right.data, left.length) == 0));
}

static size_t peer_index(PaxosAddress address)
{
    for (size_t i = 0; i < PAXOS_SCHEDULE_NODES; ++i) {
        if (same_address(address, peers[i])) {
            return i;
        }
    }
    return PAXOS_SCHEDULE_NODES;
}

static bool network_event(PaxosScheduleEventKind kind)
{
    return kind == PAXOS_EVENT_DELIVER || kind == PAXOS_EVENT_DUPLICATE ||
           kind == PAXOS_EVENT_DROP;
}

static bool eligible(PaxosScheduleEventKind kind, const PaxosMessage *message)
{
    return kind == PAXOS_EVENT_DELIVER || !same_address(message->from, message->to);
}

PaxosScheduleEvent paxos_schedule_decode(const PaxosSchedule *schedule,
                                         uint8_t opcode, uint8_t selector)
{
    PaxosScheduleEventKind kind = (PaxosScheduleEventKind)(opcode % PAXOS_EVENT_KIND_COUNT);
    bool second = (opcode / PAXOS_EVENT_KIND_COUNT) % 2 != 0;
    if (network_event(kind)) {
        size_t count = 0;
        for (size_t i = 0; i < schedule->pending_count; ++i) {
            if (eligible(kind, &schedule->pending[i])) {
                ++count;
            }
        }
        if (count != 0) {
            size_t index = selector % count;
            for (size_t i = 0; i < schedule->pending_count; ++i) {
                if (eligible(kind, &schedule->pending[i])) {
                    if (index == 0) {
                        return (PaxosScheduleEvent){kind, i, second};
                    }
                    --index;
                }
            }
        }
        kind = PAXOS_EVENT_TIMEOUT;
    }
    return (PaxosScheduleEvent){kind, selector % PAXOS_SCHEDULE_NODES, second};
}

static void remove_pending(PaxosSchedule *schedule, size_t index)
{
    --schedule->pending_count;
    schedule->pending[index] = schedule->pending[schedule->pending_count];
}

static PaxosStatus append_pending(PaxosSchedule *schedule, PaxosMessageList messages)
{
    if (messages.count > PAXOS_SCHEDULE_PENDING - schedule->pending_count) {
        return PAXOS_PANIC;
    }
    for (size_t i = 0; i < messages.count; ++i) {
        schedule->pending[schedule->pending_count++] = messages.items[i];
    }
    return PAXOS_OK;
}

static PaxosStatus install_successor(PaxosSchedule *schedule, size_t node_index,
                                     bool second, PaxosSuccessors *successors)
{
    if (successors->count < 1 || successors->count > 2) {
        return PAXOS_PANIC;
    }
    size_t chosen = second && successors->count == 2 ? 1 : 0;
    PaxosServer *next = &successors->nodes[chosen];
    PaxosMessageList messages = paxos_handler_response(next);
    PaxosStatus status = append_pending(schedule, messages);
    paxos_message_list_free(&messages);
    if (status != PAXOS_OK) {
        return status;
    }

    paxos_server_free(&schedule->nodes[node_index]);
    schedule->nodes[node_index] = *next;
    *next = (PaxosServer){0};
    return PAXOS_OK;
}

PaxosStatus paxos_schedule_step(PaxosSchedule *schedule, PaxosScheduleEvent event)
{
    if (schedule->steps >= PAXOS_SCHEDULE_STEPS ||
        schedule->pending_count > PAXOS_SCHEDULE_PENDING) {
        return PAXOS_PANIC;
    }

    const PaxosMessage *message = NULL;
    size_t node_index = event.index;
    if (network_event(event.kind)) {
        if (event.index >= schedule->pending_count) {
            return PAXOS_PANIC;
        }
        message = &schedule->pending[event.index];
        if (!eligible(event.kind, message)) {
            return PAXOS_PANIC;
        }
        if (event.kind == PAXOS_EVENT_DROP) {
            remove_pending(schedule, event.index);
            ++schedule->steps;
            return PAXOS_OK;
        }
        node_index = peer_index(message->to);
    }
    if (node_index >= PAXOS_SCHEDULE_NODES) {
        return PAXOS_PANIC;
    }

    PaxosStatus status;
    PaxosServer *node = &schedule->nodes[node_index];
    if (event.kind == PAXOS_EVENT_PROPOSE_V1 || event.kind == PAXOS_EVENT_PROPOSE_V2) {
        PaxosCommand command = {PAXOS_PROPOSE_COMMAND, proposal_value(event.kind)};
        PaxosMessageList messages = {0};
        status = paxos_send_command(node, &command, &messages);
        if (status == PAXOS_OK) {
            status = append_pending(schedule, messages);
        }
        paxos_message_list_free(&messages);
    } else {
        PaxosSuccessors successors = {0};
        if (message != NULL) {
            status = paxos_message_handler(node, message, &successors);
        } else if (event.kind == PAXOS_EVENT_TIMEOUT) {
            status = paxos_trigger_timer(node, &successors);
        } else {
            return PAXOS_PANIC;
        }
        if (status == PAXOS_OK) {
            status = install_successor(schedule, node_index, event.second_successor, &successors);
        }
        paxos_successors_free(&successors);
    }
    if (status != PAXOS_OK) {
        return status;
    }
    if (event.kind == PAXOS_EVENT_DELIVER) {
        /* HW5 appends the handler output before swapping out the delivered message. */
        remove_pending(schedule, event.index);
    }
    ++schedule->steps;
    return PAXOS_OK;
}

bool paxos_schedule_consistent(const PaxosSchedule *schedule)
{
    if (schedule->steps > PAXOS_SCHEDULE_STEPS ||
        schedule->pending_count > schedule->steps * PAXOS_SCHEDULE_NODES) {
        return false;
    }
    for (size_t i = 0; i < PAXOS_SCHEDULE_NODES; ++i) {
        const PaxosServer *node = &schedule->nodes[i];
        const PaxosServerAttribute *attr = &node->attribute;
        const PaxosProposer *p = &attr->proposer;
        if (attr->me != (PaxosInt)i || attr->peer_count != PAXOS_SCHEDULE_NODES ||
            attr->peers != peers || paxos_next_timer(node) == NULL ||
            p->responses_count != PAXOS_SCHEDULE_NODES || p->responses == NULL ||
            node->response.count != 0 || node->response.items != NULL) {
            return false;
        }
        PaxosInt seen = 0;
        for (size_t j = 0; j < PAXOS_SCHEDULE_NODES; ++j) {
            seen += p->responses[j];
        }
        if (p->response_count != seen || p->success_count < 0 || p->success_count > seen) {
            return false;
        }
    }
    for (size_t i = 0; i < schedule->pending_count; ++i) {
        const PaxosMessage *message = &schedule->pending[i];
        if (message->kind < PAXOS_PROPOSE_REQUEST || message->kind > PAXOS_DECIDE_REQUEST ||
            peer_index(message->from) == PAXOS_SCHEDULE_NODES ||
            peer_index(message->to) == PAXOS_SCHEDULE_NODES) {
            return false;
        }
    }
    return true;
}
