/* Eager x87/SSE2 and FS-base switching for the AMD64 UP kernel. */
#include <machine/user_context.h>
#include <mach/vm_param.h>
#include <stddef.h>
#include <stdint.h>

#define CR0_MP (1UL << 1)
#define CR0_EM (1UL << 2)
#define CR0_TS (1UL << 3)
#define CR0_NE (1UL << 5)
#define CR4_OSFXSR (1UL << 9)
#define CR4_OSXMMEXCPT (1UL << 10)
#define CR4_FSGSBASE (1UL << 16)
#define CR4_OSXSAVE (1UL << 18)
#define CPUID_FPU (1U << 0)
#define CPUID_FXSR (1U << 24)
#define CPUID_SSE (1U << 25)
#define CPUID_SSE2 (1U << 26)
#define MSR_FS_BASE 0xc0000100U
#define MSR_GS_BASE 0xc0000101U
#define X87_RESET_CONTROL 0x037fU
#define MXCSR_RESET 0x1f80U
#define MXCSR_FALLBACK_MASK 0xffbfU

_Static_assert(sizeof(struct amd64_float_state) == 512, "FXSAVE64 size");
_Static_assert(offsetof(struct amd64_float_state, mxcsr) == 24, "MXCSR offset");
_Static_assert(offsetof(struct amd64_float_state, st) == 32, "x87 offset");
_Static_assert(offsetof(struct amd64_float_state, xmm) == 160, "XMM offset");
_Static_assert(offsetof(struct amd64_float_state, reserved) == 416, "reserved offset");

static unsigned int mxcsr_mask = MXCSR_FALLBACK_MASK;

static struct amd64_float_state *float_state(pcb_t pcb)
{
    return (void *)(((uintptr_t)pcb->fp_storage + 15) & ~(uintptr_t)15);
}

/* Hardware leaves some bytes undefined. Never copy them to another task,
 * and never trust a caller-provided capability mask on FXRSTOR. */
static void sanitize_float_state(struct amd64_float_state *state)
{
    state->reserved0 = 0;
    state->opcode &= 0x07ff;
    state->mxcsr_mask = mxcsr_mask;
    for (unsigned int i = 0; i < 8; ++i)
        for (unsigned int j = 10; j < 16; ++j)
            state->st[i][j] = 0;
    for (unsigned int i = 0; i < sizeof(state->reserved); ++i)
        state->reserved[i] = 0;
}

#ifndef AMD64_VM_NATIVE_TEST
extern _Noreturn void amd64_vm_boot_fail(const char *message);

static natural_t read_msr(unsigned int index)
{
    unsigned int low, high;
    __asm__ volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(index));
    return ((natural_t)high << 32) | low;
}

static void write_msr(unsigned int index, natural_t value)
{
    __asm__ volatile("wrmsr" : : "c"(index), "a"((unsigned int)value),
        "d"((unsigned int)(value >> 32)) : "memory");
}

static void load_tls(natural_t base)
{
    /* Only the long-mode FS base is part of this ABI. Never let an old
     * selector or GS base survive a switch into a different task. */
    __asm__ volatile("movw %0, %%fs; movw %0, %%gs" : : "r"((unsigned short)0) : "memory");
    write_msr(MSR_FS_BASE, base);
    write_msr(MSR_GS_BASE, 0);
}
#endif

void amd64_user_context_init(void)
{
#ifndef AMD64_VM_NATIVE_TEST
    unsigned int eax, ebx, ecx, edx;
    const unsigned int required = CPUID_FPU | CPUID_FXSR | CPUID_SSE | CPUID_SSE2;
    __asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
        : "0"(1), "2"(0));
    if ((edx & required) != required)
        amd64_vm_boot_fail("CPU lacks x87/FXSAVE/SSE2");

    natural_t cr0, cr4;
    __asm__ volatile("mov %%cr0,%0; mov %%cr4,%1" : "=r"(cr0), "=r"(cr4));
    cr0 = (cr0 & ~(CR0_EM | CR0_TS)) | CR0_MP | CR0_NE;
    cr4 = (cr4 & ~(CR4_OSXSAVE | CR4_FSGSBASE)) | CR4_OSFXSR | CR4_OSXMMEXCPT;
    __asm__ volatile("mov %0,%%cr0; mov %1,%%cr4" : : "r"(cr0), "r"(cr4) : "memory");

    struct amd64_float_state initial __attribute__((aligned(16))) = {0};
    __asm__ volatile("fninit; fxsave64 %0" : "+m"(initial));
    if (initial.mxcsr_mask)
        mxcsr_mask = initial.mxcsr_mask & 0xffffU;
    /* FNINIT alone does not clear the physical data registers. */
    initial = (struct amd64_float_state){ .control = X87_RESET_CONTROL,
        .mxcsr = MXCSR_RESET, .mxcsr_mask = mxcsr_mask };
    __asm__ volatile("fxrstor64 %0" : : "m"(initial) : "memory");
    load_tls(0);
#endif
}

void amd64_user_context_reset(pcb_t pcb)
{
    *float_state(pcb) = (struct amd64_float_state){ .control = X87_RESET_CONTROL,
        .mxcsr = MXCSR_RESET, .mxcsr_mask = mxcsr_mask };
    pcb->fs_base = 0;
}

void amd64_user_context_save(pcb_t pcb)
{
#ifndef AMD64_VM_NATIVE_TEST
    struct amd64_float_state *state = float_state(pcb);
    __asm__ volatile("fxsave64 %0" : "+m"(*state));
    sanitize_float_state(state);
    amd64_user_tls_save(pcb);
#else
    (void)pcb; /* Never modify the Linux host's FP state or TLS. */
#endif
}

void amd64_user_context_restore(pcb_t pcb)
{
#ifndef AMD64_VM_NATIVE_TEST
    __asm__ volatile("fxrstor64 %0" : : "m"(*float_state(pcb)) : "memory");
    amd64_user_tls_restore(pcb);
#else
    (void)pcb;
#endif
}

/* Used for the current-thread TLS flavor with interrupts masked. These
 * helpers intentionally leave the Linux native model's host TLS alone. */
void amd64_user_tls_save(pcb_t pcb)
{
#ifndef AMD64_VM_NATIVE_TEST
    pcb->fs_base = read_msr(MSR_FS_BASE);
#else
    (void)pcb;
#endif
}

void amd64_user_tls_restore(pcb_t pcb)
{
#ifndef AMD64_VM_NATIVE_TEST
    load_tls(pcb->fs_base);
#else
    (void)pcb;
#endif
}

/* MI thread_get/set_state holds a non-current thread stopped. The PCB is
 * therefore authoritative, including when a user continuation was discarded. */
kern_return_t amd64_user_context_set(pcb_t pcb, int flavor,
    thread_state_t state, natural_t count)
{
    switch (flavor) {
    case AMD64_FLOAT_STATE: {
        const struct amd64_float_state *input = (const void *)state;
        if (count != AMD64_FLOAT_STATE_COUNT || (input->mxcsr & ~mxcsr_mask))
            return KERN_INVALID_ARGUMENT;
        *float_state(pcb) = *input;
        sanitize_float_state(float_state(pcb));
        return KERN_SUCCESS;
    }
    case AMD64_TLS_STATE: {
        const struct amd64_tls_state *input = (const void *)state;
        if (count != AMD64_TLS_STATE_COUNT ||
            (input->fs_base && (input->fs_base < VM_MIN_ADDRESS ||
                input->fs_base >= VM_MAX_ADDRESS)))
            return KERN_INVALID_ARGUMENT;
        pcb->fs_base = input->fs_base;
        return KERN_SUCCESS;
    }
    default:
        return KERN_INVALID_ARGUMENT;
    }
}

kern_return_t amd64_user_context_get(pcb_t pcb, int flavor,
    thread_state_t state, natural_t *count)
{
    switch (flavor) {
    case AMD64_FLOAT_STATE:
        if (*count < AMD64_FLOAT_STATE_COUNT)
            return KERN_INVALID_ARGUMENT;
        *(struct amd64_float_state *)(void *)state = *float_state(pcb);
        *count = AMD64_FLOAT_STATE_COUNT;
        return KERN_SUCCESS;
    case AMD64_TLS_STATE:
        if (*count < AMD64_TLS_STATE_COUNT)
            return KERN_INVALID_ARGUMENT;
        *(struct amd64_tls_state *)(void *)state = (struct amd64_tls_state){pcb->fs_base};
        *count = AMD64_TLS_STATE_COUNT;
        return KERN_SUCCESS;
    default:
        return KERN_INVALID_ARGUMENT;
    }
}
