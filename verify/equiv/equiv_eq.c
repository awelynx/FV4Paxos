/*
 * Experiment R11: the equality helpers.
 *
 * Input: the file written by equiv_scen_test.go (EQUIV_EQ): every distinct
 * canonical node state and message seen in a scenario, and the results of Go
 * (*Server).Equals and of the Go message Equals on every ordered pair.
 *
 * Every node and message is rebuilt from its canonical text, then
 * paxos_server_equals and paxos_message_equals from the real paxos.c are
 * called on every ordered pair and compared with the Go answer.
 *
 * Separately it counts the pairs that BOTH sides call equal although the
 * canonical texts differ, and which canonical fields differ in those pairs.
 * That is a property of the helpers themselves, not a Go/C difference.
 *
 * usage: equiv_eq <eq file>
 * exit:  0 Go and C agree on every pair, 2 bad input, 3 disagreement
 */
#include "equiv_codec.h"

static const char *const node_fields[15] = {
    "me", "np", "na", "va", "agreed", "n", "phase", "max", "value",
    "success", "responses", "bits", "session", "initial", "timer"
};

/* Token positions of a canonical message: kind from to session payload... */
static const char *message_field(const char *kind, size_t index)
{
    static const char *const common[4] = {"kind", "from", "to", "session"};
    if (index < 4) {
        return common[index];
    }
    if (strcmp(kind, "PRS") == 0) {
        static const char *const names[4] = {"ok", "n_p", "n_a", "v_a"};
        return names[index - 4];
    }
    if (strcmp(kind, "ARS") == 0) {
        return index == 4 ? "ok" : "n_p";
    }
    if (strcmp(kind, "ARQ") == 0) {
        return index == 4 ? "n" : "v";
    }
    if (strcmp(kind, "PRQ") == 0) {
        return "n";
    }
    if (strcmp(kind, "DRQ") == 0) {
        return "v";
    }
    return "ok";
}

static char **read_matrix(FILE *in, char **line, size_t *capacity, size_t n)
{
    char **rows = must(calloc(n == 0 ? 1 : n, sizeof(*rows)));
    for (size_t i = 0; i < n; ++i) {
        if (!read_line(in, line, capacity) || strlen(*line) != n) {
            die("bad matrix row");
        }
        rows[i] = must(strdup(*line));
    }
    return rows;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: equiv_eq <eq file>\n");
        return 2;
    }
    input_name = argv[1];
    FILE *in = fopen(argv[1], "r");
    if (in == NULL) {
        perror(argv[1]);
        return 2;
    }
    char *line = NULL;
    size_t capacity = 0;
    if (!read_line(in, &line, &capacity) || strcmp(line, "EQUIV_EQ 1") != 0) {
        die("missing EQUIV_EQ 1 header");
    }
    if (!read_line(in, &line, &capacity)) {
        die("missing PEERS");
    }
    Tokens peer_tokens;
    tokens_split(&peer_tokens, after(line, "PEERS "));
    if (peer_tokens.count > MAX_PEERS) {
        die("too many peers");
    }
    PaxosAddress peers[MAX_PEERS];
    size_t peer_count = peer_tokens.count;
    for (size_t i = 0; i < peer_count; ++i) {
        peers[i] = (PaxosAddress){peer_tokens.items[i], strlen(peer_tokens.items[i])};
    }

    /* ---- nodes ---- */
    size_t n = 0;
    if (!read_line(in, &line, &capacity) || sscanf(line, "NODES %zu", &n) != 1) {
        die("expected NODES");
    }
    Tokens *node_tokens = must(calloc(n == 0 ? 1 : n, sizeof(*node_tokens)));
    PaxosServer *nodes = must(calloc(n == 0 ? 1 : n, sizeof(*nodes)));
    size_t roundtrip_bad = 0;
    for (size_t i = 0; i < n; ++i) {
        if (!read_line(in, &line, &capacity)) {
            die("truncated node list");
        }
        tokens_split(&node_tokens[i], line);
        decode_server(&node_tokens[i], peers, peer_count, &nodes[i]);
        char *again = server_text(&nodes[i]);
        if (strcmp(again, line) != 0) {
            ++roundtrip_bad;
        }
        free(again);
    }
    char **go_nodes = read_matrix(in, &line, &capacity, n);

    size_t node_pairs = 0, node_go_equal = 0, node_c_equal = 0, node_agree = 0, node_disagree = 0;
    size_t node_status_bad = 0, node_diagonal_equal = 0, node_blind = 0;
    size_t node_blind_field[15] = {0};
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = 0; j < n; ++j) {
            ++node_pairs;
            bool c_equal = false;
            if (paxos_server_equals(&nodes[i], &nodes[j], &c_equal) != PAXOS_OK) {
                ++node_status_bad;
            }
            bool go_equal = go_nodes[i][j] == '1';
            node_go_equal += go_equal;
            node_c_equal += c_equal;
            if (go_equal == c_equal) {
                ++node_agree;
            } else if (++node_disagree <= 5) {
                fprintf(stderr, "equiv_eq: NODE DISAGREEMENT go=%d c=%d (rows %zu, %zu)\n",
                        go_equal, c_equal, i, j);
            }
            if (i == j) {
                node_diagonal_equal += go_equal && c_equal;
            } else if (go_equal && c_equal) {
                /* Distinct canonical texts, yet equal for both helpers. */
                ++node_blind;
                for (size_t f = 0; f < 15; ++f) {
                    if (strcmp(node_tokens[i].items[f], node_tokens[j].items[f]) != 0) {
                        ++node_blind_field[f];
                    }
                }
            }
        }
    }

    /* ---- messages ---- */
    size_t m = 0;
    if (!read_line(in, &line, &capacity) || sscanf(line, "MSGS %zu", &m) != 1) {
        die("expected MSGS");
    }
    Tokens *message_tokens = must(calloc(m == 0 ? 1 : m, sizeof(*message_tokens)));
    PaxosMessage *messages = must(calloc(m == 0 ? 1 : m, sizeof(*messages)));
    for (size_t i = 0; i < m; ++i) {
        if (!read_line(in, &line, &capacity)) {
            die("truncated message list");
        }
        tokens_split(&message_tokens[i], line);
        decode_message(&message_tokens[i], 0, &messages[i]);
        char *again = message_text(&messages[i]);
        if (strcmp(again, line) != 0) {
            ++roundtrip_bad;
        }
        free(again);
    }
    char **go_messages = read_matrix(in, &line, &capacity, m);
    if (!read_line(in, &line, &capacity) || strcmp(line, "END") != 0) {
        die("expected END");
    }

    size_t msg_pairs = 0, msg_go_equal = 0, msg_c_equal = 0, msg_agree = 0, msg_disagree = 0;
    size_t msg_diagonal_equal = 0, msg_blind = 0;
    char blind_fields[256] = "";
    size_t blind_field_counts[8] = {0};
    const char *blind_field_names[8] = {0};
    for (size_t i = 0; i < m; ++i) {
        for (size_t j = 0; j < m; ++j) {
            ++msg_pairs;
            bool c_equal = paxos_message_equals(&messages[i], &messages[j]);
            bool go_equal = go_messages[i][j] == '1';
            msg_go_equal += go_equal;
            msg_c_equal += c_equal;
            if (go_equal == c_equal) {
                ++msg_agree;
            } else if (++msg_disagree <= 5) {
                fprintf(stderr, "equiv_eq: MESSAGE DISAGREEMENT go=%d c=%d (rows %zu, %zu)\n",
                        go_equal, c_equal, i, j);
            }
            if (i == j) {
                msg_diagonal_equal += go_equal && c_equal;
            } else if (go_equal && c_equal) {
                ++msg_blind;
                const Tokens *a = &message_tokens[i], *b = &message_tokens[j];
                for (size_t f = 0; f < a->count && f < b->count; ++f) {
                    if (strcmp(a->items[f], b->items[f]) == 0) {
                        continue;
                    }
                    const char *name = message_field(a->items[0], f);
                    for (size_t k = 0; k < 8; ++k) {
                        if (blind_field_names[k] == NULL) {
                            blind_field_names[k] = name;
                        }
                        if (strcmp(blind_field_names[k], name) == 0) {
                            ++blind_field_counts[k];
                            break;
                        }
                    }
                }
            }
        }
    }
    for (size_t k = 0; k < 8 && blind_field_names[k] != NULL; ++k) {
        size_t used = strlen(blind_fields);
        snprintf(blind_fields + used, sizeof(blind_fields) - used, " %s=%zu",
                 blind_field_names[k], blind_field_counts[k]);
    }

    printf("EQUIV_EQ_NODES nodes=%zu ordered_pairs=%zu go_equal=%zu c_equal=%zu agree=%zu disagree=%zu "
           "c_status_not_ok=%zu diagonal_equal_both=%zu equal_both_but_canonical_differs=%zu\n",
           n, node_pairs, node_go_equal, node_c_equal, node_agree, node_disagree,
           node_status_bad, node_diagonal_equal, node_blind);
    printf("EQUIV_EQ_NODES_BLIND_FIELDS");
    for (size_t f = 0; f < 15; ++f) {
        if (node_blind_field[f] != 0) {
            printf(" %s=%zu", node_fields[f], node_blind_field[f]);
        }
    }
    printf("\n");
    printf("EQUIV_EQ_MESSAGES messages=%zu ordered_pairs=%zu go_equal=%zu c_equal=%zu agree=%zu disagree=%zu "
           "diagonal_equal_both=%zu equal_both_but_canonical_differs=%zu\n",
           m, msg_pairs, msg_go_equal, msg_c_equal, msg_agree, msg_disagree,
           msg_diagonal_equal, msg_blind);
    printf("EQUIV_EQ_MESSAGES_BLIND_FIELDS%s\n", blind_fields);
    printf("EQUIV_EQ_ROUNDTRIP bad=%zu\n", roundtrip_bad);

    for (size_t i = 0; i < n; ++i) {
        paxos_server_free(&nodes[i]);
        tokens_free(&node_tokens[i]);
        free(go_nodes[i]);
    }
    for (size_t i = 0; i < m; ++i) {
        tokens_free(&message_tokens[i]);
        free(go_messages[i]);
    }
    free(nodes);
    free(node_tokens);
    free(go_nodes);
    free(messages);
    free(message_tokens);
    free(go_messages);
    tokens_free(&peer_tokens);
    free(line);
    fclose(in);
    return node_disagree == 0 && msg_disagree == 0 && node_status_bad == 0 && roundtrip_bad == 0 ? 0 : 3;
}
