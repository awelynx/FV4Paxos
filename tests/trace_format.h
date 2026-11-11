#ifndef FV4PAXOS_TRACE_FORMAT_H
#define FV4PAXOS_TRACE_FORMAT_H

#include "../c1/paxos.h"

const char *trace_boolean(bool value);
void trace_server(const char *label, const PaxosServer *node);
void trace_message(const char *label, const PaxosMessage *message);
void trace_outbox(PaxosMessageList outbox);

#endif
