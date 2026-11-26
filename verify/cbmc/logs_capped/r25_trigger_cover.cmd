cbmc -DR25_TRIGGER -DCONTRACT_COVER -I c1 verify/cbmc/r25_propose.c c1/paxos.c --malloc-may-fail --malloc-fail-null --drop-unused-functions --unwind 4 --no-unwinding-assertions --cover cover 
