"""Diagnostic CDs must stop at the injected fault, before the shell."""
import subprocess
import sys

probes = {
    "fault-test": (b"PANIC vector=6", b"diagnostic_probe"),
    # The page fault cannot be delivered on the exhausted stack. A double
    # fault report proves that the guard page and the spare stack both work.
    "stack-test": (b"PANIC vector=8", b"Kernel stack overflow in slot 0", b"overflow_probe"),
}
probe = sys.argv[1]
with subprocess.Popen(sys.argv[2:], stdout=subprocess.PIPE) as guest:
    try:
        guest.communicate(timeout=10)
        raise RuntimeError("Guest exited instead of halting at the probe")
    except subprocess.TimeoutExpired:
        guest.kill()
        output = guest.communicate()[0]
        for marker in (*probes[probe], b"RBP ", b"CR3 ", b"RSP "):
            assert marker in output, output
        assert b"rq> " not in output, output
        print(output.decode(errors="replace"))
        print(f"{probe}: vector, symbol and registers verified")
    finally:
        guest.kill()
