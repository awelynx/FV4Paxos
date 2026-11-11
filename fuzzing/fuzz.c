#include "schedule.h"

#include <stdlib.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    PaxosSchedule schedule;
    if (paxos_schedule_init(&schedule) != PAXOS_OK ||
        !paxos_schedule_consistent(&schedule)) {
        abort();
    }

    size_t steps = size / PAXOS_SCHEDULE_BYTES_PER_STEP;
    if (steps > PAXOS_SCHEDULE_STEPS) {
        steps = PAXOS_SCHEDULE_STEPS;
    }
    for (size_t i = 0; i < steps; ++i) {
        size_t offset = i * PAXOS_SCHEDULE_BYTES_PER_STEP;
        PaxosScheduleEvent event = paxos_schedule_decode(&schedule, data[offset], data[offset + 1]);
        if (paxos_schedule_step(&schedule, event) != PAXOS_OK ||
            !paxos_schedule_consistent(&schedule)) {
            abort();
        }
    }

    paxos_schedule_free(&schedule);
    return 0;
}
