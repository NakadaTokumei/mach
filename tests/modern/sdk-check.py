#!/usr/bin/env python3
"""Structural verification of a relocatable target SDK and standalone ELF."""
import struct
import sys
from pathlib import Path

sdk, binary = map(Path, sys.argv[1:])
headers = list((sdk / 'include').rglob('*.h'))
assert headers and all(p.is_file() and not p.is_symlink() for p in headers)
for private in ('kern', 'ipc', 'vm', 'sys'):
    assert not (sdk / 'include' / private).exists(), private
assert (sdk / 'lib/libmach.a').read_bytes().startswith(b'!<arch>\n')
assert not (sdk / 'lib/libmach.a').is_symlink()
elf = binary.read_bytes()
assert elf[:6] == b'\x7fELF\x02\x01'
kind, machine = struct.unpack_from('<HH', elf, 16)
assert (kind, machine) == (2, 62)
phoff = struct.unpack_from('<Q', elf, 32)[0]
phsize, phnum = struct.unpack_from('<HH', elf, 54)
assert not any(struct.unpack_from('<I', elf, phoff + i * phsize)[0] in (2, 3)
               for i in range(phnum))
print(f'Mach SDK: {len(headers)} public headers / static AMD64 client / no source-tree includes PASS (link only)')
