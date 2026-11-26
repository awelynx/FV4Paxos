cbmc -DCONTRACT_COVER -I c1 verify/cbmc/r23b_decide.c c1/paxos.c --malloc-may-fail --malloc-fail-null --drop-unused-functions --unwind 4 --no-unwinding-assertions --cover cover 
