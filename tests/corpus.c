#include "../fuzzing/schedule.h"
#include "trace_format.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_BYTES = PAXOS_SCHEDULE_STEPS * PAXOS_SCHEDULE_BYTES_PER_STEP };

static int hex_digit(char digit)
{
    if (digit >= '0' && digit <= '9') {
        return digit - '0';
    }
    if (digit >= 'a' && digit <= 'f') {
        return digit - 'a' + 10;
    }
    if (digit >= 'A' && digit <= 'F') {
        return digit - 'A' + 10;
    }
    return -1;
}

static bool parse_input(const char *line, uint8_t data[MAX_BYTES], size_t *size)
{
    size_t length = strcspn(line, "\r\n");
    if (length > 2 * MAX_BYTES || length % 2 != 0) {
        return false;
    }
    for (size_t i = 0; i < length; i += 2) {
        int high = hex_digit(line[i]);
        int low = hex_digit(line[i + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        data[i / 2] = (uint8_t)(16 * high + low);
    }
    *size = length / 2;
    return true;
}

static void trace_state(const PaxosSchedule *schedule)
{
    for (size_t i = 0; i < PAXOS_SCHEDULE_NODES; ++i) {
        const PaxosServer *node = &schedule->nodes[i];
        trace_server("NODE", node);
        trace_outbox(node->response);
    }
    printf("PAXOS_TRACE QUEUE %zu\n", schedule->pending_count);
    for (size_t i = 0; i < schedule->pending_count; ++i) {
        trace_message("PENDING", &schedule->pending[i]);
    }
}

static const PaxosServer *find_node(const PaxosSchedule *schedule, PaxosAddress to)
{
    for (size_t i = 0; i < PAXOS_SCHEDULE_NODES; ++i) {
        PaxosAddress address;
        if (paxos_address(&schedule->nodes[i], &address) == PAXOS_OK &&
            address.length == to.length && memcmp(address.data, to.data, to.length) == 0) {
            return &schedule->nodes[i];
        }
    }
    return NULL;
}

/* Inspect all branches before the scheduler installs one of them. */
static bool trace_branches(const PaxosSchedule *schedule, PaxosScheduleEvent event)
{
    PaxosSuccessors successors = {0};
    PaxosStatus status;
    if (event.kind == PAXOS_EVENT_TIMEOUT) {
        if (event.index >= PAXOS_SCHEDULE_NODES) {
            return false;
        }
        status = paxos_trigger_timer(&schedule->nodes[event.index], &successors);
    } else if (event.kind == PAXOS_EVENT_DELIVER || event.kind == PAXOS_EVENT_DUPLICATE ||
               event.kind == PAXOS_EVENT_DROP) {
        if (event.index >= schedule->pending_count) {
            return false;
        }
        const PaxosMessage *message = &schedule->pending[event.index];
        trace_message("INPUT", message);
        if (event.kind == PAXOS_EVENT_DROP) {
            return true;
        }
        const PaxosServer *receiver = find_node(schedule, message->to);
        if (receiver == NULL) {
            return false;
        }
        status = paxos_message_handler(receiver, message, &successors);
    } else {
        return true;
    }
    if (successors.count > sizeof successors.nodes / sizeof successors.nodes[0]) {
        return false;
    }
    if (status == PAXOS_OK) {
        int chosen = successors.count == 2 && event.second_successor ? 1 : 0;
        printf("PAXOS_TRACE SUCCESSORS %zu/%s chosen=%d\n",
               successors.count, trace_boolean(successors.is_nil), chosen);
        for (size_t i = 0; i < successors.count; ++i) {
            trace_server("SUCCESSOR", &successors.nodes[i]);
            trace_outbox(successors.nodes[i].response);
        }
    }
    paxos_successors_free(&successors);
    return status == PAXOS_OK;
}

static bool run_case(size_t index, const uint8_t *data, size_t size)
{
    PaxosSchedule schedule;
    if (paxos_schedule_init(&schedule) != PAXOS_OK) {
        fprintf(stderr, "case %zu: schedule initialization failed\n", index);
        return false;
    }
    if (!paxos_schedule_consistent(&schedule)) {
        fprintf(stderr, "case %zu: inconsistent initial schedule\n", index);
        paxos_schedule_free(&schedule);
        return false;
    }
    printf("PAXOS_TRACE CASE %zu bytes=%zu\n", index, size);
    trace_state(&schedule);
    for (size_t offset = 0; offset + 1 < size; offset += PAXOS_SCHEDULE_BYTES_PER_STEP) {
        uint8_t opcode = data[offset];
        uint8_t selector = data[offset + 1];
        PaxosScheduleEvent event = paxos_schedule_decode(&schedule, opcode, selector);
        printf("PAXOS_TRACE STEP %zu opcode=%u selector=%u kind=%d index=%zu second=%s\n",
               schedule.steps, (unsigned)opcode, (unsigned)selector, (int)event.kind,
               event.index, trace_boolean(event.second_successor));
        size_t step = schedule.steps;
        if (fflush(stdout) != 0 ||
            !trace_branches(&schedule, event) ||
            paxos_schedule_step(&schedule, event) != PAXOS_OK ||
            !paxos_schedule_consistent(&schedule)) {
            fprintf(stderr, "case %zu, step %zu: replay failed\n", index, step);
            paxos_schedule_free(&schedule);
            return false;
        }
        trace_state(&schedule);
    }
    paxos_schedule_free(&schedule);
    return true;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: corpus <hex input batch> <trace output>\n");
        return EXIT_FAILURE;
    }
    FILE *input = fopen(argv[1], "r");
    if (input == NULL) {
        perror(argv[1]);
        return EXIT_FAILURE;
    }
    if (freopen(argv[2], "w", stdout) == NULL) {
        perror(argv[2]);
        fclose(input);
        return EXIT_FAILURE;
    }
    bool ok = true;
    char line[2 * MAX_BYTES + 3];
    for (size_t index = 0; ok && fgets(line, sizeof line, input) != NULL; ++index) {
        uint8_t data[MAX_BYTES];
        size_t size;
        if (!parse_input(line, data, &size)) {
            fprintf(stderr, "case %zu: invalid input encoding\n", index);
            ok = false;
        } else {
            ok = run_case(index, data, size);
        }
    }
    if (ferror(input)) {
        perror(argv[1]);
        ok = false;
    }
    fclose(input);
    if (fclose(stdout) != 0) {
        perror(argv[2]);
        ok = false;
    }
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
