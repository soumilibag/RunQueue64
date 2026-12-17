"""Exercise the PS/2 input path and capture the guest framebuffer via QMP."""
import json
import os
from pathlib import Path
import subprocess
import sys
import time

out = Path("build")
log = out / "keyboard.log"
log.write_bytes(b"")


def wait_for(message, count=1):
    deadline = time.monotonic() + 35
    while time.monotonic() < deadline:
        if log.read_bytes().count(message) >= count:
            return
        time.sleep(.1)
    raise TimeoutError(log.read_bytes())


def command(name, **args):
    vm.stdin.write(json.dumps({"execute": name, "arguments": args}) + "\n")
    vm.stdin.flush()
    while True:
        obj = json.loads(vm.stdout.readline())
        if "event" not in obj:
            if "error" in obj:
                raise RuntimeError(obj)
            return obj["return"]


def key(code):
    command("send-key", keys=[{"type": "qcode", "data": code}], **{"hold-time": 25})
    time.sleep(.09)


def capture(name):
    time.sleep(.35)
    path = (out / (name + ".png")).resolve()
    command("screendump", filename=str(path), format="png")
    data = path.read_bytes()
    assert data.startswith(b"\x89PNG") and len(data) > 5000
    return data


args = ["qemu-system-x86_64", "-m", "128M", "-display", "none", "-no-reboot",
        "-qmp", "stdio", "-serial", "file:" + str(log), "-cdrom", "build/runqueue64.iso",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=1"] + sys.argv[1:]
with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as vm:
    try:
        assert "QMP" in json.loads(vm.stdout.readline())
        command("qmp_capabilities")
        wait_for(b"rq> ")
        assert b"Framebuffer ready" in log.read_bytes()
        first = capture("timeline")
        key("right")
        assert capture("next") != first
        key("left")
        assert capture("previous") == first
        key("f2")
        comparison = capture("compare")
        assert comparison != first
        key("f3")
        for letter in "isolate":
            key(letter)
        key("ret")
        wait_for(b"server exited")
        wait_for(b"rq> ", 2)
        assert capture("console") not in (first, comparison)
        key("f1")
        assert capture("back") == first
        key("f4")
        time.sleep(2)
        assert capture("refresh") != first
        print("PS/2 input, isolation command and framebuffer views passed")
    finally:
        if vm.poll() is None:
            vm.kill()
