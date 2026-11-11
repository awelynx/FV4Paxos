#ifndef FV4PAXOS_SCHEDULE_H
#define FV4PAXOS_SCHEDULE_H

#include "../c1/paxos.h"

enum {
    PAXOS_SCHEDULE_NODES = 3,
    PAXOS_SCHEDULE_STEPS = 64,
    PAXOS_SCHEDULE_PENDING = PAXOS_SCHEDULE_STEPS * PAXOS_SCHEDULE_NODES,
    PAXOS_SCHEDULE_BYTES_PER_STEP = 2,
};

/* The numeric values are part of the corpus encoding. */
typedef enum {
    PAXOS_EVENT_DELIVER,
    PAXOS_EVENT_DUPLICATE,
    PAXOS_EVENT_DROP,
    PAXOS_EVENT_TIMEOUT,
    PAXOS_EVENT_PROPOSE_V1,
    PAXOS_EVENT_PROPOSE_V2,
    PAXOS_EVENT_KIND_COUNT
} PaxosScheduleEventKind;

typedef struct {
    PaxosScheduleEventKind kind;
    size_t index;  /* Pending occurrence for a network event, or node index. */
    bool second_successor;
} PaxosScheduleEvent;

typedef struct {
    PaxosServer nodes[PAXOS_SCHEDULE_NODES];
    PaxosMessage pending[PAXOS_SCHEDULE_PENDING];
    size_t pending_count;
    size_t steps;
} PaxosSchedule;

/* Starts the HW5 TestBfs1 configuration. Commands may propose either value. */
PaxosStatus paxos_schedule_init(PaxosSchedule *schedule);
void paxos_schedule_free(PaxosSchedule *schedule);

/* Decode a legal event for the current schedule. Network selectors are relative
 * to the eligible occurrences for the chosen kind. */
PaxosScheduleEvent paxos_schedule_decode(const PaxosSchedule *schedule,
                                         uint8_t opcode, uint8_t selector);

/* Deliver, deliver while retaining the original, drop, tick a timer, or issue
 * a local proposal. A second successor is chosen only when two are present. */
PaxosStatus paxos_schedule_step(PaxosSchedule *schedule, PaxosScheduleEvent event);

/* Checks the C representation and queue, independent of Paxos safety rules. */
bool paxos_schedule_consistent(const PaxosSchedule *schedule);

#endif
