#include "paxos.h"

#include <inttypes.h>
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

static const char *boolean_name(bool value)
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
        printf("b:%s", boolean_name(value.data.boolean));
        break;
    }
}

static void trace_server(const char *label, const PaxosServer *node)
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
           boolean_name(attr->timeout != NULL), paxos_server_hash(&hash_node));
}

static void trace_message(const char *label, const PaxosMessage *msg)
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
               boolean_name(msg->data.propose_response.ok),
               msg->data.propose_response.n_p, msg->data.propose_response.n_a);
        print_value(msg->data.propose_response.v_a);
        break;
    case PAXOS_ACCEPT_REQUEST:
        printf(" %" PRId64 " ", msg->data.accept_request.n);
        print_value(msg->data.accept_request.value);
        break;
    case PAXOS_ACCEPT_RESPONSE:
        printf(" %s %" PRId64, boolean_name(msg->data.accept_response.ok),
               msg->data.accept_response.n_p);
        break;
    case PAXOS_DECIDE_REQUEST:
        putchar(' ');
        print_value(msg->data.decide_request.value);
        break;
    case PAXOS_DECIDE_RESPONSE:
        printf(" %s", boolean_name(msg->data.decide_response.ok));
        break;
    default:
        abort();
    }
    printf(" hash=%016" PRIx64 "\n", paxos_message_hash(msg));
}

static void trace_outbox(PaxosMessageList outbox)
{
    printf("PAXOS_TRACE OUT %zu\n", outbox.count);
    for (size_t i = 0; i < outbox.count; ++i) {
        trace_message("MESSAGE", &outbox.items[i]);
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
           disabled.count, boolean_name(disabled.is_nil), ignored.count, boolean_name(ignored.is_nil));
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
