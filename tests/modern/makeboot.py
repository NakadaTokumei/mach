#!/usr/bin/env python3
"""Exercise the original makeboot with deterministic i386 a.out fixtures."""
import pathlib
import struct
import subprocess
import sys
import tempfile


def fixture(path, text, data, entry):
    header = struct.pack('<8I', 0o410, len(text), len(data), 16, 0, entry, 0, 0)
    path.write_bytes(header + text + data + struct.pack('<I', 4))
    path.chmod(0o755)


with tempfile.TemporaryDirectory() as tmp:
    tmp = pathlib.Path(tmp)
    kernel, bootstrap, image = (tmp / n for n in ('kernel', 'bootstrap', 'mach.boot'))
    kt, kd = b'K' * 64, b'D' * 16
    bt, bd = b'B' * 40, b'E' * 16
    fixture(kernel, kt, kd, 0xc0100000)
    fixture(bootstrap, bt, bd, 0x10000)
    subprocess.run([sys.argv[1], '-o', str(image), str(kernel), str(bootstrap)], check=True)
    blob = image.read_bytes()
    magic, size, _, _, _, entry, _, _ = struct.unpack_from('<8I', blob)
    assert (magic, size, entry) == (0o407, len(blob) - 32, 0xc0100000)
    assert blob[32:32 + len(kt + kd)] == kt + kd
    off = 32 + len(kt + kd)
    magic, syms, boot_size, loader_size = struct.unpack_from('<4I', blob, off)
    assert (magic, syms, boot_size, loader_size) == (0x15beef15, 8, len(bt + bd) + 8, 44)
    start = off + 16 + syms
    assert blob[start:start + len(bt + bd)] == bt + bd
    assert len(blob) == start + boot_size + loader_size
    print('makeboot: i386 a.out header, payload, boot_info and loader_info PASS')
