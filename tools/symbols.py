"""Emit a sorted text address index. Only read-only data changes on relink."""
import json
import sys

print('.section .names,"a"')
for line in sys.stdin:
    fields = line.strip().split(maxsplit=2)
    if len(fields) == 3 and fields[1] in ("t", "T"):
        address, _, name = fields
        print(f'.quad 0x{address}, 1f')
        print('.pushsection .rodata')
        print('1: .asciz', json.dumps(name))
        print('.popsection')
print('.section .note.GNU-stack,"",@progbits')
