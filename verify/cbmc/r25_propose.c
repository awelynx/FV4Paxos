/*
 * R25: single-step contracts of paxos_start_propose (default) and
 * paxos_trigger_timer (-DR25_TRIGGER) on an arbitrary node (contract.h,
 * assumptions C1..C5).  The pre-state outbox is empty, as contract.h builds
 * it.  In the trigger harness the timer is NULL or set, nondeterministically.
 * No harness-specific assumption.
 *
 * Counters move by next_int, which wraps INT64_MAX to INT64_MIN on purpose
 * (c1/paxos.c line 206-210); the contract is stated with the same wrap.
 */
#include "contract.h"

/* message i of the prepare broadcast */
static bool prepare_matches(const PaxosMessage *m, size_t i, const Snapshot *pre)
{
    return m->kind == PAXOS_PROPOSE_REQUEST && same_text(m->from, peers[pre->attr.me]) &&
           same_text(m->to, peers[i]) &&
           m->session_id == wrapping_next(pre->attr.proposer.session_id) &&
           m->data.propose_request.n == wrapping_next(pre->attr.n_p);
}

/* The node after a started proposal: checked field by field. */
static void check_started(const PaxosServer *node, const Snapshot *pre)
{
    const PaxosProposer *p = &node->attribute.proposer;
    const PaxosProposer *old = &pre->attr.proposer;
    CHECK(p->n == wrapping_next(pre->attr.n_p), "R25 started: proposer.n == next_int(old n_p)");
    CHECK(p->session_id == wrapping_next(old->session_id),
          "R25 started: session id == next_int(old session id)");
    CHECK(p->phase == PAXOS_PHASE_PROPOSE, "R25 started: phase is propose");
    CHECK(p->success_count == 0 && p->response_count == 0 && bits_are(p, false, false, false),
          "R25 started: counters and bits cleared");
    CHECK(p->n_a_max == 0, "R25 started: n_a_max == 0");
    CHECK(same_value(p->value, old->initial_value), "R25 started: value == initial value");
    CHECK(same_value(p->initial_value, old->initial_value), "R25 started: initial value unchanged");
    CHECK(acceptor_same(&node->attribute, pre) && identity_same(&node->attribute, pre),
          "R25 started: n_p, n_a, v_a, agreed_value, me, peers, timer unchanged");
    CHECK(node->response.count == 3 && node->response.items != NULL,
          "R25 started: exactly three outgoing messages");
    if (node->response.count == 3 && node->response.items != NULL) {
        CHECK(prepare_matches(&node->response.items[0], 0, pre) &&
              prepare_matches(&node->response.items[1], 1, pre) &&
              prepare_matches(&node->response.items[2], 2, pre),
              "R25 started: one ProposeRequest per peer with the new n and session id");
    }
}

int main(void)
{
    PaxosServer server;
    arbitrary_server(&server);
#ifdef R25_TRIGGER
    if (nondet_bool()) {
        server.attribute.timeout = NULL;
    }
#endif
    const Snapshot pre = snapshot_of(&server);
    const bool has_value = pre.attr.proposer.initial_value.kind != PAXOS_VALUE_NIL;

#ifndef R25_TRIGGER
    /* ---------- paxos_start_propose, in place ---------- */
    PaxosStatus status = paxos_start_propose(&server);

    CHECK(status == PAXOS_OK || (ALLOC_MAY_FAIL && has_value && status == PAXOS_NO_MEMORY),
          "R25 start: PAXOS_OK (or PAXOS_NO_MEMORY when allocation may fail and there is a value)");
    if (!has_value || status != PAXOS_OK) {
        CHECK(input_untouched(&server, &pre),
              "R25 start: nil initial value or no memory: nothing changes, nothing is sent");
    } else {
        check_started(&server, &pre);
    }
    paxos_server_free(&server);

    COVER(status == PAXOS_OK && !has_value);
    COVER(status == PAXOS_OK && has_value);
    COVER(status == PAXOS_NO_MEMORY);
    COVER(status == PAXOS_OK && has_value && pre.attr.n_p == INT64_MAX);
    COVER(status == PAXOS_OK && has_value && pre.attr.proposer.session_id == INT64_MAX);
    COVER(status == PAXOS_OK && has_value && pre.attr.proposer.phase == PAXOS_PHASE_DECIDE &&
          pre.attr.agreed_value.kind != PAXOS_VALUE_NIL);
    COVER(1);
#else
    /* ---------- paxos_trigger_timer ---------- */
    const bool timer_set = pre.attr.timeout != NULL;
    PaxosSuccessors out;
    PaxosStatus status = paxos_trigger_timer(&server, &out);

    CHECK(input_untouched(&server, &pre), "R25 trigger: input node untouched");
    CHECK(status == PAXOS_OK || (ALLOC_MAY_FAIL && timer_set && status == PAXOS_NO_MEMORY),
          "R25 trigger: PAXOS_OK (or PAXOS_NO_MEMORY when allocation may fail and the timer is set)");
    if (!timer_set) {
        CHECK(out.is_nil && out.count == 0 && owns_nothing(&out.nodes[0]) &&
              owns_nothing(&out.nodes[1]),
              "R25 trigger: disabled timer gives the nil list");
    } else if (status != PAXOS_OK) {
        CHECK(!out.is_nil && out.count == 0 && owns_nothing(&out.nodes[0]) &&
              owns_nothing(&out.nodes[1]),
              "R25 trigger: no memory: no successor, nothing to free");
    } else {
        CHECK(!out.is_nil && out.count == 1 && owns_nothing(&out.nodes[1]),
              "R25 trigger: exactly one successor");
        if (out.count == 1) {
            if (!has_value) {
                CHECK(unchanged_copy(&out.nodes[0], &pre),
                      "R25 trigger: nil initial value: unchanged successor, nothing sent");
            } else {
                check_started(&out.nodes[0], &pre);
                CHECK(out.nodes[0].attribute.proposer.responses != pre.attr.proposer.responses,
                      "R25 trigger: successor owns its own response bits");
            }
        }
    }
    paxos_successors_free(&out);
    paxos_server_free(&server);

    COVER(status == PAXOS_OK && !timer_set);
    COVER(status == PAXOS_OK && timer_set && !has_value);
    COVER(status == PAXOS_OK && timer_set && has_value);
    COVER(status == PAXOS_NO_MEMORY);
    COVER(status == PAXOS_OK && timer_set && has_value && pre.attr.n_p == INT64_MAX);
    /* the timer retries even when a value is already agreed */
    COVER(status == PAXOS_OK && timer_set && has_value &&
          pre.attr.agreed_value.kind != PAXOS_VALUE_NIL);
    COVER(1);
#endif
    return 0;
}
