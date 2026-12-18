"""Wrap a one-page user image with its format identifier, length and CRC."""
from pathlib import Path
import struct
import sys
import zlib

payload = Path(sys.argv[1]).read_bytes()
if not 1 <= len(payload) <= 4096:
    raise SystemExit("user program must fit in one nonempty page")
header = struct.pack("<4sII", b"RQU1", len(payload), zlib.crc32(payload))
Path(sys.argv[2]).write_bytes(header + payload)
