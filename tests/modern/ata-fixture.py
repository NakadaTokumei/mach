#!/usr/bin/env python3
"""Generate a disposable 1 MiB ATA disk with a known first-sector pattern."""
import sys
from pathlib import Path

path = Path(sys.argv[1])
path.write_bytes(bytes((i ^ 0xa5) & 0xff for i in range(512)) + bytes(1024 * 1024 - 512))
