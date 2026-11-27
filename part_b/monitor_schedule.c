#include "schedule.h"

static bool offered_v2;

static PaxosStatus monitored_step(PaxosSchedule *schedule, PaxosScheduleEvent event)
{
    PaxosValue before[PAXOS_SCHEDULE_NODES];
    for (size_t i = 0; i < PAXOS_SCHEDULE_NODES; ++i) {
        before[i] = schedule->nodes[i].attribute.agreed_value;
    }

    PaxosStatus status = paxos_schedule_step(schedule, event);
    if (status != PAXOS_OK) {
        return status;
    }
    offered_v2 |= event.kind == PAXOS_EVENT_PROPOSE_V2;

    const PaxosValue v1 = paxos_string(paxos_text("v1"));
    const PaxosValue v2 = paxos_string(paxos_text("v2"));
    PaxosValue learned = paxos_nil();
    for (size_t i = 0; i < PAXOS_SCHEDULE_NODES; ++i) {
        const PaxosValue after = schedule->nodes[i].attribute.agreed_value;
        __CPROVER_assert(before[i].kind == PAXOS_VALUE_NIL ||
                         paxos_value_equals(before[i], after),
                         "P3 decision stability");
        if (after.kind != PAXOS_VALUE_NIL) {
            __CPROVER_assert(paxos_value_equals(after, v1) ||
                             (offered_v2 && paxos_value_equals(after, v2)),
                             "P2 validity against offered values");
            __CPROVER_assert(learned.kind == PAXOS_VALUE_NIL ||
                             paxos_value_equals(learned, after), "P1 agreement");
            learned = after;
        }
        if (schedule->steps == 12) {
            __CPROVER_assert(paxos_value_equals(after, v1),
                             "fixed decision prefix learns v1 at every node");
        }
    }
    return status;
}

/* Reuse the Part C R22 driver while checking each completed transition. */
#define paxos_schedule_step monitored_step
#include "../verify/cbmc/r22_schedule.c"
#undef paxos_schedule_step
