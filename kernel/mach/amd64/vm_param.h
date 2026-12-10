#ifndef _MACH_AMD64_VM_PARAM_H_
#define _MACH_AMD64_VM_PARAM_H_

/* Bring-up layout: reserve the low and high 1 GiB bootstrap aliases. */
#define BYTE_SIZE 8
#define AMD64_PGSHIFT 12
#define AMD64_PGBYTES (1UL << AMD64_PGSHIFT)
#define amd64_btop(x) ((vm_offset_t)(x) >> AMD64_PGSHIFT)
#define amd64_ptob(x) ((vm_offset_t)(x) << AMD64_PGSHIFT)
#define amd64_round_page(x) (((vm_offset_t)(x) + AMD64_PGBYTES - 1) & ~(AMD64_PGBYTES - 1))
#define amd64_trunc_page(x) ((vm_offset_t)(x) & ~(AMD64_PGBYTES - 1))
#define VM_MIN_ADDRESS ((vm_offset_t)0x40000000UL)
#define VM_MAX_ADDRESS ((vm_offset_t)0x0000800000000000UL)
#ifdef AMD64_VM_NATIVE_TEST
#define VM_MIN_KERNEL_ADDRESS ((vm_offset_t)0x0000400000000000UL)
#define VM_MAX_KERNEL_ADDRESS ((vm_offset_t)0x0000408000000000UL)
#else
#define VM_MIN_KERNEL_ADDRESS ((vm_offset_t)0xffff800000000000UL)
#define VM_MAX_KERNEL_ADDRESS ((vm_offset_t)0xffff808000000000UL)
#endif
#define KERNEL_STACK_SIZE (4 * AMD64_PGBYTES)
#define INTSTACK_SIZE (4 * AMD64_PGBYTES)
#endif
