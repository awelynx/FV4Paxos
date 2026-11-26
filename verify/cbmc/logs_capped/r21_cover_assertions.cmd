cbmc -I c1 verify/cbmc/r21_prepare.c c1/paxos.c --no-standard-checks --malloc-may-fail --malloc-fail-null --drop-unused-functions --cover assertion 
