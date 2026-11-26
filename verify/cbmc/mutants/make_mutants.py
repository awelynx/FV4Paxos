#!/usr/bin/env python3
"""Regenerate the mutants of c1/paxos.c used by the contract experiments.

    python3 verify/cbmc/mutants/make_mutants.py      (from the repository root)

Each mutant is a full patched COPY of c1/paxos.c (c1/ is never edited) plus a
unified diff next to it.  Every patch replaces exactly one occurrence of OLD by
NEW; the script stops if OLD does not occur exactly once.  k4_paxos.c (R21) was
made the same way by hand and is not regenerated here.
"""
import difflib
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[3]
SOURCE = ROOT / "c1" / "paxos.c"
OUT = pathlib.Path(__file__).resolve().parent

MUTANTS = {
    # ---- R23a: accept request ------------------------------------------------
    "m23a_strict": (
        "        if (message->data.accept_request.n >= attr->n_p) {\n",
        "        /* MUTANT m23a_strict: an accept with n == n_p is rejected. */\n"
        "        if (message->data.accept_request.n > attr->n_p) {\n",
    ),
    "m23a_reply_after": (
        "        reply.data.accept_response.n_p = attr->n_p;\n"
        "        if (message->data.accept_request.n >= attr->n_p) {\n"
        "            attr->n_p = message->data.accept_request.n;\n"
        "            attr->n_a = message->data.accept_request.n;\n"
        "            attr->v_a = message->data.accept_request.value;\n"
        "            reply.data.accept_response.ok = true;\n"
        "        }\n",
        "        if (message->data.accept_request.n >= attr->n_p) {\n"
        "            attr->n_p = message->data.accept_request.n;\n"
        "            attr->n_a = message->data.accept_request.n;\n"
        "            attr->v_a = message->data.accept_request.value;\n"
        "            reply.data.accept_response.ok = true;\n"
        "        }\n"
        "        /* MUTANT m23a_reply_after: the reply reports n_p AFTER the update. */\n"
        "        reply.data.accept_response.n_p = attr->n_p;\n",
    ),
    # ---- R23b: decide request ------------------------------------------------
    "m23b_no_va": (
        "        attr->agreed_value = message->data.decide_request.value;\n"
        "        attr->v_a = message->data.decide_request.value;\n",
        "        attr->agreed_value = message->data.decide_request.value;\n"
        "        /* MUTANT m23b_no_va: a decide no longer overwrites v_a. */\n",
    ),
    # ---- R24: replies --------------------------------------------------------
    "m24_no_dedupe": (
        "    if (proposer->responses[from]) {\n"
        "        out->nodes[out->count++] = current;\n"
        "        return PAXOS_OK;\n"
        "    }\n",
        "    /* MUTANT m24_no_dedupe: a second reply from the same peer is counted again. */\n",
    ),
    "m24_adopt_ge": (
        "        if (message->data.propose_response.n_a > proposer->n_a_max) {\n",
        "        /* MUTANT m24_adopt_ge: the value is adopted also when n_a == n_a_max. */\n"
        "        if (message->data.propose_response.n_a >= proposer->n_a_max) {\n",
    ),
    "m24_majority": (
        "    if (proposer->success_count >= (PaxosInt)(total / 2) + 1) {\n",
        "    /* MUTANT m24_majority: one success is treated as a majority of three. */\n"
        "    if (proposer->success_count >= (PaxosInt)(total / 2)) {\n",
    ),
    # ---- R25: start_propose / trigger_timer ----------------------------------
    "m25_same_n": (
        "    PaxosInt new_n = next_int(server->attribute.n_p);\n",
        "    /* MUTANT m25_same_n: the proposal number is n_p, not n_p + 1. */\n"
        "    PaxosInt new_n = server->attribute.n_p;\n",
    ),
    "m25_keep_n_a_max": (
        "    proposer->n_a_max = 0;\n",
        "    /* MUTANT m25_keep_n_a_max: n_a_max survives from the previous round. */\n",
    ),
    "m25_trigger_in_place": (
        "    PaxosStatus status = paxos_server_copy(server, &out->nodes[0]);\n"
        "    if (status != PAXOS_OK) {\n"
        "        return status;\n"
        "    }\n"
        "    /* The source triggers a retry even when agreed_value is already set. */\n"
        "    status = paxos_start_propose(&out->nodes[0]);\n"
        "    if (status != PAXOS_OK) {\n"
        "        paxos_server_free(&out->nodes[0]);\n"
        "        return status;\n"
        "    }\n",
        "    /* MUTANT m25_trigger_in_place: the proposal is started on the INPUT node,\n"
        "       which is then copied. */\n"
        "    PaxosStatus status = paxos_start_propose((PaxosServer *)server);\n"
        "    if (status != PAXOS_OK) {\n"
        "        return status;\n"
        "    }\n"
        "    status = paxos_server_copy(server, &out->nodes[0]);\n"
        "    if (status != PAXOS_OK) {\n"
        "        return status;\n"
        "    }\n",
    ),
}


def main():
    original = SOURCE.read_text()
    for name, (old, new) in MUTANTS.items():
        if original.count(old) != 1:
            raise SystemExit(f"{name}: the text to replace occurs {original.count(old)} times")
        mutated = original.replace(old, new)
        (OUT / f"{name}.c").write_text(mutated)
        diff = difflib.unified_diff(
            original.splitlines(keepends=True),
            mutated.splitlines(keepends=True),
            "c1/paxos.c",
            f"verify/cbmc/mutants/{name}.c",
        )
        (OUT / f"{name}.diff").write_text("".join(diff))
        print(f"wrote {name}.c and {name}.diff")


if __name__ == "__main__":
    main()
