#!/usr/bin/env python3
"""Structural checks of the boot ELFs and the embedded application, not runtime."""
import struct
import sys
from pathlib import Path


def check_image(path, base, data_base, data_limit, required, forbidden=(), tls=False, tls_align=64, embedded=None, optional_weak=()):
    elf = path.read_bytes()
    assert elf[:6] == b'\x7fELF\x02\x01', path
    (kind, machine, _, entry, phoff, shoff, _, _, phsize, phnum,
     shsize, shnum, _) = struct.unpack_from('<HHIQQQIHHHHHH', elf, 16)
    assert (kind, machine, entry) == (2, 62, base), path
    ph = [struct.unpack_from('<IIQQQQQQ', elf, phoff + i * phsize)
          for i in range(phnum)]
    loads = [p for p in ph if p[0] == 1]
    assert len(loads) == 2 and not any(p[0] in (2, 3) for p in ph)
    tls_headers = [p for p in ph if p[0] == 7]
    assert len(tls_headers) == int(tls), path
    if tls:
        _, flags, off, va, _, filesz, memsz, align = tls_headers[0]
        assert flags == 4 and 0 < filesz < memsz and align >= tls_align and va % align == 0 and off % align == 0, path
    for p, flags, start, limit in zip(loads, (5, 6), (base, data_base),
                                     (data_base, data_limit)):
        _, prot, off, va, pa, filesz, memsz, align = p
        assert prot == flags and va == pa == start and start + memsz <= limit, path
        assert 0 < filesz <= memsz and off + filesz <= len(elf) and align == 4096, path
    sections = [struct.unpack_from('<IIQQQQIIQQ', elf, shoff + i * shsize)
                for i in range(shnum)]
    assert not any(s[1] in (4, 9) and s[2] & 2 for s in sections), path
    symtab = next(s for s in sections if s[1] == 2)
    strings = sections[symtab[6]]
    strtab = elf[strings[4]:strings[4] + strings[5]]
    symbols = {}
    for off in range(symtab[4], symtab[4] + symtab[5], symtab[9]):
        name, info, _, section, value, _ = struct.unpack_from('<IBBHQQ', elf, off)
        name = strtab[name:strtab.index(b'\0', name)].decode()
        assert not name or section != 0 or (name in optional_weak and info >> 4 == 2 and value == 0), (path, name)
        symbols[name] = value
    for name in ('_start', 'mach_msg_trap', *required):
        assert base <= symbols[name] < data_base, (path, name)
    for name in forbidden:
        assert name not in symbols, (path, name)
    text = elf[loads[0][2]:loads[0][2] + loads[0][5]]
    if embedded is not None:
        start, end = symbols['loader_probe_start'] - base, symbols['loader_probe_end'] - base
        assert 0 <= start < end <= len(text) and text[start:end] == embedded
    assert b'\xcd\x80' in text and b'\xcd\x81' not in text, path
    return elf


def main(bootstrap_path):
    directory = bootstrap_path.parent
    bootstrap = check_image(bootstrap_path, 0x40000000, 0x40010000, 0x40011000,
        ('device_rpc_check', 'device_open', 'device_close', 'device_read_inband',
         'device_write_inband', 'device_get_status', 'device_read', 'device_write',
         'device_map', 'ata_rpc_check', 'bootstrap_main', 'task_create', 'task_terminate',
         'thread_create', 'thread_set_state', 'thread_resume', 'task_get_special_port',
         'exception_rpc_check', 'exception_probe_start', 'exception_probe_load',
         'exception_probe_break', 'pager_rpc_check', 'pager_child_main',
         'memory_object_server', 'memory_object_init', 'memory_object_data_request',
         'memory_object_terminate', 'bootstrap_namespace_init',
         'bootstrap_namespace_dispatch', 'bootstrap_register', 'bootstrap_server',
         'service_registry_server', 'namespace_rpc_check', 'default_pager_launch',
         'service_startup_prepare', 'bootstrap_launch_state', 'mach_port_move_member',
         'memory_object_data_return', 'memory_object_lock_completed',
         'vm_set_default_memory_manager', 'memory_object_lock_request',
         'memory_object_ready', 'memory_object_get_attributes', 'memory_object_data_supply',
         'vm_map', 'abi_rpc_check', 'abi_worker_start', 'abi_seed_state', 'abi_check_state', 'abi_math_check',
         'mach_elf_launch', 'loader_rpc_check', 'vm_write'),
        ('port_rpc_main', 'exc_server', 'catch_exception_raise', 'memory_object_default_server',
         'memory_object_create', 'default_pager_check', 'default_pager_serve'),
        embedded=(directory / 'loader_probe.stripped.elf').read_bytes())
    print('amd64 bootstrap ELF64 / W^X / original MIG / no diagnostic trap: PASS (not runtime)')
    server = check_image(directory / 'boot_server.elf', 0x41000000, 0x41005000, 0x41006000,
        ('main', 'mach_crt_start', 'mach_tls_init', 'bootstrap_privileged_ports', 'service_lookup', 'mach_msg_server', 'cthread_fork', 'cthread_join',
         'cthread_yield', 'condition_wait', 'mach_mig_enable_threaded',
         'standalone_check', 'malloc', 'calloc', 'realloc', 'free', 'snprintf', 'setjmp', 'longjmp', 'atexit', '_run_atexits', 'get_privileged_ports'), ('bootstrap_main',), tls=True)
    pager = check_image(directory / 'default_pager.elf', 0x42000000, 0x42010000, 0x42011000,
        ('service_main', 'service_startup_report', 'memory_object_default_server',
         'memory_object_server', 'memory_object_create', 'memory_object_data_write',
         'memory_object_data_request', 'memory_object_terminate', 'memory_object_data_supply',
         'memory_object_data_unavailable'),
        ('bootstrap_main', 'bootstrap_namespace_dispatch', 'vm_set_default_memory_manager',
         'bootstrap_privileged_ports', 'exc_server'))
    exception = check_image(directory / 'exception_server.elf', 0x43000000, 0x43010000, 0x43011000,
        ('service_main', 'service_startup_report', 'exc_server', 'catch_exception_raise',
         'thread_get_state', 'thread_set_state'),
        ('bootstrap_main', 'bootstrap_namespace_dispatch', 'bootstrap_privileged_ports',
         'memory_object_default_server', 'memory_object_server'))
    check_image(directory / 'loader_probe.elf', 0x40000000, 0x40002000, 0x40004000,
        ('main', 'mach_crt_start', 'mach_tls_init', 'vm_statistics'), tls=True, tls_align=8, optional_weak=('_run_atexits',))
    print('amd64 fifth ELF / CRT-TLS / byte-exact embedded application: PASS (not runtime)')
    images = (bootstrap, server, pager, exception)
    bundle = (directory / 'bootstrap.bundle').read_bytes()
    magic, *lengths = struct.unpack_from('<8s4Q', bundle)
    assert magic == b'MACHBT05' and tuple(lengths) == tuple(map(len, images))
    assert bundle[40:] == b''.join(images)
    print('amd64 bootstrap bundle / independent ELF / original privilege and lookup MIG symbols: PASS (not runtime)')
    print('amd64 separate default pager / exception ELF / isolated dispatch / W^X: PASS (not runtime)')


if __name__ == '__main__':
    main(Path(sys.argv[1]))
