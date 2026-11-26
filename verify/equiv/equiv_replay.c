/*
 * Experiment R10: path replay on live C objects.
 *
 * equiv_c.c rebuilds a clean PaxosServer for every record, so it cannot see
 * problems that only show up after several handler calls on the same heap
 * objects. This driver starts from three servers made by paxos_new_server
 * and executes whole paths, step by step, only with objects the real
 * handlers returned. Nothing is rebuilt from text along a path.
 *
 * The network follows go_original/pkg/base/state.go exactly:
 *   D i j  deliver message i: node := successor j, outbox appended, then
 *          network[i] = network[last] and the network shrinks by one;
 *   U i j  duplicate: the same without removing the message;
 *   X i    drop: remove message i the same way;
 *   T n j  timer of node n, take successor j, outbox appended.
 *
 * Input 1: the path file written by equiv_scen_test.go (one path to every
 * global state, the expected state at its end, the handler events enabled
 * there). Input 2: the output of equiv_c for the same scenario.
 *
 * Checks:
 *   every step   the message at index i is the one the path names; every
 *                handler status is PAXOS_OK; (c) all three live nodes have
 *                peer_count == 3 and proposer.responses_count == 3;
 *   path end (a) the three live nodes and the ordered network encode to
 *                exactly the Go text;
 *            (b) for every enabled handler event, the successors computed
 *                from the LIVE node equal the text equiv_c computed from a
 *                REBUILT node for the same (state, event); the live node is
 *                unchanged by that call.
 *
 * usage: equiv_replay <path file> <equiv_c output>
 * exit:  0 no difference, 2 bad input, 3 at least one difference
 */
#include "equiv_codec.h"

/* ---- results of equiv_c, indexed by "STATE\nEVENT" ---------------------- */

typedef struct {
    char *key;
    char *body;
} Result;

static Result *results = NULL;
static size_t result_count = 0;

static int result_compare(const void *left, const void *right)
{
    return strcmp(((const Result *)left)->key, ((const Result *)right)->key);
}

static char *join2(const char *first, const char *second)
{
    size_t a = strlen(first), b = strlen(second);
    char *text = must(malloc(a + b + 2));
    memcpy(text, first, a);
    text[a] = '\n';
    memcpy(text + a + 1, second, b + 1);
    return text;
}

static void load_results(const char *path)
{
    input_name = path;
    line_number = 0;
    FILE *in = fopen(path, "r");
    if (in == NULL) {
        perror(path);
        exit(2);
    }
    char *line = NULL;
    size_t capacity = 0, room = 0;
    if (!read_line(in, &line, &capacity) || strcmp(line, "EQUIV_FORMAT 1") != 0 ||
        !read_line(in, &line, &capacity) || strncmp(line, "PEERS ", 6) != 0) {
        die("bad header");
    }
    while (read_line(in, &line, &capacity)) {
        (void)after(line, "REC ");
        if (!read_line(in, &line, &capacity)) {
            die("truncated record");
        }
        char *state = must(strdup(after(line, "STATE ")));
        if (!read_line(in, &line, &capacity)) {
            die("truncated record");
        }
        char *key = join2(state, after(line, "EVENT "));
        free(state);
        char *body = NULL;
        size_t size = 0;
        FILE *memory = must(open_memstream(&body, &size));
        for (;;) {
            if (!read_line(in, &line, &capacity)) {
                die("record without END");
            }
            if (strcmp(line, "END") == 0) {
                break;
            }
            fprintf(memory, "%s\n", line);
        }
        fclose(memory);
        if (result_count == room) {
            room = room == 0 ? 256 : room * 2;
            results = must(realloc(results, room * sizeof(*results)));
        }
        results[result_count++] = (Result){key, must(body)};
    }
    free(line);
    fclose(in);
    qsort(results, result_count, sizeof(*results), result_compare);
}

static const char *find_result(const char *key)
{
    Result probe = {(char *)key, NULL};
    Result *hit = bsearch(&probe, results, result_count, sizeof(*results), result_compare);
    return hit == NULL ? NULL : hit->body;
}

/* ---- the live world ----------------------------------------------------- */

enum { NODES = 3 };

typedef struct {
    PaxosServer nodes[NODES];
    PaxosMessage *network;
    size_t count, room;
} World;

static PaxosAddress peers[MAX_PEERS];
static size_t peer_count = 0;
static PaxosValue initial_values[NODES];

static size_t differences = 0;

static void difference(size_t path, const char *what, const char *have, const char *want)
{
    if (++differences <= 5) {
        fprintf(stderr, "equiv_replay: DIFFERENCE path %zu: %s\n  have %s\n  want %s\n",
                path, what, have, want);
    }
}

static void world_start(World *world)
{
    *world = (World){0};
    for (size_t i = 0; i < NODES; ++i) {
        if (paxos_new_server(&world->nodes[i], peers, peer_count, (PaxosInt)i,
                             initial_values[i]) != PAXOS_OK) {
            die("paxos_new_server failed");
        }
    }
}

static void world_free(World *world)
{
    for (size_t i = 0; i < NODES; ++i) {
        paxos_server_free(&world->nodes[i]);
    }
    free(world->network);
    *world = (World){0};
}

/* State.Receive: append the outbox in order. Takes ownership of the list. */
static void world_receive(World *world, PaxosMessageList outbox)
{
    if (world->count + outbox.count > world->room) {
        world->room = (world->count + outbox.count) * 2;
        world->network = must(realloc(world->network, world->room * sizeof(PaxosMessage)));
    }
    for (size_t i = 0; i < outbox.count; ++i) {
        world->network[world->count++] = outbox.items[i];
    }
    paxos_message_list_free(&outbox);
}

/* State.DeleteMessage: the last message moves into the hole. */
static void world_delete(World *world, size_t index)
{
    world->network[index] = world->network[world->count - 1];
    --world->count;
}

static size_t node_of(PaxosAddress address)
{
    for (size_t i = 0; i < peer_count; ++i) {
        if (peers[i].length == address.length &&
            memcmp(peers[i].data, address.data, address.length) == 0) {
            return i;
        }
    }
    die("message addressed to an unknown node");
    return 0;
}

/* State.UpdateNode: the chosen successor replaces the node, its outbox goes
 * to the network, the other successors and the old node are freed. */
static void world_take(World *world, size_t node, PaxosSuccessors *successors, size_t choice)
{
    if (choice >= successors->count) {
        die("path takes a successor the C handler did not return");
    }
    world_receive(world, paxos_handler_response(&successors->nodes[choice]));
    paxos_server_free(&world->nodes[node]);
    world->nodes[node] = successors->nodes[choice];
    successors->nodes[choice] = (PaxosServer){0};
    paxos_successors_free(successors);
}

static size_t shape_checks = 0, shape_bad = 0;

static void check_shape(const World *world, size_t path)
{
    for (size_t i = 0; i < NODES; ++i) {
        ++shape_checks;
        if (world->nodes[i].attribute.peer_count != 3 ||
            world->nodes[i].attribute.proposer.responses_count != 3 ||
            world->nodes[i].attribute.proposer.responses == NULL ||
            world->nodes[i].attribute.peers != peers) {
            ++shape_bad;
            difference(path, "peer_count / responses_count", "not 3", "3");
        }
    }
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: equiv_replay <path file> <equiv_c output>\n");
        return 2;
    }
    load_results(argv[2]);

    input_name = argv[1];
    line_number = 0;
    FILE *in = fopen(argv[1], "r");
    if (in == NULL) {
        perror(argv[1]);
        return 2;
    }
    char *line = NULL;
    size_t capacity = 0;
    if (!read_line(in, &line, &capacity) || strcmp(line, "EQUIV_PATHS 1") != 0) {
        die("missing EQUIV_PATHS 1 header");
    }
    if (!read_line(in, &line, &capacity)) {
        die("missing PEERS");
    }
    Tokens peer_tokens, init_tokens;
    tokens_split(&peer_tokens, after(line, "PEERS "));
    if (peer_tokens.count != NODES) {
        die("this driver needs exactly three peers");
    }
    peer_count = peer_tokens.count;
    for (size_t i = 0; i < peer_count; ++i) {
        peers[i] = (PaxosAddress){peer_tokens.items[i], strlen(peer_tokens.items[i])};
    }
    if (!read_line(in, &line, &capacity)) {
        die("missing INIT");
    }
    tokens_split(&init_tokens, after(line, "INIT "));
    if (init_tokens.count != NODES) {
        die("INIT needs three values");
    }
    for (size_t i = 0; i < NODES; ++i) {
        initial_values[i] = decode_value(init_tokens.items[i]); /* bytes live until exit */
    }

    size_t paths = 0, steps = 0, handler_calls = 0, status_bad = 0;
    size_t states_equal = 0, states_differ = 0;
    size_t enabled = 0, successors_equal = 0, successors_differ = 0, missing = 0, mutated = 0;
    size_t longest = 0;

    while (read_line(in, &line, &capacity)) {
        size_t id = 0, length = 0;
        if (sscanf(line, "PATH %zu %zu", &id, &length) != 2) {
            die("expected PATH");
        }
        if (length > longest) {
            longest = length;
        }
        World world;
        world_start(&world);
        check_shape(&world, id);

        for (size_t s = 0; s < length; ++s) {
            if (!read_line(in, &line, &capacity)) {
                die("truncated path");
            }
            ++steps;
            Tokens t;
            tokens_split(&t, line);
            char kind = t.items[0][0];
            if (strlen(t.items[0]) != 1 || t.count < 2) {
                die("bad step");
            }
            size_t index = (size_t)decode_int(t.items[1]);
            PaxosSuccessors successors;
            if (kind == 'T') {
                if (t.count != 3 || index >= NODES) {
                    die("bad timer step");
                }
                ++handler_calls;
                if (paxos_trigger_timer(&world.nodes[index], &successors) != PAXOS_OK) {
                    ++status_bad;
                    die("timer status is not PAXOS_OK on a path");
                }
                world_take(&world, index, &successors, (size_t)decode_int(t.items[2]));
            } else if (kind == 'D' || kind == 'U' || kind == 'X') {
                if (index >= world.count) {
                    die("step names a message index outside the live network");
                }
                /* The live message at that index must be the one Go delivered. */
                size_t first = kind == 'X' ? 2 : 3;
                char *have = message_text(&world.network[index]);
                size_t offset = 0;
                for (size_t k = 0; k < first; ++k) {
                    offset += strlen(t.items[k]) + 1;
                }
                if (strcmp(have, line + offset) != 0) {
                    difference(id, "message at the step index", have, line + offset);
                    die("live network diverged from the Go network; cannot continue this file");
                }
                free(have);
                if (kind == 'X') {
                    world_delete(&world, index);
                } else {
                    PaxosMessage message = world.network[index];
                    size_t node = node_of(message.to);
                    ++handler_calls;
                    if (paxos_message_handler(&world.nodes[node], &message, &successors) != PAXOS_OK) {
                        ++status_bad;
                        die("handler status is not PAXOS_OK on a path");
                    }
                    world_take(&world, node, &successors, (size_t)decode_int(t.items[2]));
                    if (kind == 'D') {
                        world_delete(&world, index);
                    }
                }
            } else {
                die("unknown step kind");
            }
            tokens_free(&t);
            check_shape(&world, id);
        }

        /* (a) live state against the Go state at the end of the path. */
        bool equal = true;
        for (size_t i = 0; i < NODES; ++i) {
            if (!read_line(in, &line, &capacity)) {
                die("truncated expectation");
            }
            char *have = server_text(&world.nodes[i]);
            if (strcmp(have, after(line, "NODE ")) != 0) {
                equal = false;
                difference(id, "node state", have, line + 5);
            }
            free(have);
        }
        size_t pending = 0;
        if (!read_line(in, &line, &capacity) || sscanf(line, "NET %zu", &pending) != 1) {
            die("expected NET");
        }
        if (pending != world.count) {
            equal = false;
            difference(id, "number of pending messages", "(live count)", line);
        }
        for (size_t k = 0; k < pending; ++k) {
            if (!read_line(in, &line, &capacity)) {
                die("truncated expectation");
            }
            if (k < world.count) {
                char *have = message_text(&world.network[k]);
                if (strcmp(have, line) != 0) {
                    equal = false;
                    difference(id, "pending message", have, line);
                }
                free(have);
            }
        }
        if (equal) {
            ++states_equal;
        } else {
            ++states_differ;
        }

        /* (b) every enabled handler event, from the live node. */
        size_t events = 0;
        if (!read_line(in, &line, &capacity) || sscanf(line, "ENABLED %zu", &events) != 1) {
            die("expected ENABLED");
        }
        for (size_t k = 0; k < events; ++k) {
            if (!read_line(in, &line, &capacity)) {
                die("truncated enabled list");
            }
            size_t index = 0;
            char kind = 0;
            if (sscanf(line, "%c %zu", &kind, &index) != 2 || (kind != 'M' && kind != 'T')) {
                die("bad enabled event");
            }
            ++enabled;
            size_t node = index;
            PaxosMessage message = {0};
            if (kind == 'M') {
                if (index >= world.count) {
                    /* already reported under (a) */
                    ++successors_differ;
                    continue;
                }
                message = world.network[index];
                node = node_of(message.to);
            } else if (index >= NODES) {
                die("bad timer node");
            }
            char *state = server_text(&world.nodes[node]);
            char *event = event_text(kind == 'T', &message);
            char *key = join2(state, event);
            PaxosSuccessors successors;
            ++handler_calls;
            PaxosStatus status = kind == 'T'
                ? paxos_trigger_timer(&world.nodes[node], &successors)
                : paxos_message_handler(&world.nodes[node], &message, &successors);
            char *have = result_text(status, &successors);
            paxos_successors_free(&successors);
            const char *want = find_result(key);
            if (want == NULL) {
                ++missing;
                difference(id, "no equiv_c result for this (state, event)", key, "(a record)");
            } else if (strcmp(have, want) == 0) {
                ++successors_equal;
            } else {
                ++successors_differ;
                difference(id, "successors from the live node", have, want);
            }
            char *again = server_text(&world.nodes[node]);
            if (strcmp(again, state) != 0) {
                ++mutated;
                difference(id, "live node changed by a handler call", again, state);
            }
            free(again);
            free(have);
            free(key);
            free(event);
            free(state);
        }
        if (!read_line(in, &line, &capacity) || strcmp(line, "END") != 0) {
            die("expected END");
        }
        check_shape(&world, id);
        world_free(&world);
        ++paths;
    }

    tokens_free(&peer_tokens);
    tokens_free(&init_tokens);
    free(line);
    fclose(in);
    for (size_t i = 0; i < result_count; ++i) {
        free(results[i].key);
        free(results[i].body);
    }
    free(results);

    printf("EQUIV_REPLAY paths=%zu steps=%zu longest_path=%zu handler_calls=%zu status_not_ok=%zu "
           "states_checked=%zu state_equal=%zu state_differ=%zu "
           "enabled_events=%zu successors_equal=%zu successors_differ=%zu missing_in_evaluator=%zu "
           "live_node_mutated=%zu shape_checks=%zu shape_bad=%zu evaluator_records=%zu\n",
           paths, steps, longest, handler_calls, status_bad, paths, states_equal, states_differ,
           enabled, successors_equal, successors_differ, missing, mutated, shape_checks, shape_bad,
           result_count);
    return differences == 0 ? 0 : 3;
}
