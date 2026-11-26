/*
 * explore.c - explicit-state explorer / random walker that drives the real
 * paxos.c handlers under the scheduler described in REVIEW_BRIEF.md and checks
 * the safety properties Q2a, Q2b, Q3, Q4, Q5a, Q5b after every step.
 *
 * Abstraction used for SAFETY exploration (a superset of the brief's scheduler
 * as far as reachable node states are concerned):
 *   - a message whose sender != receiver, once sent, stays deliverable forever
 *     and can be delivered any number of times (covers deliver, duplicate,
 *     and "drop" = simply never delivering it);
 *   - a self-addressed message is kept in a multiset and consumed by its one
 *     delivery (it may also stay undelivered in a finite prefix).
 *   - a handler returning two successors yields two explored branches.
 *   - timer fires and send_command calls are bounded by budgets.
 *
 * Usage:
 *   explore bfs  <init s1><init s2><init s3> <timers> <cmds> [max_states]
 *   explore rand <init...> <timers> <cmds> <episodes> <steps> <seed>
 * init digits: 0 = no proposed value, 1 = "v1", 2 = "v2".
 */
#include "paxos.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NN 3
#ifndef MAXN
#define MAXN 15
#endif
#ifndef MSGCAP
#define MSGCAP 512
#endif
#ifndef SELFCAP
#define SELFCAP 64
#endif
#if MSGCAP <= 256
typedef uint8_t MsgId;
#else
typedef uint16_t MsgId;
#endif

/* canon: zero the reply fields that handle_reply() never reads (n_p in both
 * reply kinds; n_a and v_a of a ProposeResponse with ok == false). This only
 * merges messages the proposer cannot tell apart; it is switched off for the
 * full-fidelity runs. once: every message (not only self-addressed ones) is
 * consumed by its delivery, i.e. the scheduler never duplicates. */
static bool canon, once, prune;
static uint64_t dead_checked;

static const PaxosAddress peers[NN] = {{"s1", 2}, {"s2", 2}, {"s3", 2}};

typedef struct {
    int8_t kind, from, to, sess, ok, n, np, na, val;
} CMsg;

typedef struct {
    int8_t n_p, n_a;
    uint8_t v_a, agreed;
    int8_t pn;
    uint8_t phase;
    int8_t n_a_max;
    uint8_t pval;
    int8_t succ, resp;
    uint8_t r[NN];
    int8_t sess;
    uint8_t init;
} CNode;

typedef struct {
    CNode node[NN];
    uint8_t acc[NN][MAXN + 1]; /* ghost: values accepted by node at number n   */
    uint8_t areq[MAXN + 1];    /* ghost: values carried by AcceptRequest(n, .) */
    uint8_t proposed;          /* ghost: values proposed so far (bit v)        */
    uint8_t timers_left, cmds_left;
    uint8_t nself;
    MsgId self[SELFCAP];
    uint64_t sent[MSGCAP / 64];
} State;

typedef struct {
    uint8_t type; /* 0 timer, 1 cmd, 2 deliver non-self, 3 deliver self */
    uint8_t node;
    uint8_t val;
    uint8_t pick;
    uint16_t msg;
} Action;

static CMsg msgtab[MSGCAP];
static int nmsg;

static void die(const char *what)
{
    fprintf(stderr, "HARNESS ERROR: %s\n", what);
    exit(2);
}

static PaxosValue val_of(int id)
{
    if (id == 1) return paxos_string(paxos_text("v1"));
    if (id == 2) return paxos_string(paxos_text("v2"));
    return paxos_nil();
}

static int id_of(PaxosValue v)
{
    if (v.kind == PAXOS_VALUE_NIL) return 0;
    if (v.kind == PAXOS_VALUE_STRING && v.data.text.length == 2 &&
        v.data.text.data[0] == 'v') {
        if (v.data.text.data[1] == '1') return 1;
        if (v.data.text.data[1] == '2') return 2;
    }
    return 3; /* a value that is neither nil, v1 nor v2: always a Q3 violation */
}

static int addr_id(PaxosAddress a)
{
    for (int i = 0; i < NN; i++) {
        if (a.length == 2 && memcmp(a.data, peers[i].data, 2) == 0) return i;
    }
    die("unknown address in message");
    return -1;
}

static int8_t small(PaxosInt x)
{
    if (x < -100 || x > 100) die("integer out of the explorer's int8 range");
    return (int8_t)x;
}

static CMsg to_c(const PaxosMessage *m)
{
    CMsg c;
    memset(&c, 0, sizeof c);
    c.kind = (int8_t)m->kind;
    c.from = (int8_t)addr_id(m->from);
    c.to = (int8_t)addr_id(m->to);
    c.sess = small(m->session_id);
    switch (m->kind) {
    case PAXOS_PROPOSE_REQUEST:
        c.n = small(m->data.propose_request.n);
        break;
    case PAXOS_PROPOSE_RESPONSE:
        c.ok = m->data.propose_response.ok;
        c.np = small(m->data.propose_response.n_p);
        c.na = small(m->data.propose_response.n_a);
        c.val = (int8_t)id_of(m->data.propose_response.v_a);
        if (canon) {
            c.np = 0;
            if (!c.ok) c.na = 0, c.val = 0;
        }
        break;
    case PAXOS_ACCEPT_REQUEST:
        c.n = small(m->data.accept_request.n);
        c.val = (int8_t)id_of(m->data.accept_request.value);
        break;
    case PAXOS_ACCEPT_RESPONSE:
        c.ok = m->data.accept_response.ok;
        c.np = small(m->data.accept_response.n_p);
        if (canon) c.np = 0;
        break;
    case PAXOS_DECIDE_REQUEST:
        c.val = (int8_t)id_of(m->data.decide_request.value);
        break;
    default:
        die("unexpected message kind in outbox");
    }
    return c;
}

static PaxosMessage from_c(CMsg c)
{
    PaxosMessage m;
    memset(&m, 0, sizeof m);
    m.kind = (PaxosMessageKind)c.kind;
    m.from = peers[c.from];
    m.to = peers[c.to];
    m.session_id = c.sess;
    switch (m.kind) {
    case PAXOS_PROPOSE_REQUEST:
        m.data.propose_request.n = c.n;
        break;
    case PAXOS_PROPOSE_RESPONSE:
        m.data.propose_response.ok = c.ok;
        m.data.propose_response.n_p = c.np;
        m.data.propose_response.n_a = c.na;
        m.data.propose_response.v_a = val_of(c.val);
        break;
    case PAXOS_ACCEPT_REQUEST:
        m.data.accept_request.n = c.n;
        m.data.accept_request.value = val_of(c.val);
        break;
    case PAXOS_ACCEPT_RESPONSE:
        m.data.accept_response.ok = c.ok;
        m.data.accept_response.n_p = c.np;
        break;
    case PAXOS_DECIDE_REQUEST:
        m.data.decide_request.value = val_of(c.val);
        break;
    default:
        break;
    }
    return m;
}

static int intern(CMsg c)
{
    for (int i = 0; i < nmsg; i++) {
        if (memcmp(&msgtab[i], &c, sizeof c) == 0) return i;
    }
    if (nmsg == MSGCAP) return -1;
    msgtab[nmsg] = c;
    return nmsg++;
}

static const char *kind_name(int k)
{
    static const char *const names[] = {"Unknown", "ProposeRequest", "ProposeResponse",
                                        "AcceptRequest", "AcceptResponse",
                                        "DecideRequest", "DecideResponse"};
    return names[k];
}

static void print_msg(FILE *f, CMsg c)
{
    fprintf(f, "%s s%d->s%d sess=%d", kind_name(c.kind), c.from + 1, c.to + 1, c.sess);
    switch (c.kind) {
    case PAXOS_PROPOSE_REQUEST: fprintf(f, " n=%d", c.n); break;
    case PAXOS_PROPOSE_RESPONSE:
        fprintf(f, " ok=%d n_p=%d n_a=%d v_a=v%d", c.ok, c.np, c.na, c.val);
        break;
    case PAXOS_ACCEPT_REQUEST: fprintf(f, " n=%d value=v%d", c.n, c.val); break;
    case PAXOS_ACCEPT_RESPONSE: fprintf(f, " ok=%d n_p=%d", c.ok, c.np); break;
    case PAXOS_DECIDE_REQUEST: fprintf(f, " value=v%d", c.val); break;
    default: break;
    }
}

static void print_action(FILE *f, Action a)
{
    switch (a.type) {
    case 0: fprintf(f, "timer(s%d)", a.node + 1); break;
    case 1: fprintf(f, "send_command(s%d, v%d)", a.node + 1, a.val); break;
    default:
        fprintf(f, "deliver%s[", a.type == 3 ? "-and-consume" : "-keeping-a-copy");
        print_msg(f, msgtab[a.msg]);
        fprintf(f, "] pick successor %d", a.pick);
        break;
    }
}

static void print_state(FILE *f, const State *s)
{
    for (int i = 0; i < NN; i++) {
        const CNode *c = &s->node[i];
        fprintf(f, "    s%d: n_p=%d n_a=%d v_a=v%d agreed=v%d | proposer n=%d phase=%d "
                   "n_a_max=%d value=v%d succ=%d resp=%d r=[%d%d%d] sess=%d init=v%d\n",
                i + 1, c->n_p, c->n_a, c->v_a, c->agreed, c->pn, c->phase, c->n_a_max,
                c->pval, c->succ, c->resp, c->r[0], c->r[1], c->r[2], c->sess, c->init);
    }
}

static void build(PaxosServer *srv, const CNode *c, int i)
{
    if (paxos_new_server(srv, peers, NN, i, val_of(c->init)) != PAXOS_OK) die("new_server");
    PaxosServerAttribute *a = &srv->attribute;
    a->n_p = c->n_p;
    a->n_a = c->n_a;
    a->v_a = val_of(c->v_a);
    a->agreed_value = val_of(c->agreed);
    PaxosProposer *p = &a->proposer;
    p->n = c->pn;
    p->phase = (PaxosPhase)c->phase;
    p->n_a_max = c->n_a_max;
    p->value = val_of(c->pval);
    p->success_count = c->succ;
    p->response_count = c->resp;
    for (int k = 0; k < NN; k++) p->responses[k] = c->r[k] != 0;
    p->session_id = c->sess;
}

static void extract(CNode *c, const PaxosServer *srv)
{
    const PaxosServerAttribute *a = &srv->attribute;
    const PaxosProposer *p = &a->proposer;
    if (a->peer_count != NN || p->responses_count != NN || p->responses == NULL) {
        die("successor has unexpected shape");
    }
    memset(c, 0, sizeof *c);
    c->n_p = small(a->n_p);
    c->n_a = small(a->n_a);
    c->v_a = (uint8_t)id_of(a->v_a);
    c->agreed = (uint8_t)id_of(a->agreed_value);
    c->pn = small(p->n);
    c->phase = (uint8_t)p->phase;
    c->n_a_max = small(p->n_a_max);
    c->pval = (uint8_t)id_of(p->value);
    c->succ = small(p->success_count);
    c->resp = small(p->response_count);
    for (int k = 0; k < NN; k++) c->r[k] = p->responses[k];
    c->sess = small(p->session_id);
    c->init = (uint8_t)id_of(p->initial_value);
}

/* ---- property checks --------------------------------------------------- */

static char violation[512];

static int chosen_mask(const State *s)
{
    int mask = 0;
    for (int n = 0; n <= MAXN; n++) {
        for (int v = 1; v <= 3; v++) {
            int count = 0;
            for (int i = 0; i < NN; i++) count += (s->acc[i][n] >> v) & 1;
            if (count >= NN / 2 + 1) mask |= 1 << v;
        }
    }
    return mask;
}

static int popcount8(int x)
{
    int c = 0;
    for (; x; x &= x - 1) c++;
    return c;
}

static bool fail(const char *prop, const char *text)
{
    snprintf(violation, sizeof violation, "%s: %s", prop, text);
    return false;
}

/* Adds the outbox of node i to the pool and checks Q5b / Q3 on what is sent. */
static bool add_outbox(State *st, int i, PaxosMessageList *list, bool *overflow)
{
    bool ok = true;
    for (size_t k = 0; k < list->count; k++) {
        CMsg c = to_c(&list->items[k]);
        if (c.from != i) die("outbox message with foreign sender");
        if (c.kind == PAXOS_ACCEPT_REQUEST) {
            if (c.n < 0 || c.n > MAXN) die("n beyond MAXN");
            if (c.n != st->node[i].pn) ok = fail("X", "AcceptRequest n != proposer n");
            st->areq[c.n] |= (uint8_t)(1 << c.val);
            if (popcount8(st->areq[c.n]) > 1) {
                ok = fail("I1(Q2a)", "two AcceptRequests with the same n carry different values");
            }
            if (c.val == 0 || !((st->proposed >> c.val) & 1)) {
                ok = fail("Q3", "AcceptRequest carries nil or a value nobody proposed");
            }
        }
        if (c.kind == PAXOS_DECIDE_REQUEST) {
            int b = st->node[i].pn;
            int count = 0;
            if (b < 0 || b > MAXN) die("n beyond MAXN");
            for (int j = 0; j < NN; j++) count += (st->acc[j][b] >> c.val) & 1;
            if (count < NN / 2 + 1) {
                ok = fail("Q5b", "DecideRequest(v) sent in round b without a majority having accepted (b, v)");
            }
            if (c.val == 0 || !((st->proposed >> c.val) & 1)) {
                ok = fail("Q3", "DecideRequest carries nil or a value nobody proposed");
            }
        }
        int id = intern(c);
        if (id < 0) {
            *overflow = true;
            continue;
        }
        if (c.from == c.to || once) {
            if (st->nself == SELFCAP) {
                *overflow = true;
                continue;
            }
            int pos = st->nself++;
            while (pos > 0 && st->self[pos - 1] > id) {
                st->self[pos] = st->self[pos - 1];
                pos--;
            }
            st->self[pos] = (MsgId)id;
        } else {
            st->sent[id / 64] |= UINT64_C(1) << (id % 64);
        }
    }
    paxos_message_list_free(list);
    return ok;
}

static bool check_global(const State *before, const State *after, int actor, bool decide)
{
    bool ok = true;
    int agreed = 0;
    for (int i = 0; i < NN; i++) {
        int was = before->node[i].agreed, now = after->node[i].agreed;
        if (was != 0 && now != was) ok = fail("Q4", "agreed_value changed or was cleared");
        if (was != now && !(decide && i == actor)) {
            ok = fail("Q4", "agreed_value modified by an event other than DecideRequest delivery");
        }
        if (now != 0) {
            if (!((after->proposed >> now) & 1)) ok = fail("Q3", "learned value was never proposed");
            if (agreed != 0 && agreed != now) ok = fail("Q2b", "two nodes learned different values");
            agreed = now;
        }
        int va = after->node[i].v_a;
        if (va != 0 && !((after->proposed >> va) & 1)) ok = fail("Q3", "v_a holds a value nobody proposed");
        if (after->node[i].n_a != 0 && va == 0) ok = fail("Q3", "n_a != 0 with nil v_a");
    }
    int chosen = chosen_mask(after);
    if (popcount8(chosen) > 1) ok = fail("Q2a", "two different values are chosen");
    if (chosen & ~(int)after->proposed) ok = fail("Q3", "chosen value was never proposed");
    if (agreed != 0 && !((chosen >> agreed) & 1)) ok = fail("Q5a", "a learned value is not chosen");
    return ok;
}

/*
 * A reply is "dead" when the proposer it is addressed to can never react to
 * it again: it belongs to an older session, or to a phase of the current
 * session that is already over, or its sender is already marked in
 * responses[]. With prune == true dead replies are removed from the pool so
 * that states differing only in dead replies are merged. With prune == false
 * the rule is validated instead: every delivery of a reply the rule calls
 * dead must leave the node unchanged and produce no message (see apply()).
 */
static bool is_dead(const State *s, CMsg c)
{
    if (c.kind != PAXOS_PROPOSE_RESPONSE && c.kind != PAXOS_ACCEPT_RESPONSE) return false;
    const CNode *p = &s->node[c.to];
    if (c.sess < p->sess) return true;
    if (c.sess > p->sess) return false;
    int expected = c.kind == PAXOS_PROPOSE_RESPONSE ? PAXOS_PHASE_PROPOSE : PAXOS_PHASE_ACCEPT;
    if (p->phase > expected) return true;
    if (p->phase == expected && p->r[c.from]) return true;
    return false;
}

static void prune_dead(State *st)
{
    for (int id = 0; id < nmsg; id++) {
        if (((st->sent[id / 64] >> (id % 64)) & 1) && is_dead(st, msgtab[id])) {
            st->sent[id / 64] &= ~(UINT64_C(1) << (id % 64));
        }
    }
    int keep = 0;
    for (int q = 0; q < st->nself; q++) {
        if (!is_dead(st, msgtab[st->self[q]])) st->self[keep++] = st->self[q];
    }
    for (int q = keep; q < st->nself; q++) st->self[q] = 0;
    st->nself = (uint8_t)keep;
}

/* Applies an action. Returns the number of successor states (0..2); *ok is
 * false when a property check failed on one of them. */
static int apply(const State *s, Action a, State out[2], bool *ok, bool *overflow)
{
    *ok = true;
    PaxosServer srv;
    if (a.type == 0) {
        int i = a.node;
        build(&srv, &s->node[i], i);
        PaxosSuccessors succ;
        if (paxos_trigger_timer(&srv, &succ) != PAXOS_OK) die("trigger_timer status");
        if (succ.count != 1 || succ.is_nil) die("trigger_timer successor count");
        memcpy(&out[0], s, sizeof *s);
        out[0].timers_left--;
        out[0].proposed |= (uint8_t)(1 << s->node[i].init);
        extract(&out[0].node[i], &succ.nodes[0]);
        PaxosMessageList list = paxos_handler_response(&succ.nodes[0]);
        if (!add_outbox(&out[0], i, &list, overflow)) *ok = false;
        if (!check_global(s, &out[0], i, false)) *ok = false;
        if (prune) prune_dead(&out[0]);
        paxos_successors_free(&succ);
        paxos_server_free(&srv);
        return 1;
    }
    if (a.type == 1) {
        int i = a.node;
        build(&srv, &s->node[i], i);
        PaxosCommand cmd = {PAXOS_PROPOSE_COMMAND, val_of(a.val)};
        PaxosMessageList list;
        if (paxos_send_command(&srv, &cmd, &list) != PAXOS_OK) die("send_command status");
        memcpy(&out[0], s, sizeof *s);
        out[0].cmds_left--;
        out[0].proposed |= (uint8_t)(1 << a.val);
        extract(&out[0].node[i], &srv);
        if (!add_outbox(&out[0], i, &list, overflow)) *ok = false;
        if (!check_global(s, &out[0], i, false)) *ok = false;
        if (prune) prune_dead(&out[0]);
        paxos_server_free(&srv);
        return 1;
    }
    CMsg c = msgtab[a.msg];
    int i = c.to;
    PaxosMessage m = from_c(c);
    build(&srv, &s->node[i], i);
    PaxosSuccessors succ;
    if (paxos_message_handler(&srv, &m, &succ) != PAXOS_OK) die("message_handler status");
    int count = (int)succ.count;
    bool dead = is_dead(s, c);
    if (dead) {
        dead_checked++;
        if (count != 1 || succ.nodes[0].response.count != 0) die("dead-reply rule: handler reacted");
    }
    for (int k = 0; k < count; k++) {
        State *st = &out[k];
        memcpy(st, s, sizeof *s);
        if (a.type == 3) {
            int pos = -1;
            for (int q = 0; q < st->nself; q++) {
                if (st->self[q] == a.msg) { pos = q; break; }
            }
            if (pos < 0) die("self message not pending");
            for (int q = pos; q + 1 < st->nself; q++) st->self[q] = st->self[q + 1];
            st->self[--st->nself] = 0;
        }
        extract(&st->node[i], &succ.nodes[k]);
        if (dead && memcmp(&st->node[i], &s->node[i], sizeof(CNode)) != 0) {
            die("dead-reply rule: node state changed");
        }
        PaxosMessageList list = paxos_handler_response(&succ.nodes[k]);
        bool decide = c.kind == PAXOS_DECIDE_REQUEST;
        if (c.kind == PAXOS_ACCEPT_REQUEST) {
            if (list.count != 1 || list.items[0].kind != PAXOS_ACCEPT_RESPONSE) die("accept reply shape");
            if (list.items[0].data.accept_response.ok) {
                /* the node accepted (n, value) in response to an AcceptRequest */
                st->acc[i][c.n] |= (uint8_t)(1 << c.val);
                if (c.val == 0 || !((st->proposed >> c.val) & 1)) {
                    *ok = fail("Q3", "accepted value is nil or was never proposed");
                }
                if (st->node[i].n_a != c.n || st->node[i].v_a != (uint8_t)c.val) {
                    *ok = fail("X", "accept ok but acceptor state not updated");
                }
            }
        }
        if (decide) {
            /* Q5a must hold at the moment of learning, on the pre-state ghost */
            int chosen = chosen_mask(s);
            if (!((chosen >> c.val) & 1)) *ok = fail("Q5a", "node learned a value that is not chosen");
            if (st->node[i].agreed != (uint8_t)c.val) *ok = fail("X", "decide did not set agreed_value");
            if (c.val == 0) *ok = fail("Q3", "node learned nil");
        }
        if (!add_outbox(st, i, &list, overflow)) *ok = false;
        if (!check_global(s, st, i, decide)) *ok = false;
        if (prune) prune_dead(st);
    }
    paxos_successors_free(&succ);
    paxos_server_free(&srv);
    return count;
}

static void init_state(State *s, const char *inits, int timers, int cmds)
{
    memset(s, 0, sizeof *s);
    for (int i = 0; i < NN; i++) {
        PaxosServer srv;
        if (paxos_new_server(&srv, peers, NN, i, val_of(inits[i] - '0')) != PAXOS_OK) die("new");
        extract(&s->node[i], &srv);
        paxos_server_free(&srv);
    }
    s->timers_left = (uint8_t)timers;
    s->cmds_left = (uint8_t)cmds;
}

static int enabled(const State *s, Action *acts, int cap)
{
    int n = 0;
    if (s->timers_left > 0) {
        for (int i = 0; i < NN; i++) {
            /* a timer on a node without a proposal is a pure no-op; skipped */
            if (s->node[i].init != 0) acts[n++] = (Action){0, (uint8_t)i, 0, 0, 0};
        }
    }
    if (s->cmds_left > 0) {
        for (int i = 0; i < NN; i++) {
            for (int v = 1; v <= 2; v++) acts[n++] = (Action){1, (uint8_t)i, (uint8_t)v, 0, 0};
        }
    }
    for (int q = 0; q < s->nself; q++) {
        if (q > 0 && s->self[q] == s->self[q - 1]) continue;
        acts[n++] = (Action){3, 0, 0, 0, s->self[q]};
    }
    for (int id = 0; id < nmsg && n < cap; id++) {
        if ((s->sent[id / 64] >> (id % 64)) & 1) acts[n++] = (Action){2, 0, 0, 0, (uint16_t)id};
    }
    return n;
}

/* ---- BFS --------------------------------------------------------------- */

static State *states;
static uint32_t *parent;
static uint8_t *depth;
static Action *via;
static size_t nstates, cap_states;
static uint32_t *table;
static size_t table_size;

static uint64_t hash_state(const State *s)
{
    const unsigned char *p = (const unsigned char *)s;
    uint64_t h = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < sizeof *s; i++) {
        h ^= p[i];
        h *= UINT64_C(1099511628211);
    }
    return h ^ (h >> 29);
}

static bool insert(const State *s, uint32_t from, Action a, uint32_t *index)
{
    size_t slot = (size_t)(hash_state(s) % table_size);
    while (table[slot] != UINT32_MAX) {
        if (memcmp(&states[table[slot]], s, sizeof *s) == 0) {
            *index = table[slot];
            return false;
        }
        slot = (slot + 1) % table_size;
    }
    if (nstates == cap_states) {
        *index = UINT32_MAX;
        return false;
    }
    memcpy(&states[nstates], s, sizeof *s);
    parent[nstates] = from;
    depth[nstates] = from == UINT32_MAX ? 0 : (uint8_t)(depth[from] < 255 ? depth[from] + 1 : 255);
    via[nstates] = a;
    table[slot] = (uint32_t)nstates;
    *index = (uint32_t)nstates++;
    return true;
}

static void print_trace(uint32_t index, Action last, const State *bad)
{
    static Action path[4096];
    int len = 0;
    for (uint32_t i = index; parent[i] != UINT32_MAX && len < 4096; i = parent[i]) path[len++] = via[i];
    printf("  trace (%d steps):\n", len + 1);
    for (int k = len - 1; k >= 0; k--) {
        printf("    %2d. ", len - k);
        print_action(stdout, path[k]);
        printf("\n");
    }
    printf("    %2d. ", len + 1);
    print_action(stdout, last);
    printf("\n  state after the violating step:\n");
    print_state(stdout, bad);
}

static int run_bfs(const char *inits, int timers, int cmds, size_t max_states)
{
    cap_states = max_states;
    states = malloc(cap_states * sizeof *states);
    parent = malloc(cap_states * sizeof *parent);
    via = malloc(cap_states * sizeof *via);
    depth = malloc(cap_states);
    table_size = cap_states * 2 + 1;
    table = malloc(table_size * sizeof *table);
    if (!states || !parent || !via || !depth || !table) die("out of memory for the state store");
    memset(table, 0xff, table_size * sizeof *table);

    State init;
    init_state(&init, inits, timers, cmds);
    uint32_t index;
    insert(&init, UINT32_MAX, (Action){0}, &index);

    static Action acts[MSGCAP + 64];
    uint64_t transitions = 0, two_successor_steps = 0, stutters = 0;
    uint64_t decided_states = 0, all_decided_states = 0, chosen_states = 0;
    bool truncated = false, overflow = false;
    int max_n_seen = 0, first_cut_depth = -1, max_depth = 0;

    for (size_t head = 0; head < nstates; head++) {
        State cur;
        memcpy(&cur, &states[head], sizeof cur);
        int decided = 0;
        for (int i = 0; i < NN; i++) {
            decided += cur.node[i].agreed != 0;
            if (cur.node[i].pn > max_n_seen) max_n_seen = cur.node[i].pn;
        }
        if (depth[head] > max_depth) max_depth = depth[head];
        decided_states += decided > 0;
        all_decided_states += decided == NN;
        chosen_states += chosen_mask(&cur) != 0;

        int count = enabled(&cur, acts, MSGCAP + 64);
        for (int k = 0; k < count; k++) {
            State next[2];
            bool ok;
            int n = apply(&cur, acts[k], next, &ok, &overflow);
            two_successor_steps += n == 2;
            for (int j = 0; j < n; j++) {
                Action a = acts[k];
                a.pick = (uint8_t)j;
                transitions++;
                if (!ok) {
                    printf("VIOLATION %s\n", violation);
                    print_trace((uint32_t)head, a, &next[j]);
                    printf("RESULT: VIOLATION after %zu states, %" PRIu64 " transitions\n",
                           nstates, transitions);
                    return 1;
                }
                if (memcmp(&next[j], &cur, sizeof cur) == 0) {
                    stutters++;
                    continue;
                }
                if (!insert(&next[j], (uint32_t)head, a, &index) && index == UINT32_MAX) {
                    if (!truncated) first_cut_depth = depth[head];
                    truncated = true;
                }
            }
        }
    }
    printf("config inits=%s timers=%d cmds=%d duplication=%s reply_canonicalisation=%s dead_reply_pruning=%s\n", inits,
           timers, cmds, once ? "off" : "on", canon ? "on" : "off", prune ? "on" : "off");
    printf("dead_reply_deliveries_validated=%" PRIu64 "\n", dead_checked);
    printf("states=%zu transitions=%" PRIu64 " distinct_messages=%d max_proposal_n=%d\n",
           nstates, transitions, nmsg, max_n_seen);
    printf("steps_with_two_successors=%" PRIu64 " stutter_steps=%" PRIu64 "\n",
           two_successor_steps, stutters);
    printf("states_with_a_chosen_value=%" PRIu64 " states_with_a_learner=%" PRIu64
           " states_with_all_three_learned=%" PRIu64 "\n",
           chosen_states, decided_states, all_decided_states);
    printf("deepest_stored_state=%d steps\n", max_depth);
    if (truncated && !overflow) {
        printf("state cap first hit while expanding a state at depth %d: every execution of at most "
               "%d steps was generated and checked\n", first_cut_depth, first_cut_depth + 1);
    }
    if (truncated || overflow) {
        printf("RESULT: NO VIOLATION FOUND, BUT SEARCH TRUNCATED (%s)\n",
               truncated ? "state cap reached" : "message table or pending list full");
        return 3;
    }
    printf("RESULT: EXHAUSTIVE within the bound, no violation of Q2a Q2b Q3 Q4 Q5a Q5b I1\n");
    return 0;
}

/* ---- random walk ------------------------------------------------------- */

static uint64_t rng_state;
static uint32_t rnd(void)
{
    rng_state = rng_state * UINT64_C(6364136223846793005) + UINT64_C(1442695040888963407);
    return (uint32_t)(rng_state >> 33);
}

static int run_rand(const char *inits, int timers, int cmds, long episodes, long steps, uint64_t seed)
{
    static Action acts[MSGCAP + 64];
    static Action hist[100000];
    rng_state = seed;
    uint64_t total = 0, learned_episodes = 0, all_learned = 0, two = 0, overflows = 0;
    int max_n_seen = 0;
    for (long e = 0; e < episodes; e++) {
        State cur;
        nmsg = 0;
        init_state(&cur, inits, timers, cmds);
        long len = 0;
        bool overflow = false;
        for (long t = 0; t < steps && !overflow; t++) {
            int count = enabled(&cur, acts, MSGCAP + 64);
            if (count == 0) break;
            int nctl = 0;
            while (nctl < count && acts[nctl].type < 2) nctl++;
            int pick;
            uint32_t r = rnd() % 100;
            if (nctl > 0 && (r < 6 || nctl == count)) {
                pick = (int)(rnd() % (uint32_t)nctl);
            } else if (nctl == count) {
                break;
            } else if (r < 70) {
                int window = count - nctl < 8 ? count - nctl : 8;
                pick = count - 1 - (int)(rnd() % (uint32_t)window);
            } else {
                pick = nctl + (int)(rnd() % (uint32_t)(count - nctl));
            }
            State next[2];
            bool ok;
            int n = apply(&cur, acts[pick], next, &ok, &overflow);
            total++;
            if (n == 0) continue;
            two += n == 2;
            int j = n == 2 ? (int)(rnd() % 2) : 0;
            Action a = acts[pick];
            a.pick = (uint8_t)j;
            if (len < 100000) hist[len++] = a;
            if (!ok) {
                printf("VIOLATION %s\n  trace (%ld steps):\n", violation, len);
                for (long k = 0; k < len; k++) {
                    printf("    %3ld. ", k + 1);
                    print_action(stdout, hist[k]);
                    printf("\n");
                }
                print_state(stdout, &next[j]);
                printf("RESULT: VIOLATION (seed %" PRIu64 ", episode %ld)\n", seed, e);
                return 1;
            }
            memcpy(&cur, &next[j], sizeof cur);
        }
        overflows += overflow;
        int decided = 0;
        for (int i = 0; i < NN; i++) {
            decided += cur.node[i].agreed != 0;
            if (cur.node[i].pn > max_n_seen) max_n_seen = cur.node[i].pn;
        }
        learned_episodes += decided > 0;
        all_learned += decided == NN;
    }
    printf("config inits=%s timers=%d cmds=%d episodes=%ld steps=%ld seed=%" PRIu64
           " duplication=%s reply_canonicalisation=%s dead_reply_pruning=%s\n",
           inits, timers, cmds, episodes, steps, seed, once ? "off" : "on", canon ? "on" : "off",
           prune ? "on" : "off");
    printf("dead_reply_deliveries_validated=%" PRIu64 "\n", dead_checked);
    printf("handler_steps=%" PRIu64 " steps_with_two_successors=%" PRIu64
           " episodes_with_a_learner=%" PRIu64 " episodes_all_learned=%" PRIu64
           " max_proposal_n=%d episodes_cut_by_message_table=%" PRIu64 "\n",
           total, two, learned_episodes, all_learned, max_n_seen, overflows);
    printf("RESULT: RANDOM WALK, no violation of Q2a Q2b Q3 Q4 Q5a Q5b I1\n");
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 2) {
        /* mode suffixes: 'c' = canon, 'p' = prune dead replies,
         * '1' = deliver every message at most once */
        char *mode = argv[1];
        size_t len = strlen(mode);
        while (len > 0 && strchr("c1p", mode[len - 1]) != NULL) {
            if (mode[len - 1] == 'c') canon = true;
            else if (mode[len - 1] == 'p') prune = true;
            else once = true;
            mode[--len] = '\0';
        }
    }
    if (argc >= 5 && strcmp(argv[1], "bfs") == 0) {
        size_t max_states = argc >= 6 ? (size_t)strtoull(argv[5], NULL, 10) : 2000000;
        if (atoi(argv[3]) + atoi(argv[4]) > MAXN) die("budget exceeds MAXN");
        return run_bfs(argv[2], atoi(argv[3]), atoi(argv[4]), max_states);
    }
    if (argc >= 8 && strcmp(argv[1], "rand") == 0) {
        if (atoi(argv[3]) + atoi(argv[4]) > MAXN) die("budget exceeds MAXN");
        return run_rand(argv[2], atoi(argv[3]), atoi(argv[4]), atol(argv[5]), atol(argv[6]),
                        strtoull(argv[7], NULL, 10));
    }
    fprintf(stderr, "usage: explore bfs <inits> <timers> <cmds> [max_states]\n"
                    "       explore rand <inits> <timers> <cmds> <episodes> <steps> <seed>\n");
    return 2;
}
