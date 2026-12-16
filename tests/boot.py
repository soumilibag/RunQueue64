import os
import re
import select
import subprocess
import sys
import time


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
    print(data.decode(errors="replace"))
    return data


with subprocess.Popen(sys.argv[1:], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
    try:
        assert b"RunQueue64" in prompt(vm)
        for command, expected in [(b"mem", b"KiB usable"), (b"pages", b"64 pages verified"), (b"bench", b"Adaptive"),
                                  (b"trace", b"wakeup"), (b"pages", b"64 pages verified"), (b"bad", b"Unknown command")]:
            vm.stdin.write(command + b"\n")
            vm.stdin.flush()
            output = prompt(vm)
            assert expected in output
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
    finally:
        if vm.poll() is None:
            vm.kill()
