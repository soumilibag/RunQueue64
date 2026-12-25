import os
import re
import select
import subprocess
import sys
import time

if not __debug__:
    raise SystemExit("Tests require Python assertions")

rounds = int(os.environ.get("RQ_STRESS", "0"))


def cases():
    module_error = os.environ.get("RQ_MODULE_ERROR")
    if module_error:
        for _ in range(2):
            yield b"isolate", module_error.encode()
        yield b"pages", b"64 pages verified"
        yield b"help", b"jobs 1..8"
        return
    yield b"he\x83lp", b"jobs 1..8"
    yield b"help", b"jobs 1..8"
    yield b"break", b"Breakpoint resumed at 0x"
    yield b"priority", b"  priority"
    yield b"mlfq", b"  feedback"
    yield b"stack", b"shell_loop"
    yield b"log", b"Physical memory regions indexed"
    yield b"mem", b"KiB usable"
    yield b"pages", b"64 pages verified"
    for invalid in (b"", b"0", b"9", b"11", b"1x", b"-1"):
        yield b"jobs " + invalid, b"Usage"
    yield b"bad", b"Unknown command"
    yield b"heax\x08p", b"16384 bytes free"
    yield b"heax\x7fp", b"16384 bytes free"
    yield b"x" * 80, b"Unknown command"
    for size in (1, 8, 8):
        yield f"jobs {size}".encode(), b"resources reclaimed"
    for invalid in (b"mix 1", b"mix 9", b"mix 88", b"mix "):
        yield invalid, b"Usage: mix"
    yield b"policy fifo", b"Unknown command"
    for size in (2, 4, 8):
        yield f"mix {size}".encode(), b"Mixed workload verified"
    # Locks, queues and job recovery must not depend on the dispatch order.
    for name, label in ((b"adaptive", b"Adaptive"), (b"priority", b"Priority"),
                        (b"mlfq", b"MLFQ"), (b"rr", b"Round robin")):
        yield b"policy " + name, b"Job policy: " + label
        yield b"sync", b"handoff verified"
        yield b"jobs 8", b"resources reclaimed"
    yield b"policy", b"Job policy: Round robin"
    for i in range(2 + rounds):
        if i >= 2:
            yield f"jobs {(i - 2) % 8 + 1}".encode(), b"resources reclaimed"
        yield b"sync", b"handoff verified"
        yield b"isolate", b"client fault contained | server exited"
        yield b"log", b"Ring 3 IPC completed"
        yield b"heap", b"16384 bytes free"
        yield b"pages", b"64 pages verified"
        yield b"latency", b"simulated ticks"
        if i % 8 == 0:
            yield b"bench", b"Adaptive"
            yield b"trace", b"wakeup"
            yield b"pages", b"64 pages verified"


def prompt(vm):
    data = bytearray()
    deadline = time.monotonic() + 25
    while not data.endswith(b"rq> "):
        remaining = deadline - time.monotonic()
        if remaining <= 0 or not select.select([vm.stdout], [], [], remaining)[0]:
            raise TimeoutError(data)
        chunk = os.read(vm.stdout.fileno(), 1024)
        if not chunk:
            raise RuntimeError(data)
        data.extend(chunk)
        if b"PANIC vector=" in data or len(data) > 65536:
            raise RuntimeError(data)
    if not rounds:
        print(data.decode(errors="replace"))
    return data


with subprocess.Popen(sys.argv[1:], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
    try:
        assert b"RunQueue64" in prompt(vm)
        for command, expected in cases():
            vm.stdin.write(command + b"\n")
            vm.stdin.flush()
            output = prompt(vm)
            if command == b"isolate" and os.environ.get("RQ_GUEST_FAULT") == "1":
                assert expected + b"\n" in output.replace(b"\r", b""), output
                assert b"Isolation check failed" in output, output
            else:
                assert expected in output and b"failed" not in output.lower(), (command, output)
            if command == b"log":
                assert b"Scheduler capture refreshed" not in output, output
            if expected == b"resources reclaimed":
                size = int(command.split()[1])
                assert f"{size} exited, {3 * size} sleeps".encode() in output
                assert int(re.search(rb"(\d+) ticks,", output)[1]) >= 3 * size
            if command in (b"priority", b"mlfq"):
                totals = re.findall(rb"runs=(\d+) max_wait=(\d+) iterations=(\d+)", output)
                assert len(totals) == 3 and all(int(r[2]) for r in totals)
                assert sum(int(r[0]) for r in totals) == 60 and int(totals[2][0]) == 15
            if expected == b"Mixed workload verified":
                size = int(command.split()[1])
                rows = {name: [int(v) for v in values] for name, *values in re.findall(
                    rb"(?m)^(.+?) wakes=(\d+) wake_wait=(\d+) input_max=(\d+) compute_max=(\d+)", output)}
                assert len(rows) == 4, output
                assert max(rows[b"Adaptive"][2:]) <= size
                assert rows[b"Adaptive"][1] <= rows[b"Round robin"][1], output
            if command == b"trace":
                assert re.findall(rb"(?m)^(\d+)  ", output) == [str(i).encode() for i in range(12)]
            if command == b"latency":
                assert b"input n=1000 p50=0 p95=1 p99=1 max=1" in output
                assert b"input n=1000 p50=0 p95=0 p99=0 max=0" in output
            if command == b"sync":
                assert b"Batch recovery verified" in output
                for slots in (b"1", b"8"):
                    assert re.search(rb"capacity=" + slots +
                                     rb" full_waits=[1-9]\d* empty_waits=[1-9]\d* verified=1000", output)
            if command == b"bench":
                baseline, adaptive = output.split(b"Adaptive")
                for report in (baseline, adaptive):
                    rows = re.findall(rb"runs=(\d+) max_wait=(\d+) iterations=(\d+)", report)
                    assert len(rows) == 3 and sum(int(r[0]) for r in rows) == 60
                    assert all(int(r[2]) > 0 for r in rows)
                    assert abs(int(rows[0][0]) - int(rows[1][0])) <= 1
                    assert b"over 15 wakes" in report
                assert b"8 ticks over 15 wakes" in baseline
                assert b"0 ticks over 15 wakes" in adaptive
        vm.stdin.write(b"halt\n")
        vm.stdin.flush()
        assert vm.wait(timeout=3) == 33
        print("Module recovery passed" if os.environ.get("RQ_MODULE_ERROR")
              else f"Boot passed with {2 + rounds} synchronization runs")
    finally:
        if vm.poll() is None:
            vm.kill()
