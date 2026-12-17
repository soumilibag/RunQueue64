"""The diagnostic CD must stop at the injected exception, before the shell."""
import subprocess
import sys

with subprocess.Popen(sys.argv[1:], stdout=subprocess.PIPE) as guest:
    try:
        guest.communicate(timeout=10)
        raise RuntimeError("Guest exited instead of halting at the probe")
    except subprocess.TimeoutExpired:
        guest.kill()
        output = guest.communicate()[0]
        for marker in (b"PANIC vector=6", b"diagnostic_probe", b"RBP ", b"CR3 ", b"RSP "):
            assert marker in output, output
        assert b"rq> " not in output
        print("Invalid opcode, fault symbol and registers verified")
