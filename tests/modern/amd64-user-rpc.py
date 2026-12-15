#!/usr/bin/env python3
"""Structural checks of the standalone userspace ELF, not a CPL3 test."""
import struct
import sys
from pathlib import Path
root = Path(sys.argv[1])
elf = (root / 'port_rpc.elf').read_bytes()
assert elf[:6] == b'\x7fELF\x02\x01'
etype, machine, _, entry, phoff, shoff, _, _, phentsize, phnum, shentsize, shnum, _ = struct.unpack_from('<HHIQQQIHHHHHH', elf, 16)
assert (etype, machine, entry) == (2, 62, 0x40000000)
ph = [struct.unpack_from('<IIQQQQQQ', elf, phoff+i*phentsize) for i in range(phnum)]
assert not any(p[0] in (2, 3) for p in ph), 'dynamic linking'
loads = [p for p in ph if p[0] == 1]
assert len(loads) == 2
for p, address, flags, limit, name in zip(loads, (0x40000000, 0x40008000), (5, 6), (0x40008000, 0x40009000), ('text', 'data')):
    _, prot, off, va, pa, filesz, memsz, align = p
    assert prot == flags and va == pa == address and va+memsz <= limit
    assert 0 < filesz <= memsz and align == 4096
    assert (root / f'{name}.bin').read_bytes() == elf[off:off+filesz]
assert (root / 'data.bin').read_bytes()[:16] == bytes(16), 'loader-owned capability and bridge slots must be zero'
sections = [struct.unpack_from('<IIQQQQIIQQ', elf, shoff+i*shentsize) for i in range(shnum)]
assert not any(s[1] in (4, 9) and s[2] & 2 for s in sections), 'allocated runtime relocation'
symtab = next(s for s in sections if s[1] == 2)
strings = sections[symtab[6]]
strtab = elf[strings[4]:strings[4]+strings[5]]
symbols = {}
for off in range(symtab[4], symtab[4]+symtab[5], symtab[9]):
    name, _, _, section, value, size = struct.unpack_from('<IBBHQQ', elf, off)
    name = strtab[name:strtab.index(b'\0', name)].decode()
    assert not name or section != 0, f'undefined: {name}'
    symbols[name] = value
assert symbols['rpc_device_master'] == 0x40008008
for name in ('device_rpc_check', 'device_open', 'device_close', 'device_read_inband',
             'device_write_inband', 'device_get_status', 'device_read', 'device_write', 'device_map', '_start','port_rpc_main','mach_msg','mach_msg_trap','mig_get_reply_port',
             'mach_port_type','mach_port_allocate','mach_port_mod_refs','mach_port_destroy',
             'mach_port_deallocate','mach_port_get_refs','mach_port_request_notification','task_info','thread_info',
             'libmach_rpc_check', 'mach_init', 'vm_statistics', 'mig_allocate', 'mig_deallocate',
             'mach_msg_send', 'mach_msg_receive', 'vm_allocate','vm_protect','vm_deallocate', 'vm_read', 'vm_write', 'task_get_special_port',
             'task_set_special_port', 'thread_get_special_port', 'thread_set_special_port'):
    assert 0x40000000 <= symbols[name] < 0x40008000, name
text = (root / 'text.bin').read_bytes()
assert b'\xcd\x80' in text and b'\xcd\x81' in text, 'hardware trap wrappers'
assert (root / 'libmach.a').read_bytes().startswith(b'!<arch>\n')
print('amd64 userspace ELF64 / W^X / fixed image / real libmach + MIG symbols: PASS (not runtime)')
