#include <machine/cpu.h>
#include <machine/trap.h>

extern void amd64_test_traps(void);
extern const char amd64_test_bp_resume[], amd64_test_ud_fault[];
extern const char amd64_test_ud_resume[], amd64_test_gp_fault[];
extern const char amd64_test_gp_resume[];
static unsigned int stage;

static int test_handler(struct amd64_trap_frame *frame)
{
    if (frame->cs != AMD64_KERNEL_CS)
        return 0;

    switch (frame->vector) {
    case AMD64_TRAP_BP:
        if (stage != 0 || frame->error || frame->rax != 0x12345678 ||
            frame->rip != (uintptr_t)amd64_test_bp_resume)
            return 0;
        break;
    case AMD64_TRAP_UD:
        if (stage != 1 || frame->error ||
            frame->rip != (uintptr_t)amd64_test_ud_fault)
            return 0;
        frame->rip = (uintptr_t)amd64_test_ud_resume;
        break;
    case AMD64_TRAP_GP:
        if (stage != 2 || frame->error != 0x100 ||
            frame->rip != (uintptr_t)amd64_test_gp_fault)
            return 0;
        frame->rip = (uintptr_t)amd64_test_gp_resume;
        break;
    default:
        return 0;
    }
    ++stage;
    return 1;
}

int amd64_trap_test(void)
{
    stage = 0;
    amd64_trap_set_handler(AMD64_TRAP_BP, test_handler);
    amd64_trap_set_handler(AMD64_TRAP_UD, test_handler);
    amd64_trap_set_handler(AMD64_TRAP_GP, test_handler);
    amd64_test_traps();
    amd64_trap_set_handler(AMD64_TRAP_BP, 0);
    amd64_trap_set_handler(AMD64_TRAP_UD, 0);
    amd64_trap_set_handler(AMD64_TRAP_GP, 0);
    return stage == 3;
}
