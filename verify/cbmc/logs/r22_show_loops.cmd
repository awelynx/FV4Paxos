cbmc -DR22_STEPS=2 -DR22_SPLIT=2 -DR22_SCHEDULE_STEPS=2 -I c1 -I verify/cbmc/sched_small verify/cbmc/r22_schedule.c verify/cbmc/sched_small/schedule.c c1/paxos.c --drop-unused-functions --show-loops 
