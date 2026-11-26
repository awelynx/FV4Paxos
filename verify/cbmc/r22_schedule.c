/*
 * R22: bounded multi-step run from the initial state.
 *
 * Mirrors fuzzing/fuzz.c: paxos_schedule_init, then R22_STEPS steps, each
 * decoded from two nondeterministic bytes by paxos_schedule_decode and
 * executed by paxos_schedule_step; after the init and after every step the
 * status must be PAXOS_OK and paxos_schedule_consistent must hold; the
 * schedule is freed at the end.
 *
 * fuzz.c calls abort() when a check fails.  Here every check is an assertion
 * followed by an assumption of the same condition (ASSUME B1), so a failed
 * check is reported and the path stops there, as it does after abort().
 *
 * Build switches
 *   -DR22_STEPS=K          number of steps (required).
 *   -DR22_SPLIT=0|1|2      0: call paxos_schedule_step exactly as fuzz.c does.
 *                          1: call it through r22_step(), a case split over
 *                             the decoded event.  See the comment there.
 *                          2: as 1, and also split over schedule.pending_count.
 *   -DR22_PREFIX_LEN=m     the first m steps (m <= 12) replay the fixed
 *                          schedule r22_prefix below instead of taking
 *                          nondeterministic bytes; the remaining
 *                          R22_STEPS - m steps are nondeterministic.  Default 0.
 *   -DR22_ALLOW_NO_MEMORY  for runs in which malloc may fail: a step (or the
 *                          init) may return PAXOS_NO_MEMORY; the schedule must
 *                          still be consistent, the run ends, and everything
 *                          is freed and leak-checked.
 *   -DR22_COVER            add __CPROVER_cover goals (used with --cover cover).
 *
 * schedule.h comes from the include path: -I fuzzing for the original, or
 * -I verify/cbmc/sched_small for the reduced-pool copy.
 */
#include "schedule.h"

#ifndef R22_STEPS
#error "define R22_STEPS"
#endif
#ifndef R22_SPLIT
#define R22_SPLIT 0
#endif

#ifndef R22_PREFIX_LEN
#define R22_PREFIX_LEN 0
#endif
#if R22_PREFIX_LEN > 12 || R22_PREFIX_LEN > R22_STEPS
#error "R22_PREFIX_LEN must be at most 12 and at most R22_STEPS"
#endif

uint8_t nondet_uint8(void);

/*
 * One complete decision, as (opcode, selector) byte pairs for
 * paxos_schedule_decode: node s1 times out and proposes "v1"; its prepare is
 * delivered to s1 and s2; both promises are delivered; the accept request is
 * delivered to s1 and s2; both accept replies are delivered; the decide
 * request is delivered to s2, s1 and s3.  The prepare and accept requests to
 * s3 stay pending.  Only the first R22_PREFIX_LEN pairs are used.
 */
#ifndef R22_P0_OP
#define R22_P0_OP 3
#define R22_P0_SEL 0
#endif
/* R22_P0_OP / R22_P0_SEL override the first replayed step (default: s1 times
 * out); used with R22_PREFIX_LEN=1 to split K = 3 over the first event. */
static const uint8_t r22_prefix[12][2] = {
    {R22_P0_OP, R22_P0_SEL}, {0, 0}, {0, 1}, {0, 0}, {0, 1}, {0, 2},
    {0, 3}, {0, 2}, {0, 2}, {0, 4}, {0, 3}, {0, 2},
};

/* A braced block, not do { } while (0), so that --show-loops lists real loops only. */
#define CHECK(cond, text)                                                     \
    {                                                                         \
        _Bool check_ok = (cond);                                              \
        __CPROVER_assert(check_ok, text);                                     \
        __CPROVER_assume(check_ok); /* ASSUME B1: stop where fuzz.c aborts */ \
    }

#ifdef R22_COVER
#define COVER(cond) __CPROVER_cover(cond)
#else
#define COVER(cond) ((void)0)
#endif

#if R22_SPLIT
/*
 * Case split around paxos_schedule_step.
 *
 * Why: when the node a step acts on is a symbolic array index, CBMC cannot see
 * that sizes such as peer_count are the constant 3, models the calloc/realloc
 * results as objects of symbolic size, and the formula for a SINGLE step
 * already has about 15 million variables.
 *
 * What: enumerate the possible values of event.kind and event.index and, for a
 * delivery, the three possible addressees.  In each case the same value is
 * written back before the real paxos_schedule_step is called:
 *   event.kind = kind, event.index = c           (no-ops: guarded by ==)
 *   schedule->pending[c].to = table[j]           (no-op: guarded by equality
 *                                                 of both fields of the address)
 * so each call executes exactly the step fuzz.c would execute.  Nothing is
 * assumed: the two assertions below ("R22 split: ...") fail if a decoded event
 * falls outside the enumerated cases, in which case the split would be
 * incomplete and the run must not be read as a pass.
 *
 * step_number is the number of steps already taken.  The pool holds at most
 * 3 messages per step taken, so a network event can only select an index
 * below 3 * step_number; this bound is not assumed either, it is covered by
 * the exhaustiveness assertion.
 *
 * R22_SPLIT=2 additionally enumerates schedule->pending_count (0 .. 3 *
 * step_number) and writes the same value back, so that the write
 * pending[pending_count++] in append_pending has a constant index.
 */
static PaxosStatus r22_step(PaxosSchedule *schedule, PaxosScheduleEvent event, size_t step_number)
{
    PaxosStatus status = PAXOS_PANIC;
    _Bool done = 0;
#if R22_SPLIT >= 2
    for (size_t pool = 0; pool <= step_number * PAXOS_SCHEDULE_NODES; ++pool) {
        if (schedule->pending_count != pool) {
            continue;
        }
        schedule->pending_count = pool;
#else
    const size_t pool = step_number * PAXOS_SCHEDULE_NODES;
    {
#endif
    for (int kind = 0; kind < PAXOS_EVENT_KIND_COUNT; ++kind) {
        if ((int)event.kind != kind) {
            continue;
        }
        event.kind = (PaxosScheduleEventKind)kind;
        const _Bool network = kind == PAXOS_EVENT_DELIVER || kind == PAXOS_EVENT_DUPLICATE ||
                              kind == PAXOS_EVENT_DROP;
        const size_t limit = network ? pool : (size_t)PAXOS_SCHEDULE_NODES;
        for (size_t c = 0; c < limit; ++c) {
            if (event.index != c) {
                continue;
            }
            event.index = c;
            if (kind == PAXOS_EVENT_DELIVER || kind == PAXOS_EVENT_DUPLICATE) {
                CHECK(c < schedule->pending_count,
                      "R22 split: a network event selects a pending message");
                /* the peer table of fuzzing/schedule.c, reached through node 0 */
                const PaxosAddress *table = schedule->nodes[0].attribute.peers;
                for (size_t j = 0; j < PAXOS_SCHEDULE_NODES; ++j) {
                    const PaxosAddress to = schedule->pending[c].to;
                    if (to.data != table[j].data || to.length != table[j].length) {
                        continue;
                    }
                    schedule->pending[c].to = table[j];
                    status = paxos_schedule_step(schedule, event);
                    done = 1;
                    break;
                }
            } else {
                status = paxos_schedule_step(schedule, event);
                done = 1;
            }
            break;
        }
        break;
    }
#if R22_SPLIT >= 2
        break;
#endif
    }
    CHECK(done, "R22 split: the case split is exhaustive");
    return status;
}
#endif

int main(void)
{
    PaxosSchedule schedule;
    PaxosStatus status = paxos_schedule_init(&schedule);
#ifdef R22_ALLOW_NO_MEMORY
    CHECK(status == PAXOS_OK || status == PAXOS_NO_MEMORY,
          "R22 init returns PAXOS_OK or PAXOS_NO_MEMORY");
    if (status == PAXOS_NO_MEMORY) {
        /* paxos_schedule_init has already released what it allocated */
        COVER(1);
        return 0;
    }
#else
    CHECK(status == PAXOS_OK, "R22 init returns PAXOS_OK");
#endif
    CHECK(paxos_schedule_consistent(&schedule), "R22 initial schedule is consistent");

    for (size_t i = 0; i < R22_STEPS; ++i) {
        uint8_t opcode;
        uint8_t selector;
        if (i < R22_PREFIX_LEN) {
            opcode = r22_prefix[i][0];
            selector = r22_prefix[i][1];
        } else {
            opcode = nondet_uint8();
            selector = nondet_uint8();
        }
        PaxosScheduleEvent event = paxos_schedule_decode(&schedule, opcode, selector);
#if R22_SPLIT
        if (i < R22_PREFIX_LEN) {
            /* replayed step: the event is a constant, nothing to split */
            status = paxos_schedule_step(&schedule, event);
        } else {
            status = r22_step(&schedule, event, i);
        }
#else
        status = paxos_schedule_step(&schedule, event);
#endif
#ifdef R22_ALLOW_NO_MEMORY
        CHECK(status == PAXOS_OK || status == PAXOS_NO_MEMORY,
              "R22 step returns PAXOS_OK or PAXOS_NO_MEMORY");
        CHECK(paxos_schedule_consistent(&schedule), "R22 schedule is consistent after the step");
        if (status == PAXOS_NO_MEMORY) {
            COVER(1);
            break;
        }
#else
        CHECK(status == PAXOS_OK, "R22 step returns PAXOS_OK");
        CHECK(paxos_schedule_consistent(&schedule), "R22 schedule is consistent after the step");
#endif
        /* reachability goals, placed after the checks of the LAST step */
        if (i + 1 == R22_STEPS) {
            COVER(event.kind == PAXOS_EVENT_DELIVER);
            COVER(event.kind == PAXOS_EVENT_DUPLICATE);
            COVER(event.kind == PAXOS_EVENT_DROP);
            COVER(event.kind == PAXOS_EVENT_TIMEOUT);
            COVER(event.kind == PAXOS_EVENT_PROPOSE_V1);
            COVER(event.kind == PAXOS_EVENT_PROPOSE_V2);
            COVER(schedule.pending_count == 0);
            COVER(schedule.pending_count == (size_t)R22_STEPS * PAXOS_SCHEDULE_NODES);
            COVER(schedule.nodes[1].attribute.n_p > 0);
            COVER(schedule.nodes[2].attribute.proposer.phase == PAXOS_PHASE_PROPOSE);
            COVER(schedule.nodes[0].attribute.proposer.response_count > 0);
            COVER(schedule.nodes[0].attribute.proposer.phase == PAXOS_PHASE_ACCEPT);
            COVER(schedule.nodes[1].attribute.n_a > 0);
            COVER(schedule.nodes[0].attribute.proposer.phase == PAXOS_PHASE_DECIDE);
            COVER(schedule.nodes[1].attribute.agreed_value.kind != PAXOS_VALUE_NIL);
        }
    }

    paxos_schedule_free(&schedule);
    COVER(1);
    return 0;
}
