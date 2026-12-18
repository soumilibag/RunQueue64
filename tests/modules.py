"""Inspect packaged modules and exercise recovery in disposable boot images."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def run(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)


def verify(image, work):
    for name in ("client.bin", "server.bin", "limine.conf"):
        target = work / name
        run("xorriso", "-osirrox", "on", "-indev", image, "-extract", "/" + name, target)
        expected = Path(name) if name == "limine.conf" else Path("build", name)
        if target.read_bytes() != expected.read_bytes():
            raise ValueError(f"{name} differs from its build input")
    config = (work / "limine.conf").read_text().splitlines()
    paths = [line.strip().split(": ", 1)[1] for line in config
             if line.strip().startswith("module_path: ")]
    if sorted(paths) != ["boot():/client.bin", "boot():/server.bin"]:
        raise ValueError(f"Unexpected boot module paths: {paths}")


with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    if sys.argv[1:2] == ["--verify"]:
        verify(sys.argv[2], work)
    else:
        for scenario in ("missing", "invalid"):
            tree = work / scenario
            shutil.copytree("build/iso", tree)
            if scenario == "missing":
                config = tree / "limine.conf"
                config.write_text("".join(line for line in config.read_text().splitlines(True)
                                          if "server" not in line))
            else:
                binary = tree / "server.bin"
                data = bytearray(binary.read_bytes())
                data[-1] ^= 1
                binary.write_bytes(data)
            iso = work / (scenario + ".iso")
            run("xorriso", "-as", "mkisofs", "-quiet", "-b", "limine-bios-cd.bin",
                "-no-emul-boot", "-boot-load-size", "4", "-boot-info-table", "-o", iso, tree)
            run(sys.executable, "tests/boot.py", "qemu-system-x86_64", "-m", "128M",
                "-cdrom", iso, "-display", "none", "-serial", "stdio", "-monitor", "none",
                "-no-reboot", "-device", "isa-debug-exit,iobase=0xf4,iosize=1",
                env=dict(os.environ, RQ_MODULE_ERROR=scenario.title() + " module: server"))
