/* Pure descriptor and cooperative context tests: native Linux and boot probe. */
#include <machine/context.h>
#include <machine/cpu.h>
#include <machine/descriptor.h>

#define TEST_STACK_SIZE 16384
#define SWITCH_COUNT 128

static struct amd64_context main_ctx, worker_ctx;
static uint8_t worker_stack[TEST_STACK_SIZE] __attribute__((aligned(16)));
static unsigned int progress;
static int worker_ok;

extern int amd64_test_switch(struct amd64_context *old,
                             const struct amd64_context *next);

static void worker(void *arg)
{
    uintptr_t local = (uintptr_t)&arg;

    worker_ok = arg == &progress && local >= (uintptr_t)worker_stack &&
                local < (uintptr_t)(worker_stack + sizeof(worker_stack));
    for (unsigned int i = 0; i < SWITCH_COUNT; ++i) {
        ++progress;
        if (!amd64_test_switch(&worker_ctx, &main_ctx))
            worker_ok = 0;
    }
}

static void worker_finish(void)
{
    ++progress;
    amd64_context_switch(&worker_ctx, &main_ctx);
    __builtin_trap();
}

static int context_test(void)
{
    progress = 0;
    worker_ok = 0;
    if (amd64_context_init(&worker_ctx, worker_stack, 8, worker, &progress,
                           worker_finish))
        return 0;
    if (!amd64_context_init(&worker_ctx, worker_stack, sizeof(worker_stack),
                            worker, &progress, worker_finish))
        return 0;

    for (unsigned int i = 1; i <= SWITCH_COUNT + 1; ++i) {
        if (!amd64_test_switch(&main_ctx, &worker_ctx) || progress != i ||
            !worker_ok)
            return 0;
    }
    return 1;
}

static int descriptor_test(void)
{
    struct amd64_idt_gate gate;
    struct amd64_tss tss = {0};
    uint64_t gdt[AMD64_GDT_COUNT];
    uint64_t base, entry = 0xffff8123456789abUL;

    amd64_gdt_build(gdt, &tss);
    base = ((gdt[5] >> 16) & 0xffffffUL) |
           ((gdt[5] >> 56) << 24) | (gdt[6] << 32);
    if (base != (uintptr_t)&tss || (gdt[5] & 0xffff) != sizeof(tss) - 1 ||
        ((gdt[5] >> 40) & 0xff) != 0x89 || gdt[0] != 0 ||
        ((gdt[1] >> 40) & 0xff) != 0x9a ||
        ((gdt[4] >> 40) & 0xff) != 0xfa)
        return 0;

    amd64_idt_gate_init(&gate, entry, AMD64_IST_DF, 3);
    return gate.offset_low == (uint16_t)entry &&
           gate.offset_middle == (uint16_t)(entry >> 16) &&
           gate.offset_high == (uint32_t)(entry >> 32) &&
           gate.selector == AMD64_KERNEL_CS && gate.ist == AMD64_IST_DF &&
           gate.attributes == 0xee && gate.reserved == 0;
}

int amd64_machine_test(void)
{
    return descriptor_test() && context_test();
}
