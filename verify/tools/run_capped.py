#!/usr/bin/env python3
"""Run one heavy command with a hard memory cap, a time limit and no parallelism.

Every CBMC-class run in this project must go through this wrapper.

  python3 verify/tools/run_capped.py --mem-gb 8 --time-s 600 -- cbmc ...

- Only one wrapped command runs at a time on this machine. A second caller
  waits for the first to finish (or exits at once with --no-wait).
- The command runs in its own process group. The summed resident memory of the
  whole group is polled; when it exceeds the cap the group is killed.
- The watchdog is a separate process in its own session. If the caller is
  killed (even with SIGKILL) the watchdog keeps enforcing the caps until the
  command ends. SIGTERM, SIGINT or SIGHUP to the caller cancels the command.
- The command also gets a kernel CPU-time limit a little above the time limit,
  as a last resort if every watchdog is gone.
- Exit status: the command's own status, or 124 on the time limit, 137 on the
  memory cap, 143 when cancelled, 75 when --no-wait found another run.

The memory cap is enforced by polling, so a process can overshoot by whatever
it allocates within one polling interval.
"""
import argparse
import fcntl
import os
import resource
import signal
import subprocess
import sys
import time

LOCK_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), ".heavy-run.lock")
SIGNALS = (signal.SIGTERM, signal.SIGINT, signal.SIGHUP)


def group_rss_bytes(pgid):
    out = subprocess.run(["ps", "-axo", "pgid=,rss="], capture_output=True, text=True).stdout
    total = 0
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 2 and parts[0] == str(pgid):
            total += int(parts[1]) * 1024
    return total


def group_alive(pgid):
    out = subprocess.run(["ps", "-axo", "pgid=,stat="], capture_output=True, text=True).stdout
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 2 and parts[0] == str(pgid) and not parts[1].startswith("Z"):
            return True
    return False


def kill_group(pgid):
    for sig in (signal.SIGTERM, signal.SIGKILL):
        if not group_alive(pgid):
            return
        try:
            os.killpg(pgid, sig)
        except (ProcessLookupError, PermissionError):
            # macOS reports EPERM for a group that only holds zombies.
            pass
        time.sleep(0.5)


def say(text):
    try:
        print(text, file=sys.stderr, flush=True)
    except OSError:
        pass


def parse():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mem-gb", type=float, default=8.0)
    ap.add_argument("--time-s", type=float, default=600.0)
    ap.add_argument("--poll-s", type=float, default=0.2)
    ap.add_argument("--no-wait", action="store_true")
    ap.add_argument("--watchdog", action="store_true", help=argparse.SUPPRESS)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    args = ap.parse_args()
    args.cmd = args.cmd[1:] if args.cmd[:1] == ["--"] else args.cmd
    if not args.cmd:
        ap.error("no command given")
    return args


def watchdog(args):
    """Runs in its own session: holds the lock, starts the command, enforces the caps."""
    cancelled = []
    for sig in SIGNALS:
        signal.signal(sig, lambda *_: cancelled.append(1))

    lock = open(LOCK_PATH, "w")
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | (fcntl.LOCK_NB if args.no_wait else 0))
    except BlockingIOError:
        say("run_capped: another heavy run is in progress")
        return 75
    if cancelled:
        return 143

    cpu = int(args.time_s) + 60

    def limits():
        resource.setrlimit(resource.RLIMIT_CPU, (cpu, cpu))

    cap = int(args.mem_gb * 1024 ** 3)
    start = time.time()
    proc = subprocess.Popen(args.cmd, start_new_session=True, preexec_fn=limits)
    peak = 0
    verdict = "finished"
    while proc.poll() is None:
        rss = group_rss_bytes(proc.pid)
        peak = max(peak, rss)
        if cancelled:
            verdict = "CANCELLED"
        elif rss > cap:
            verdict = "MEMORY-LIMIT"
        elif time.time() - start > args.time_s:
            verdict = "TIME-LIMIT"
        if verdict != "finished":
            kill_group(proc.pid)
            break
        time.sleep(args.poll_s)
    proc.wait()
    say(
        f"run_capped: {verdict} wall={time.time() - start:.1f}s peak_rss={peak / 1024 ** 3:.2f}GB "
        f"cap={args.mem_gb:g}GB limit={args.time_s:g}s"
    )
    return {"MEMORY-LIMIT": 137, "TIME-LIMIT": 124, "CANCELLED": 143}.get(verdict, proc.returncode)


def main():
    args = parse()
    if args.watchdog:
        return watchdog(args)
    # Caller side: start the watchdog detached, relay cancellation, wait.
    inner = subprocess.Popen(
        [sys.executable, os.path.abspath(__file__), "--watchdog"] + sys.argv[1:],
        start_new_session=True,
    )
    for sig in SIGNALS:
        signal.signal(sig, lambda *_: inner.send_signal(signal.SIGTERM))
    while True:
        try:
            return inner.wait()
        except KeyboardInterrupt:
            inner.send_signal(signal.SIGTERM)


if __name__ == "__main__":
    sys.exit(main())
