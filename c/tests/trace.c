#include "trace_format.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PEER_LIMIT = 4, STEP_LIMIT = 64 };

typedef struct {
    PaxosMessageList messages;
    bool delivered[PEER_LIMIT];
} TraceOutput;

static void check(bool condition, size_t line, const char *reason)
{
    if (!condition) {
        fprintf(stderr, "fixture line %zu: %s\n", line, reason);
        exit(EXIT_FAILURE);
    }
}

static PaxosValue fixture_value(const char *value, size_t line)
{
    if (strcmp(value, "-") == 0) {
        return paxos_nil();
    }
    if (strcmp(value, "v1") == 0) {
        return paxos_string(paxos_text("v1"));
    }
    check(strcmp(value, "v2") == 0, line, "unknown fixture value");
    return paxos_string(paxos_text("v2"));
}

static size_t fixture_index(const char *text, size_t limit, size_t line)
{
    char *end = NULL;
    long value = strtol(text, &end, 10);
    check(end != text && *end == '\0' && value >= 0 && (size_t)value < limit,
          line, "index out of range");
    return (size_t)value;
}

static size_t destination(const PaxosAddress *peers, size_t peer_count, PaxosAddress to)
{
    for (size_t i = 0; i < peer_count; ++i) {
        if (peers[i].length == to.length &&
            memcmp(peers[i].data, to.data, to.length) == 0) {
            return i;
        }
    }
    return peer_count;
}

static void free_case(PaxosServer nodes[PEER_LIMIT], TraceOutput *outputs, size_t count)
{
    for (size_t i = 0; i < PEER_LIMIT; ++i) {
        paxos_server_free(&nodes[i]);
    }
    for (size_t i = 0; i < count; ++i) {
        paxos_message_list_free(&outputs[i].messages);
        outputs[i] = (TraceOutput){0};
    }
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: trace <scenario file>\n");
        return EXIT_FAILURE;
    }
    FILE *fixture = fopen(argv[1], "r");
    if (fixture == NULL) {
        perror(argv[1]);
        return EXIT_FAILURE;
    }

    PaxosServer zero = {0};
    PaxosMessage decide_response = {.kind = PAXOS_DECIDE_RESPONSE};
    PaxosSuccessors disabled;
    PaxosSuccessors ignored;
    check(paxos_trigger_timer(&zero, &disabled) == PAXOS_OK, 0, "disabled timer failed");
    check(paxos_message_handler(&zero, &decide_response, &ignored) == PAXOS_OK,
          0, "ignored message failed");
    printf("PAXOS_TRACE EMPTY disabled=%zu/%s ignored=%zu/%s\n",
           disabled.count, trace_boolean(disabled.is_nil), ignored.count, trace_boolean(ignored.is_nil));
    paxos_successors_free(&disabled);
    paxos_successors_free(&ignored);

    const PaxosAddress peers[] = {
        paxos_text("s1"), paxos_text("s2"), paxos_text("s3"), paxos_text("s4"),
    };
    PaxosServer nodes[PEER_LIMIT] = {0};
    TraceOutput outputs[STEP_LIMIT] = {0};
    size_t peer_count = 0;
    size_t step = 0;
    size_t line_number = 0;
    char line[192];
    while (fgets(line, sizeof line, fixture) != NULL) {
        ++line_number;
        char field[7][32];
        int count = sscanf(line, "%31s %31s %31s %31s %31s %31s %31s",
                           field[0], field[1], field[2], field[3], field[4], field[5], field[6]);
        if (count < 1 || field[0][0] == '#') {
            continue;
        }
        if (strcmp(field[0], "init") == 0) {
            check(count >= 3 && count <= PEER_LIMIT + 2, line_number, "bad init");
            free_case(nodes, outputs, step);
            step = 0;
            peer_count = (size_t)(count - 2);
            printf("PAXOS_TRACE CASE %s\n", field[1]);
            for (size_t i = 0; i < peer_count; ++i) {
                PaxosValue initial = fixture_value(field[i + 2], line_number);
                check(paxos_new_server(&nodes[i], peers, peer_count, (int64_t)i, initial) == PAXOS_OK,
                      line_number, "new server failed");
                trace_server("INITIAL", &nodes[i]);
            }
            continue;
        }

        check(count >= 4 && count <= 5 && fixture_index(field[1], STEP_LIMIT, line_number) == step,
              line_number, "bad step");
        printf("PAXOS_TRACE STEP");
        for (int i = 0; i < count; ++i) {
            printf(" %s", field[i]);
        }
        putchar('\n');

        PaxosSuccessors successors = {0};
        size_t target;
        const char *branch;
        if (strcmp(field[0], "command") == 0) {
            target = fixture_index(field[2], peer_count, line_number);
            PaxosCommand command = {
                .kind = PAXOS_PROPOSE_COMMAND,
                .value = fixture_value(field[3], line_number),
            };
            check(paxos_send_command(&nodes[target], &command, &outputs[step].messages) == PAXOS_OK,
                  line_number, "command failed");
            trace_server("COMMAND", &nodes[target]);
            trace_outbox(outputs[step].messages);
            ++step;
            continue;
        }
        if (strcmp(field[0], "timer") == 0) {
            target = fixture_index(field[2], peer_count, line_number);
            branch = field[3];
            check(paxos_trigger_timer(&nodes[target], &successors) == PAXOS_OK,
                  line_number, "timer failed");
        } else {
            bool remove = strcmp(field[0], "deliver") == 0;
            check(count == 5 && (remove || strcmp(field[0], "duplicate") == 0),
                  line_number, "bad delivery");
            TraceOutput *output = &outputs[fixture_index(field[2], step, line_number)];
            size_t index = fixture_index(field[3], output->messages.count, line_number);
            check(index < PEER_LIMIT && !output->delivered[index],
                  line_number, "message was already removed or index is out of range");
            output->delivered[index] = remove;
            const PaxosMessage *msg = &output->messages.items[index];
            target = destination(peers, peer_count, msg->to);
            check(target < peer_count, line_number, "unknown destination");
            branch = field[4];
            trace_message("INPUT", msg);
            check(paxos_message_handler(&nodes[target], msg, &successors) == PAXOS_OK,
                  line_number, "message handler failed");
        }

        trace_server("PARENT", &nodes[target]);
        trace_outbox(nodes[target].response);
        printf("PAXOS_TRACE SUCCESSORS %zu\n", successors.count);
        for (size_t i = 0; i < successors.count; ++i) {
            trace_server("SUCCESSOR", &successors.nodes[i]);
            trace_outbox(successors.nodes[i].response);
        }
        size_t chosen = fixture_index(branch, successors.count, line_number);
        paxos_server_free(&nodes[target]);
        nodes[target] = successors.nodes[chosen];
        successors.nodes[chosen] = (PaxosServer){0};
        paxos_successors_free(&successors);
        outputs[step].messages = paxos_handler_response(&nodes[target]);
        ++step;
    }
    check(!ferror(fixture), line_number, "read failed");
    fclose(fixture);
    free_case(nodes, outputs, step);
    return EXIT_SUCCESS;
}
