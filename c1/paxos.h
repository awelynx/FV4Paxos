#ifndef FV4PAXOS_PAXOS_H
#define FV4PAXOS_PAXOS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The source baseline runs on Go amd64, where int is signed and 64-bit. */
typedef int64_t PaxosInt;

/* Borrowed, immutable bytes. Length is explicit, as in Go strings. */
typedef struct {
    const char *data;
    size_t length;
} PaxosString;

typedef PaxosString PaxosAddress;

typedef enum {
    PAXOS_VALUE_NIL,
    PAXOS_VALUE_STRING,
    PAXOS_VALUE_ADDRESS,
    PAXOS_VALUE_INT,
    PAXOS_VALUE_BOOL
} PaxosValueKind;

typedef struct {
    PaxosValueKind kind;
    union {
        PaxosString text;
        PaxosInt integer;
        bool boolean;
    } data;
} PaxosValue;

PaxosString paxos_text(const char *text);
PaxosValue paxos_nil(void);
PaxosValue paxos_string(PaxosString text);
PaxosValue paxos_address_value(PaxosAddress address);
PaxosValue paxos_int(PaxosInt integer);
PaxosValue paxos_bool(bool boolean);
bool paxos_value_equals(PaxosValue left, PaxosValue right);

typedef enum {
    PAXOS_UNKNOWN_MESSAGE,
    PAXOS_PROPOSE_REQUEST,
    PAXOS_PROPOSE_RESPONSE,
    PAXOS_ACCEPT_REQUEST,
    PAXOS_ACCEPT_RESPONSE,
    PAXOS_DECIDE_REQUEST,
    PAXOS_DECIDE_RESPONSE
} PaxosMessageKind;

typedef struct {
    PaxosMessageKind kind;
    PaxosAddress from;
    PaxosAddress to;
    PaxosInt session_id;
    union {
        struct { PaxosInt n; } propose_request;
        struct { bool ok; PaxosInt n_p, n_a; PaxosValue v_a; } propose_response;
        struct { PaxosInt n; PaxosValue value; } accept_request;
        struct { bool ok; PaxosInt n_p; } accept_response;
        struct { PaxosValue value; } decide_request;
        struct { bool ok; } decide_response;
    } data;
} PaxosMessage;

typedef struct {
    PaxosMessage *items;
    size_t count;
} PaxosMessageList;

typedef enum {
    PAXOS_PHASE_NONE,
    PAXOS_PHASE_PROPOSE,
    PAXOS_PHASE_ACCEPT,
    PAXOS_PHASE_DECIDE
} PaxosPhase;

typedef struct {
    PaxosInt n;
    PaxosPhase phase;
    PaxosInt n_a_max;
    PaxosValue value;
    PaxosInt success_count;
    PaxosInt response_count;
    bool *responses;
    size_t responses_count;
    PaxosInt session_id;
    PaxosValue initial_value;
} PaxosProposer;

typedef struct PaxosTimeoutTimer PaxosTimeoutTimer;

typedef struct {
    const PaxosAddress *peers;
    size_t peer_count;
    PaxosInt me;
    PaxosInt n_p;
    PaxosInt n_a;
    PaxosValue v_a;
    PaxosValue agreed_value;
    PaxosProposer proposer;
    const PaxosTimeoutTimer *timeout;
} PaxosServerAttribute;

typedef struct {
    PaxosMessageList response;
    PaxosServerAttribute attribute;
} PaxosServer;

typedef struct {
    PaxosServer nodes[2];
    size_t count;
    bool is_nil; /* A disabled timer returns a nil slice in Go. */
} PaxosSuccessors;

typedef enum {
    PAXOS_UNKNOWN_COMMAND,
    PAXOS_PROPOSE_COMMAND
} PaxosCommandKind;

typedef struct {
    PaxosCommandKind kind;
    PaxosValue value;
} PaxosCommand;

typedef enum {
    PAXOS_OK,
    PAXOS_NO_MEMORY,
    PAXOS_PANIC
} PaxosStatus;

/*
 * Non-NULL pointers are required for server and output arguments. Outputs
 * must not alias inputs or contain storage the caller still owns. Server
 * copies own independent response bits and outboxes. They borrow the peer
 * array and the bytes in addresses and values; these must outlive all uses.
 * PAXOS_PANIC indicates a source-style invalid index.
 */
PaxosStatus paxos_new_server(PaxosServer *out, const PaxosAddress *peers,
                             size_t peer_count, PaxosInt me, PaxosValue proposed_value);
PaxosStatus paxos_server_copy(const PaxosServer *server, PaxosServer *out);
PaxosStatus paxos_start_propose(PaxosServer *server);
PaxosStatus paxos_message_handler(const PaxosServer *server, const PaxosMessage *message,
                                  PaxosSuccessors *out);
PaxosStatus paxos_trigger_timer(const PaxosServer *server, PaxosSuccessors *out);

/* The caller takes the drained list, then hands it to the simulated network. */
PaxosMessageList paxos_handler_response(PaxosServer *server);
PaxosStatus paxos_send_command(PaxosServer *server, const PaxosCommand *command,
                               PaxosMessageList *network_output);
PaxosStatus paxos_set_response(PaxosServer *server, const PaxosMessageList *response);
void paxos_message_list_free(PaxosMessageList *list);
void paxos_server_free(PaxosServer *server);
void paxos_successors_free(PaxosSuccessors *successors);

const PaxosTimeoutTimer *paxos_next_timer(const PaxosServer *server);
PaxosInt paxos_timer_remaining_time(const PaxosTimeoutTimer *timer);
void paxos_timer_wait(const PaxosTimeoutTimer *timer, PaxosInt elapsed);
const char *paxos_phase_name(PaxosPhase phase);
PaxosStatus paxos_address(const PaxosServer *server, PaxosAddress *address);

/* The snapshot owns its response bits and borrows peers and value bytes.
 * Free it with paxos_server_attribute_free after the final read. */
PaxosStatus paxos_server_attribute(const PaxosServer *server, PaxosServerAttribute *out);
void paxos_server_attribute_free(PaxosServerAttribute *attribute);

bool paxos_message_equals(const PaxosMessage *left, const PaxosMessage *right);
PaxosStatus paxos_server_equals(const PaxosServer *server, const PaxosServer *other, bool *equal);
uint64_t paxos_message_hash(const PaxosMessage *message);
uint64_t paxos_server_hash(const PaxosServer *server);

#endif
