#!/usr/bin/env python3
"""Structural check of the persistent bootstrap executable, not runtime."""
import struct
import sys
from pathlib import Path

elf = Path(sys.argv[1]).read_bytes()
assert elf[:6] == b'\x7fELF\x02\x01'
etype, machine, _, entry, phoff, shoff, _, _, phsize, phnum, shsize, shnum, _ = struct.unpack_from('<HHIQQQIHHHHHH', elf, 16)
assert (etype, machine, entry) == (2, 62, 0x40000000)
ph = [struct.unpack_from('<IIQQQQQQ', elf, phoff + i * phsize) for i in range(phnum)]
loads = [p for p in ph if p[0] == 1]
assert len(loads) == 2 and not any(p[0] in (2, 3, 7) for p in ph)
for p, flags, base, limit in zip(loads, (5, 6), (0x40000000, 0x40007000), (0x40007000, 0x40008000)):
    _, prot, off, va, pa, filesz, memsz, align = p
    assert prot == flags and va == pa == base and base + memsz <= limit
    assert 0 < filesz <= memsz and off + filesz <= len(elf) and align == 4096
sections = [struct.unpack_from('<IIQQQQIIQQ', elf, shoff + i * shsize) for i in range(shnum)]
assert not any(s[1] in (4, 9) and s[2] & 2 for s in sections)
symtab = next(s for s in sections if s[1] == 2)
strings = sections[symtab[6]]
strtab = elf[strings[4]:strings[4] + strings[5]]
symbols = {}
for off in range(symtab[4], symtab[4] + symtab[5], symtab[9]):
    name, _, _, section, value, size = struct.unpack_from('<IBBHQQ', elf, off)
    name = strtab[name:strtab.index(b'\0', name)].decode()
    assert not name or section != 0, name
    symbols[name] = value
for name in ('device_rpc_check', 'device_open', 'device_close', 'device_read_inband',
             'device_write_inband', 'device_get_status', 'device_read', 'device_write', 'device_map', 'ata_rpc_check', '_start', 'bootstrap_main', 'mach_msg_trap', 'task_create', 'task_terminate',
             'thread_create', 'thread_set_state', 'thread_resume', 'task_get_special_port',
             'exception_rpc_check', 'exc_server', 'catch_exception_raise',
             'exception_probe_start', 'exception_probe_load', 'exception_probe_break',
             'pager_rpc_check', 'pager_child_main', 'memory_object_server',
             'memory_object_init', 'memory_object_data_request', 'memory_object_terminate',
             'default_pager_start', 'default_pager_check', 'default_pager_serve', 'mach_port_move_member', 'memory_object_default_server', 'memory_object_create',
             'memory_object_data_write', 'memory_object_data_return', 'memory_object_lock_completed',
             'vm_set_default_memory_manager', 'memory_object_lock_request',
             'memory_object_ready', 'memory_object_get_attributes', 'memory_object_data_supply', 'vm_map'):
    assert 0x40000000 <= symbols[name] < 0x40007000, name
assert 'port_rpc_main' not in symbols
text = elf[loads[0][2]:loads[0][2]+loads[0][5]]
assert b'\xcd\x80' in text
# No dependency on the diagnostic completion gate.
assert b'\xcd\x81' not in text
print('amd64 bootstrap ELF64 / W^X / original MIG / no diagnostic trap: PASS (not runtime)')
