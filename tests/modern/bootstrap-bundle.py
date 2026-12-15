#!/usr/bin/env python3
"""Pack four independently linked static ELF images into one Multiboot module."""
import struct
import sys
from pathlib import Path


def pack(*images):
    if len(images) != 4:
        raise ValueError('expected bootstrap, echo, pager and exception images')
    for image in images:
        if not image.startswith(b'\x7fELF\x02\x01'):
            raise ValueError('expected little-endian ELF64 image')
        if len(image) > 1024 * 1024:
            raise ValueError('boot image exceeds 1 MiB')
    return struct.pack('<8s4Q', b'MACHBT05', *map(len, images)) + b''.join(images)


if __name__ == '__main__':
    *inputs, output = map(Path, sys.argv[1:])
    output.write_bytes(pack(*(path.read_bytes() for path in inputs)))
