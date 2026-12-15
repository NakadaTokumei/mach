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
ph = [struct.unpack_from('<IIQQQQQQ', elf, phoff + i * phsize) for i in range(phnum)]
assert len([p for p in ph if p[0] == 1]) == 2
assert not any(p[0] == 1 and p[1] & 3 == 3 for p in ph)
tls = [p for p in ph if p[0] == 7]
assert len(tls) == 1 and 0 < tls[0][5] < tls[0][6]
for path in ('lib/crt0.o', 'lib/libcrt.a', 'lib/libthreads.a', 'lib/mach-static.ld', 'include/cthreads.h', 'lib/libmach_sa.a', 'include/mach_sa.h', 'include/setjmp.h', 'lib/libloader.a', 'include/mach_loader.h'):
    assert (sdk / path).is_file() and not (sdk / path).is_symlink()
print(f'Mach SDK: {len(headers)} public headers / static AMD64 CRT/TLS client / no source-tree includes PASS (link only)')
