/*
 * R22, K = 3 decomposition: which events can the first step be?
 *
 * For every (opcode, selector) the event decoded on the freshly initialised
 * schedule must be a timeout or a proposal on node 0, 1 or 2.  Those are the
 * 9 first events enumerated by run.sh (group r22-first).
 */
#include "schedule.h"

uint8_t nondet_uint8(void);

int main(void)
{
    PaxosSchedule schedule;
    PaxosStatus status = paxos_schedule_init(&schedule);
    __CPROVER_assume(status == PAXOS_OK);
    __CPROVER_assert(schedule.pending_count == 0, "initial pool is empty");

    uint8_t opcode = nondet_uint8();
    uint8_t selector = nondet_uint8();
    PaxosScheduleEvent event = paxos_schedule_decode(&schedule, opcode, selector);

    __CPROVER_assert(event.kind == PAXOS_EVENT_TIMEOUT || event.kind == PAXOS_EVENT_PROPOSE_V1 ||
                         event.kind == PAXOS_EVENT_PROPOSE_V2,
                     "first event is a timeout or a proposal");
    __CPROVER_assert(event.index < PAXOS_SCHEDULE_NODES, "first event addresses node 0, 1 or 2");

    paxos_schedule_free(&schedule);
    return 0;
}
