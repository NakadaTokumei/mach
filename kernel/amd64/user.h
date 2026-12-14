#ifndef MACH_AMD64_USER_H
#define MACH_AMD64_USER_H

/* Mach trap ABI: negative trap number in RAX, arguments in
 * RDI, RSI, RDX, R10, R8, R9, R12 (seventh word), result in RAX. */
#define AMD64_MACH_TRAP_VECTOR 0x80
/* Temporary ring-3 diagnostic gate, not a Mach syscall. */
#define AMD64_USER_PROBE_VECTOR 0x81
#define AMD64_USER_PROBE_COOKIE 0x12345678
#define AMD64_USER_PROBE_REPLY  0x76543210

/* Addresses reserved by the Phase 6.4 diagnostic program. */
#define AMD64_USER_COW_VA       0x40008000
#define AMD64_USER_ZERO_VA      0x40009000
#define AMD64_USER_COPY_VA      0x4000a000
#define AMD64_USER_COW_INITIAL  0x12345678
#define AMD64_USER_COW_RESULT   0x34567890
#define AMD64_USER_ZERO_RESULT  0x56789012

#ifndef __ASSEMBLER__
#include <machine/trap.h>
#include <mach/machine/vm_types.h>
#include <mach/kern_return.h>
#include <mach/vm_prot.h>
_Noreturn void amd64_user_enter(const struct amd64_trap_frame *frame);
void amd64_user_checks(void);
void amd64_user_rpc_checks(void);
void amd64_trap_user_probe_gate(int enabled);
void amd64_trap_mach_gate(void);
int amd64_mach_trap(struct amd64_trap_frame *frame);
void amd64_user_ast(struct amd64_trap_frame *frame);
kern_return_t amd64_user_fault_resolve(vm_offset_t address, vm_prot_t access);
/* Save PCB state and enter the original exception RPC (never returns). */
_Noreturn void amd64_user_exception(struct amd64_trap_frame *frame,
    integer_t type, integer_t code, integer_t subcode);
int amd64_user_trap_exception(struct amd64_trap_frame *frame);
int amd64_user_page_fault(struct amd64_trap_frame *frame, vm_offset_t address);
unsigned long amd64_mach_trap_call(struct amd64_trap_frame *frame);
int amd64_user_write_check(vm_offset_t address, vm_size_t size);
int copyin(vm_offset_t from, vm_offset_t to, vm_size_t size);
int copyout(vm_offset_t from, vm_offset_t to, vm_size_t size);
#endif
#endif
