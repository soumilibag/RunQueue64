"""Inspect packaged modules and exercise recovery in disposable boot images."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def run(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)


def check_pairings(config):
    expected = {"boot():/client.bin": "client", "boot():/server.bin": "server"}
    seen = set()
    pending = None
    for line in config.splitlines():
        key, _, value = line.partition(":")
        key, value = key.strip(), value.strip()
        if key == "module_path":
            if pending is not None:
                raise ValueError(f"Missing module_cmdline for {pending}")
            if value not in expected or value in seen:
                raise ValueError(f"Unexpected or repeated module_path: {value}")
            pending = value
        elif key == "module_cmdline":
            if pending is None:
                raise ValueError(f"Unpaired module_cmdline: {value}")
            if value != expected[pending]:
                raise ValueError(f"{pending} expects module_cmdline {expected[pending]!r}, got {value!r}")
            seen.add(pending)
            pending = None
    if pending is not None:
        raise ValueError(f"Missing module_cmdline for {pending}")
    if seen != expected.keys():
        raise ValueError(f"Missing module paths: {sorted(expected.keys() - seen)}")


def verify(image, work):
    for name in ("client.bin", "server.bin", "limine.conf"):
        target = work / name
        run("xorriso", "-osirrox", "on", "-indev", image, "-extract", "/" + name, target)
        if name == "limine.conf":
            check_pairings(target.read_text())
        expected = Path(name) if name == "limine.conf" else Path("build", name)
        if target.read_bytes() != expected.read_bytes():
            raise ValueError(f"{name} differs from its build input")


def check_bad_images(work):
    tree = work / "labels"
    shutil.copytree("build/iso", tree)
    config = tree / "limine.conf"
    original = config.read_text()
    client = "module_cmdline: client"
    server = "module_cmdline: server"
    swapped = original.replace(client, "@swap@").replace(server, client).replace("@swap@", server)
    cases = [
        (swapped, "client.bin expects module_cmdline 'client', got 'server'"),
        (original.replace(client, ""), "Missing module_cmdline for boot():/client.bin"),
        (original.replace(server, ""), "Missing module_cmdline for boot():/server.bin"),
        (original.replace(server, client), "server.bin expects module_cmdline 'server', got 'client'"),
        (original + "\n" + server, "Unpaired module_cmdline: server"),
    ]
    for index, (contents, diagnostic) in enumerate(cases):
        config.write_text(contents)
        iso = work / f"labels-{index}.iso"
        run("xorriso", "-as", "mkisofs", "-quiet", "-o", iso, tree)
        result = subprocess.run([sys.executable, __file__, "--verify", iso],
                                capture_output=True, text=True)
        if result.returncode == 0 or "ValueError:" not in result.stderr or diagnostic not in result.stderr:
            raise AssertionError(f"Expected {diagnostic}, got {result.stderr}")
    print(f"Rejected {len(cases)} malformed module configurations")


def guest_probe(tree, source):
    # Assemble a replacement client with a valid module header and checksum.
    flat = tree.parent / "probe.flat"
    obj = tree.parent / "probe.o"
    run("as", "--64", "-o", obj, input=(".text\n" + source + "\nud2\n").encode())
    run("objcopy", "-O", "binary", "-j", ".text", obj, flat)
    run(sys.executable, "tools/module.py", flat, tree / "client.bin")


with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    if sys.argv[1:2] == ["--verify"]:
        verify(sys.argv[2], work)
    else:
        verify("build/runqueue64.iso", work)
        check_bad_images(work)
        probes = {
            "kernel-read": ("mov 0xffffffff80000000, %rax", "vector=14 error=5"),
            "code-write": ("movb $0, 0x400000", "vector=14 error=7"),
            "data-exec": ("movb $0xc3, 0x401000; mov $0x401000, %eax; call *%rax",
                          "vector=14 error=21"),
            "stack-exec": ("push $0xc3; jmp *%rsp", "vector=14 error=21"),
            "launch": ("int $48", f"vector=13 error={(48 << 3) | 2}"),
            "spin": ("1: jmp 1b", "Guest timeout at tick 25"),
        }
        for scenario in ("missing", "invalid", *probes):
            tree = work / scenario
            shutil.copytree("build/iso", tree)
            expected = scenario.title() + " module: server"
            if scenario == "missing":
                config = tree / "limine.conf"
                config.write_text("".join(line for line in config.read_text().splitlines(True)
                                          if "server" not in line))
            elif scenario == "invalid":
                binary = tree / "server.bin"
                data = bytearray(binary.read_bytes())
                data[-1] ^= 1
                binary.write_bytes(data)
            else:
                source, expected = probes[scenario]
                guest_probe(tree, source)
            iso = work / (scenario + ".iso")
            run("xorriso", "-as", "mkisofs", "-quiet", "-b", "limine-bios-cd.bin",
                "-no-emul-boot", "-boot-load-size", "4", "-boot-info-table", "-o", iso, tree)
            run(sys.executable, "tests/boot.py", "qemu-system-x86_64", "-m", "128M",
                "-cdrom", iso, "-display", "none", "-serial", "stdio", "-monitor", "none",
                "-no-reboot", "-device", "isa-debug-exit,iobase=0xf4,iosize=1",
                env=dict(os.environ, RQ_MODULE_ERROR=expected,
                         RQ_GUEST_FAULT=str(int(scenario in probes))))
