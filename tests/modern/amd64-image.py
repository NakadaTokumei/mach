#!/usr/bin/env python3
"""Verify flat Multiboot address fields against ELF64 PT_LOAD segments."""
import struct
import sys
from pathlib import Path
elf, flat = (Path(p).read_bytes() for p in sys.argv[1:3])
assert elf[:6] == b'\x7fELF\x02\x01'
_, machine, _, entry, phoff, _, _, _, phentsize, phnum, *_ = struct.unpack_from('<HHIQQQIHHHHHH', elf, 16)
assert machine == 62
segments = [struct.unpack_from('<IIQQQQQQ', elf, phoff + i*phentsize) for i in range(phnum)]
loads = [p for p in segments if p[0] == 1]
assert loads and all(p[3] == p[4] for p in loads)
assert all((p[1] & 3) != 3 for p in loads), 'ELF PT_LOAD W^X'
start = min(p[4] for p in loads)
end = max(p[4] + p[5] for p in loads if p[5])
bss = max(p[4] + p[6] for p in loads)
magic = struct.pack('<I', 0x1badb002)
positions = [i for i in range(0, min(8192,len(flat))-31, 4) if flat[i:i+4] == magic]
assert len(positions) == 1
pos = positions[0]
m, flags, checksum, header_addr, load_addr, load_end, bss_end, boot_entry = struct.unpack_from('<8I', flat, pos)
assert (m + flags + checksum) & 0xffffffff == 0
assert flags == 0x10003
assert (header_addr, load_addr, load_end, bss_end, boot_entry) == (start+pos, start, end, bss, entry)
assert len(flat) == end-start and bss <= 0x40000000
assert any(p[1] & 1 and p[4] <= entry < p[4] + p[5] for p in loads)
for _, _, off, _, phys, filesz, memsz, _ in loads:
    assert filesz <= memsz
    if filesz:
        assert flat[phys-start:phys-start+filesz] == elf[off:off+filesz]
kind = 'VM bootstrap' if '--vm-bootstrap' in sys.argv else 'probe'
print(f'amd64 {kind}: ELF64 / Multiboot-v1 flat image / PT_LOAD identity PASS')

# Verify the linked vector table and the actual stub encodings. This is a
# structural check only; the IRETQ and descriptor-load tests require QEMU.
shoff = struct.unpack_from('<Q', elf, 40)[0]
shentsize, shnum = struct.unpack_from('<HH', elf, 58)
sections = [struct.unpack_from('<IIQQQQIIQQ', elf, shoff+i*shentsize)
            for i in range(shnum)]
symtab = next(s for s in sections if s[1] == 2)
strings = sections[symtab[6]]
strtab = elf[strings[4]:strings[4]+strings[5]]
symbols = {}
for pos in range(symtab[4], symtab[4]+symtab[5], symtab[9]):
    name, _, _, _, value, size = struct.unpack_from('<IBBHQQ', elf, pos)
    end_name = strtab.index(b'\0', name)
    symbols[strtab[name:end_name].decode()] = (value, size)

def image_bytes(address, size):
    offset = address - start
    assert 0 <= offset <= len(flat)-size
    return flat[offset:offset+size]

def push_immediate(code, offset):
    if code[offset] == 0x6a:
        return struct.unpack_from('<b', code, offset+1)[0], offset+2
    assert code[offset] == 0x68
    return struct.unpack_from('<i', code, offset+1)[0], offset+5

table, size = symbols['amd64_vector_table']
assert size == 256*8
entries = struct.unpack('<256Q', image_bytes(table, size))
assert len(set(entries)) == 256
error_vectors = {8, 10, 11, 12, 13, 14, 17, 21, 29, 30}
common, _ = symbols['amd64_trap_common']
for vector, address in enumerate(entries):
    sym_address, sym_size = symbols[f'amd64_vector_{vector}']
    assert address == sym_address
    code = image_bytes(address, sym_size)
    offset = 0
    if vector not in error_vectors:
        error, offset = push_immediate(code, offset)
        assert error == 0
    actual, offset = push_immediate(code, offset)
    assert actual == vector
    if code[offset] == 0xeb:
        relative = struct.unpack_from('<b', code, offset+1)[0]
        next_address = address + offset + 2
    else:
        assert code[offset] == 0xe9
        relative = struct.unpack_from('<i', code, offset+1)[0]
        next_address = address + offset + 5
    assert next_address + relative == common
print('amd64 IDT vector table / normalized error-code stubs: 256 entries PASS')
if '--vm-bootstrap' in sys.argv:
    for name in ('amd64_vm_boot_main', 'vm_mem_bootstrap', 'vm_page_bootstrap',
                 'zone_bootstrap', 'vm_object_bootstrap', 'vm_map_init', 'kmem_init',
                 'pmap_init', 'zone_init', 'kalloc_init', 'vm_fault_init',
                 'vm_page_module_init', 'memory_manager_default_init',
                 'kmem_alloc_wired', 'kmem_free', 'kalloc', 'kfree'):
        assert symbols[name][1] > 0, name
    assert 'amd64_probe_main' not in symbols
    print('amd64 original VM bootstrap symbols: PASS (not runtime)')

if '--ipc-bootstrap' in sys.argv:
    for name in ('amd64_ipc_boot_checks', 'ipc_bootstrap', 'vm_mem_init',
                 'ipc_init', 'ipc_host_init', 'pset_sys_bootstrap', 'ipc_space_create',
                 'ipc_port_alloc', 'ipc_port_make_send', 'ipc_port_make_sonce',
                 'ipc_mqueue_send', 'ipc_mqueue_receive', 'ipc_kmsg_destroy',
                 'ipc_kobject_server', 'ipc_kmsg_copyout_dest', 'mach_msg_send_from_kernel',
                 'mach_port_type', 'mach_port_get_refs', 'ipc_pset_alloc'):
        assert symbols[name][1] > 0, name
    if '--port-mig' in sys.argv:
        assert symbols['mach_port_server_routine'][1] > 0
    print('amd64 original IPC bootstrap symbols: PASS (not runtime)')

if '--scheduler' in sys.argv:
    for name in ('sched_init', 'task_init', 'thread_init', 'thread_create',
                 'kernel_thread', 'thread_block', 'thread_wakeup_prim',
                 'thread_select', 'thread_dispatch', 'thread_go', 'stack_alloc',
                 'stack_detach', 'switch_context', 'amd64_context_switch',
                 'amd64_context_restart', 'amd64_sched_boot_checks'):
        assert symbols[name][1] > 0, name
    print('amd64 original scheduler bootstrap symbols: PASS (not runtime)')

if '--scheduler-services' in sys.argv:
    for name in ('amd64_sched_service_checks', 'idle_thread', 'idle_thread_continue',
                 'reaper_thread', 'reaper_thread_continue', 'swapin_thread',
                 'thread_swapin', 'thread_doswapin', 'sched_thread',
                 'compute_mach_factor', 'thread_terminate', 'thread_halt_self',
                 'thread_deallocate', 'machine_idle'):
        assert symbols[name][1] > 0, name
    print('amd64 original scheduler service symbols: PASS (not runtime)')

if '--hardware-clock' in sys.argv:
    for name in ('amd64_clock_checks', 'amd64_irq_start', 'amd64_irq_idle',
                 'clock_interrupt', 'softclock', 'thread_quantum_update',
                 'thread_set_timeout', 'set_timeout', 'reset_timeout',
                 'timeout', 'untimeout', 'recompute_priorities'):
        assert symbols[name][1] > 0, name
    print('amd64 original clock / timeout symbols: PASS (not runtime)')

if '--preemption' in sys.argv:
    for name in ('amd64_preempt_checks', 'amd64_preempt_irq_return',
                 'amd64_preempt_enter', 'amd64_preempt_leave', 'switch_context'):
        assert symbols[name][1] > 0, name
    print('amd64 IRQ-return preemption symbols: PASS (not runtime)')

if '--task-vm' in sys.argv:
    for name in ('amd64_task_vm_checks', 'task_create', 'task_terminate',
                 'task_deallocate', 'vm_allocate', 'vm_deallocate', 'vm_fault',
                 'pmap_activate', 'amd64_mach_pmap_current', 'amd64_pmap_activate'):
        assert symbols[name][1] > 0, name
    print('amd64 task address-space symbols: PASS (not runtime)')

if '--user-entry' in sys.argv:
    for name in ('amd64_user_checks', 'amd64_user_enter', 'thread_bootstrap_return',
                 'thread_setstatus', 'thread_getstatus', 'thread_set_state',
                 'thread_get_state', 'amd64_trap_user_probe_gate'):
        assert symbols[name][1] > 0, name
    probe_start, _ = symbols['amd64_user_probe_start']
    probe_end, _ = symbols['amd64_user_probe_end']
    assert 0 < probe_end - probe_start <= 4096
    print('amd64 user entry / register state / probe symbols: PASS (not runtime)')
    for name in ('amd64_user_context_init', 'amd64_user_context_reset',
                 'amd64_user_context_save', 'amd64_user_context_restore',
                 'amd64_user_context_get', 'amd64_user_context_set',
                 'amd64_user_tls_save', 'amd64_user_tls_restore'):
        assert symbols[name][1] > 0, name
    print('amd64 x87 / SSE2 / FS TLS context symbols: PASS (not runtime)')

if '--user-traps' in sys.argv:
    for name in ('amd64_trap_mach_gate', 'amd64_mach_trap', 'amd64_mach_trap_call',
                 'amd64_user_ast', 'mach_trap_table', 'mach_msg_trap', 'copyin', 'copyout',
                 'thread_syscall_return', 'thread_exception_return'):
        assert symbols[name][1] > 0, name
    print('amd64 Mach trap / user copy / AST symbols: PASS (not runtime)')

if '--user-faults' in sys.argv:
    for name in ('amd64_user_page_fault', 'amd64_user_fault_resolve', 'vm_map_fork', 'vm_fault',
                 'amd64_user_exception', 'amd64_user_trap_exception', 'exception',
                 'exception_try_task', 'exception_raise', 'exception_raise_continue',
                 'exception_raise_continue_slow'):
        assert symbols[name][1] > 0, name
    print('amd64 user fault / VM fork / original exception delivery symbols: PASS (not runtime)')

if '--user-rpc' in sys.argv:
    for name in ('amd64_user_rpc_checks', 'mach_server_routine', 'mach_port_server_routine'):
        assert symbols[name][1] > 0, name
    for name in ('amd64_elf_validate', 'amd64_elf_load', 'amd64_physmem_boot_module'):
        assert symbols[name][1] > 0, name
    assert not any(name in symbols for name in ('amd64_rpc_text', 'amd64_rpc_data', 'amd64_rpc_elf'))
    print('amd64 external ELF loader / boot module / MIG server symbols: PASS (not runtime)')

if '--user-rpc' in sys.argv:
    for name in ('vm_map', 'vm_object_enter', 'vm_object_lookup',
                 'memory_object_init', 'memory_object_ready',
                 'memory_object_get_attributes', 'memory_object_data_request',
                 'memory_object_data_supply', 'memory_object_data_error',
                 'memory_object_terminate'):
        assert symbols[name][1] > 0, name
    print('amd64 original external memory object / MIG / page-in symbols: PASS (not runtime)')
    for name in ('device_service_create', 'master_device_port', 'dev_port_lookup',
                 'device_lookup', 'device_server_routine', 'ds_device_open',
                 'ds_device_close', 'ds_device_read_inband', 'ds_device_write_inband',
                 'ds_device_get_status', 'ds_device_read', 'ds_device_write',
                 'ds_device_map', 'device_pager_setup', 'device_pager_reference',
                 'device_pager_no_senders', 'vm_object_page_map',
                 'io_done_thread', 'iodone', 'ata_read'):
        assert name in symbols, name
    print('amd64 original device service / MIG / OOL / completion / resident pager / ATA symbols: PASS (not runtime)')
