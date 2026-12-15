#!/usr/bin/env python3
"""Keep original MIG declarations and message numbers for the audited subset.

Each omitted routine occupies exactly one original slot via `skip;`. Preserve
preprocessor branches and all type definitions; use the original MIG compiler.
Adapt only the default-manager input disposition for the split pager.
"""
import re
import sys
from pathlib import Path

profiles = {
    'device': {'device_open', 'device_close', 'device_write_inband',
               'device_read_inband', 'device_get_status', 'device_read', 'device_write', 'device_map'},
    'mach': {'task_info', 'thread_info', 'vm_statistics', 'vm_allocate', 'vm_deallocate', 'vm_protect', 'vm_read', 'vm_write',
             'task_create', 'task_terminate', 'task_get_special_port',
             'task_set_special_port', 'thread_create', 'thread_terminate',
             'thread_get_state', 'thread_set_state', 'thread_resume',
             'thread_get_special_port', 'thread_set_special_port',
             'vm_map', 'memory_object_get_attributes', 'memory_object_set_attributes',
             'memory_object_ready', 'memory_object_data_error', 'memory_object_data_supply',
             'vm_set_default_memory_manager', 'memory_object_data_unavailable',
             'memory_object_lock_request'},
    'memory_object': {'memory_object_init', 'memory_object_terminate', 'memory_object_data_request',
                      'memory_object_data_write', 'memory_object_data_return',
                      'memory_object_lock_completed'},
    'memory_object_default': {'memory_object_create', 'memory_object_data_initialize'},
    'mach_port': {'mach_port_type', 'mach_port_allocate', 'mach_port_destroy',
                  'mach_port_deallocate', 'mach_port_get_refs', 'mach_port_mod_refs',
                  'mach_port_request_notification', 'mach_port_move_member',
                  'mach_port_insert_right', 'mach_port_extract_right'},
}
source, output = map(Path, sys.argv[1:3])
allowed = profiles[source.stem]
found = set()
pattern = re.compile(r'^((?:simple)?routine)[ \t]+(\w+)[ \t]*\(.*?\);', re.M | re.S)

def select(match):
    name = match.group(2)
    if name in allowed:
        found.add(name)
        declaration = match.group(0)
        if name == 'vm_set_default_memory_manager':
            # The supervisor holds a send right to the pager's receive port.
            # MAKE_SEND would require owning that receive right locally.
            # Both dispositions arrive at the kernel as PORT_SEND; keep the
            # original message ID, layout, reply and host_priv_t conversion.
            assert declaration.count('mach_port_make_send_t') == 1
            declaration = declaration.replace('mach_port_make_send_t',
                                              'mach_port_copy_send_t')
        return declaration
    return f'skip; /* AMD64 bring-up: {name} */'

text = pattern.sub(select, source.read_text())
assert found == allowed, (found, allowed)
assert set(re.findall(r'^(?:simple)?routine[ \t]+(\w+)', text, re.M)) == allowed
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(text)
