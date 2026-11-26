cbmc -DR21_COVER -I c1 verify/cbmc/r21_prepare.c c1/paxos.c --malloc-may-fail --malloc-fail-null --drop-unused-functions --cover cover 
