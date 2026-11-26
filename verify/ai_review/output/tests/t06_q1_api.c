/* H6 (Q1): memory safety of the API on its edge cases and on its
 * out-of-memory paths. INCLUDES_PAXOS_C: this file #includes paxos.c so that
 * malloc/calloc/realloc/free can be wrapped (allocation balance + injected
 * allocation failures). hash.c is linked normally. ASan/UBSan do the rest. */
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static long live_blocks, alloc_calls, fail_at = -1, injected;

static bool should_fail(void)
{
    if (alloc_calls++ == fail_at) {
        injected++;
        return true;
    }
    return false;
}
static void *w_malloc(size_t size)
{
    if (should_fail()) return NULL;
    void *p = malloc(size);
    live_blocks += p != NULL;
    return p;
}
static void *w_calloc(size_t count, size_t size)
{
    if (should_fail()) return NULL;
    void *p = calloc(count, size);
    live_blocks += p != NULL;
    return p;
}
static void *w_realloc(void *old, size_t size)
{
    if (should_fail()) return NULL;
    void *p = realloc(old, size);
    if (old == NULL && p != NULL) live_blocks++;
    return p;
}
static void w_free(void *p)
{
    live_blocks -= p != NULL;
    free(p);
}

#define malloc w_malloc
#define calloc w_calloc
#define realloc w_realloc
#define free w_free
#include "paxos.c"
#undef malloc
#undef calloc
#undef realloc
#undef free

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            printf("CHECK FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            exit(1);                                                             \
        }                                                                        \
    } while (0)

static const PaxosAddress peers3[3] = {{"s1", 2}, {"s2", 2}, {"s3", 2}};

static int addr(PaxosAddress a)
{
    for (int i = 0; i < 3; i++) {
        if (a.length == 2 && memcmp(a.data, peers3[i].data, 2) == 0) return i;
    }
    return -1;
}

/* A complete protocol run that survives PAXOS_NO_MEMORY at any call.
 * Returns true when it ran to the end without an injected failure. */
static bool scenario(unsigned pick_mask)
{
    PaxosServer node[3];
    memset(node, 0, sizeof node);
    static PaxosMessage pool[512];
    size_t npool = 0, head = 0;
    bool complete = false;
    PaxosValue init[3] = {paxos_string(paxos_text("v1")), paxos_string(paxos_text("v2")),
                          paxos_nil()};
    for (int i = 0; i < 3; i++) {
        if (paxos_new_server(&node[i], peers3, 3, i, init[i]) != PAXOS_OK) goto done;
    }
    unsigned step = 0;
    for (int round = 0; round < 3; round++) {
        int who = round % 2;
        if (round == 2) {
            PaxosCommand cmd = {PAXOS_PROPOSE_COMMAND, paxos_string(paxos_text("v2"))};
            PaxosMessageList out;
            PaxosStatus st = paxos_send_command(&node[0], &cmd, &out);
            if (st != PAXOS_OK) goto done;
            for (size_t k = 0; k < out.count; k++) pool[npool++] = out.items[k];
            paxos_message_list_free(&out);
        } else {
            PaxosSuccessors succ;
            if (paxos_trigger_timer(&node[who], &succ) != PAXOS_OK) {
                CHECK(succ.count == 0);
                goto done;
            }
            PaxosMessageList out = paxos_handler_response(&succ.nodes[0]);
            for (size_t k = 0; k < out.count; k++) pool[npool++] = out.items[k];
            paxos_message_list_free(&out);
            paxos_server_free(&node[who]);
            node[who] = succ.nodes[0];
        }
        while (head < npool) {
            CHECK(npool < 480);
            PaxosMessage m = pool[head++];
            int to = addr(m.to);
            PaxosSuccessors succ;
            PaxosStatus st = paxos_message_handler(&node[to], &m, &succ);
            if (st != PAXOS_OK) {
                CHECK(st == PAXOS_NO_MEMORY);
                CHECK(succ.count == 0); /* nothing half-built may be handed back */
                goto done;
            }
            if (succ.count == 0) continue;
            size_t chosen = succ.count == 2 ? ((pick_mask >> (step++ % 16)) & 1u) : 0;
            PaxosMessageList out = paxos_handler_response(&succ.nodes[chosen]);
            for (size_t k = 0; k < out.count; k++) pool[npool++] = out.items[k];
            paxos_message_list_free(&out);
            paxos_server_free(&node[to]);
            node[to] = succ.nodes[chosen];
            succ.nodes[chosen] = (PaxosServer){0};
            paxos_successors_free(&succ);
            /* exercise the read-only API on every reached state */
            PaxosServerAttribute snapshot;
            if (paxos_server_attribute(&node[to], &snapshot) != PAXOS_OK) goto done;
            paxos_server_attribute_free(&snapshot);
            PaxosServer copy;
            if (paxos_server_copy(&node[to], &copy) != PAXOS_OK) goto done;
            bool equal = false;
            CHECK(paxos_server_equals(&node[to], &copy, &equal) == PAXOS_OK && equal);
            CHECK(paxos_server_hash(&node[to]) == paxos_server_hash(&copy));
            (void)paxos_message_hash(&m);
            CHECK(paxos_message_equals(&m, &m));
            PaxosMessageList two = {pool, npool < 2 ? npool : 2};
            if (paxos_set_response(&copy, &two) != PAXOS_OK) {
                paxos_server_free(&copy);
                goto done;
            }
            paxos_server_free(&copy);
        }
    }
    complete = true;
done:
    for (int i = 0; i < 3; i++) paxos_server_free(&node[i]);
    return complete;
}

static void edge_cases(void)
{
    PaxosValue v1 = paxos_string(paxos_text("v1"));
    PaxosSuccessors succ;
    PaxosMessageList out;
    PaxosAddress where;
    PaxosCommand cmd = {PAXOS_PROPOSE_COMMAND, v1};

    /* 1. zero peers */
    PaxosServer z;
    CHECK(paxos_new_server(&z, NULL, 0, 0, v1) == PAXOS_OK);
    CHECK(paxos_address(&z, &where) == PAXOS_PANIC);
    CHECK(paxos_start_propose(&z) == PAXOS_PANIC);
    CHECK(paxos_trigger_timer(&z, &succ) == PAXOS_PANIC && succ.count == 0);
    CHECK(paxos_send_command(&z, &cmd, &out) == PAXOS_PANIC && out.count == 0 && out.items == NULL);
    (void)paxos_server_hash(&z);
    PaxosServerAttribute snap;
    CHECK(paxos_server_attribute(&z, &snap) == PAXOS_OK);
    paxos_server_attribute_free(&snap);
    paxos_server_free(&z);
    printf("zero peers: PANIC statuses, no memory error\n");

    /* 2. me out of range */
    static const PaxosInt bad_me[] = {-1, 3, INT64_MAX, INT64_MIN};
    for (size_t k = 0; k < 4; k++) {
        PaxosServer b;
        CHECK(paxos_new_server(&b, peers3, 3, bad_me[k], v1) == PAXOS_OK);
        CHECK(paxos_address(&b, &where) == PAXOS_PANIC);
        CHECK(paxos_trigger_timer(&b, &succ) == PAXOS_PANIC && succ.count == 0);
        CHECK(paxos_send_command(&b, &cmd, &out) == PAXOS_PANIC);
        /* as a pure acceptor it still works */
        PaxosMessage req = {.kind = PAXOS_PROPOSE_REQUEST, .from = peers3[0], .to = peers3[1],
                            .session_id = 1};
        req.data.propose_request.n = 5;
        CHECK(paxos_message_handler(&b, &req, &succ) == PAXOS_OK && succ.count == 1);
        paxos_successors_free(&succ);
        (void)paxos_server_hash(&b);
        paxos_server_free(&b);
    }
    printf("me out of range: PANIC statuses, no memory error\n");

    /* 3. counters at INT64_MAX: wraps like Go, must not be signed overflow */
    PaxosServer w;
    CHECK(paxos_new_server(&w, peers3, 3, 0, v1) == PAXOS_OK);
    w.attribute.n_p = INT64_MAX;
    w.attribute.proposer.session_id = INT64_MAX;
    CHECK(paxos_trigger_timer(&w, &succ) == PAXOS_OK && succ.count == 1);
    printf("n_p = INT64_MAX, timer -> ProposeRequest n=%" PRId64 " session=%" PRId64 "\n",
           succ.nodes[0].response.items[0].data.propose_request.n,
           succ.nodes[0].response.items[0].session_id);
    CHECK(succ.nodes[0].attribute.proposer.n == INT64_MIN);
    PaxosServer wrapped = succ.nodes[0];
    succ.nodes[0] = (PaxosServer){0};
    /* the node's own acceptor refuses the wrapped number: 3 timers, same n every time */
    PaxosMessage self = wrapped.response.items[0];
    CHECK(paxos_message_handler(&wrapped, &self, &succ) == PAXOS_OK && succ.count == 1);
    printf("  own acceptor answers ok=%d, n_p stays %" PRId64 "\n",
           succ.nodes[0].response.items[0].data.propose_response.ok, succ.nodes[0].attribute.n_p);
    paxos_successors_free(&succ);
    CHECK(paxos_trigger_timer(&wrapped, &succ) == PAXOS_OK);
    printf("  next timer proposes n=%" PRId64 " again\n", succ.nodes[0].attribute.proposer.n);
    paxos_successors_free(&succ);
    paxos_server_free(&wrapped);
    /* response / success counters */
    w.attribute.n_p = 0;
    CHECK(paxos_trigger_timer(&w, &succ) == PAXOS_OK);
    PaxosServer p = succ.nodes[0];
    succ.nodes[0] = (PaxosServer){0};
    p.attribute.proposer.response_count = INT64_MAX;
    p.attribute.proposer.success_count = INT64_MAX;
    PaxosMessage reply = {.kind = PAXOS_PROPOSE_RESPONSE, .from = peers3[1], .to = peers3[0],
                          .session_id = p.attribute.proposer.session_id};
    reply.data.propose_response.ok = true;
    reply.data.propose_response.n_a = INT64_MAX;
    CHECK(paxos_message_handler(&p, &reply, &succ) == PAXOS_OK);
    printf("success_count = INT64_MAX + 1 promise -> successors=%zu, success_count=%" PRId64 "\n",
           succ.count, succ.nodes[succ.count - 1].attribute.proposer.success_count);
    paxos_successors_free(&succ);

    /* 4. reply from an address that is not a peer */
    reply.from = (PaxosAddress){"zz", 2};
    CHECK(paxos_message_handler(&p, &reply, &succ) == PAXOS_PANIC && succ.count == 0);
    reply.from = (PaxosAddress){NULL, 0};
    CHECK(paxos_message_handler(&p, &reply, &succ) == PAXOS_PANIC && succ.count == 0);
    printf("reply from unknown / empty address: PANIC, nothing returned\n");

    /* 5. odd message kinds and NULL arguments */
    static const int kinds[] = {PAXOS_UNKNOWN_MESSAGE, PAXOS_DECIDE_RESPONSE, 99, -1};
    for (size_t k = 0; k < 4; k++) {
        PaxosMessage odd = {.from = peers3[0], .to = peers3[1]};
        int raw = kinds[k];
        memcpy(&odd.kind, &raw, sizeof raw);
        CHECK(paxos_message_handler(&p, &odd, &succ) == PAXOS_OK && succ.count == 0);
        if (raw != PAXOS_DECIDE_RESPONSE) CHECK(paxos_message_hash(&odd) == 0);
        (void)paxos_message_equals(&odd, &odd);
    }
    CHECK(paxos_message_handler(&p, NULL, &succ) == PAXOS_OK && succ.count == 0);
    CHECK(!paxos_message_equals(&reply, NULL));
    bool equal = true;
    CHECK(paxos_server_equals(&p, NULL, &equal) == PAXOS_OK && !equal);
    CHECK(paxos_send_command(&p, NULL, &out) == PAXOS_OK && out.count == 0);
    PaxosCommand unknown = {PAXOS_UNKNOWN_COMMAND, v1};
    CHECK(paxos_send_command(&p, &unknown, &out) == PAXOS_OK && out.count == 0);
    printf("odd kinds / NULL arguments: handled\n");

    /* 6. every value kind and empty strings through equals + hash */
    PaxosValue values[] = {paxos_nil(), paxos_string((PaxosString){NULL, 0}),
                           paxos_address_value((PaxosAddress){"", 0}), paxos_int(INT64_MIN),
                           paxos_int(INT64_MAX), paxos_bool(true), paxos_bool(false), v1};
    for (size_t a = 0; a < 8; a++) {
        PaxosMessage dm = {.kind = PAXOS_DECIDE_REQUEST, .from = {NULL, 0}, .to = peers3[1],
                           .session_id = INT64_MIN};
        dm.data.decide_request.value = values[a];
        (void)paxos_message_hash(&dm);
        for (size_t b = 0; b < 8; b++) (void)paxos_value_equals(values[a], values[b]);
        PaxosServer q;
        CHECK(paxos_new_server(&q, peers3, 3, 1, values[a]) == PAXOS_OK);
        CHECK(paxos_message_handler(&q, &dm, &succ) == PAXOS_OK && succ.count == 1);
        (void)paxos_server_hash(&succ.nodes[0]);
        paxos_successors_free(&succ);
        paxos_server_free(&q);
    }
    printf("all value kinds, empty strings, INT64 extremes: hashed and compared\n");

    /* 7. mismatched responses lengths in equals; zeroed objects */
    PaxosServer one, three;
    CHECK(paxos_new_server(&one, peers3, 1, 0, v1) == PAXOS_OK);
    CHECK(paxos_new_server(&three, peers3, 3, 0, v1) == PAXOS_OK);
    CHECK(paxos_server_equals(&three, &one, &equal) == PAXOS_PANIC);
    CHECK(paxos_server_equals(&one, &three, &equal) == PAXOS_OK);
    printf("equals(3 peers, 1 peer) = PANIC; equals(1 peer, 3 peers) = OK, equal=%d\n", equal);
    paxos_server_free(&one);
    paxos_server_free(&three);
    PaxosServer zero;
    memset(&zero, 0, sizeof zero);
    PaxosServer zcopy;
    CHECK(paxos_server_copy(&zero, &zcopy) == PAXOS_OK);
    CHECK(paxos_server_attribute(&zero, &snap) == PAXOS_OK);
    (void)paxos_server_hash(&zero);
    CHECK(paxos_set_response(&zcopy, &(PaxosMessageList){NULL, 0}) == PAXOS_OK);
    paxos_server_free(&zcopy);
    paxos_server_free(&zero);
    PaxosSuccessors none = {0};
    paxos_successors_free(&none);
    zcopy.attribute.proposer.responses_count = 5; /* > peer_count */
    zcopy.attribute.peer_count = 3;
    zcopy.attribute.proposer.responses = NULL;
    CHECK(paxos_server_copy(&zcopy, &zero) == PAXOS_PANIC);

    /* 8. a large cluster: broadcast of 1000 messages, replies from all */
    enum { BIG = 1000 };
    static PaxosAddress many[BIG];
    static char names[BIG][8];
    for (int i = 0; i < BIG; i++) {
        snprintf(names[i], 8, "n%d", i);
        many[i] = paxos_text(names[i]);
    }
    PaxosServer big;
    CHECK(paxos_new_server(&big, many, BIG, BIG - 1, v1) == PAXOS_OK);
    CHECK(paxos_trigger_timer(&big, &succ) == PAXOS_OK && succ.nodes[0].response.count == BIG);
    paxos_server_free(&big);
    big = succ.nodes[0];
    size_t accept_requests = 0;
    for (int i = 0; i < BIG; i++) {
        PaxosMessage r = {.kind = PAXOS_PROPOSE_RESPONSE, .from = many[i], .to = many[BIG - 1],
                          .session_id = 1};
        r.data.propose_response.ok = true;
        CHECK(paxos_message_handler(&big, &r, &succ) == PAXOS_OK && succ.count >= 1);
        size_t last = succ.count - 1; /* keep waiting until the last answer */
        accept_requests += succ.nodes[last].response.count;
        paxos_server_free(&big);
        big = succ.nodes[last];
        succ.nodes[last] = (PaxosServer){0};
        paxos_successors_free(&succ);
    }
    printf("1000 peers: quorum handling ok, AcceptRequests broadcast at the end=%zu\n",
           accept_requests);
    paxos_server_free(&big);

    paxos_server_free(&p);
    paxos_server_free(&w);
}

int main(void)
{
    edge_cases();
    printf("edge cases: live blocks after cleanup = %ld\n", live_blocks);
    CHECK(live_blocks == 0);

    /* allocation-failure injection over full protocol runs */
    long total_injected = 0, total_runs = 0;
    static const unsigned masks[] = {0x0000u, 0xffffu, 0x5a5au, 0x1234u};
    for (size_t m = 0; m < 4; m++) {
        fail_at = -1;
        alloc_calls = 0;
        CHECK(scenario(masks[m]));
        long calls = alloc_calls;
        CHECK(live_blocks == 0);
        for (long k = 0; k < calls; k++) {
            fail_at = k;
            alloc_calls = 0;
            long before = injected;
            bool complete = scenario(masks[m]);
            CHECK(injected == before + 1);
            (void)complete;
            if (live_blocks != 0) {
                printf("LEAK or imbalance: %ld live blocks after failing allocation #%ld (mask %x)\n",
                       live_blocks, k, masks[m]);
                return 1;
            }
            total_runs++;
        }
        total_injected += calls;
        printf("pick mask %04x: %ld allocation sites failed one by one, balance 0 every time\n",
               masks[m], calls);
    }
    fail_at = -1;
    printf("RESULT: no sanitizer report, allocation balance 0 in %ld fault-injection runs\n",
           total_runs);
    (void)total_injected;
    return 0;
}
