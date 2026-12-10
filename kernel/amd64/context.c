#include <machine/context.h>

#define CHECK_OFFSET(member, offset) \
    _Static_assert(offsetof(struct amd64_context, member) == offset, #member)
CHECK_OFFSET(rbx, AMD64_CTX_RBX);
CHECK_OFFSET(rbp, AMD64_CTX_RBP);
CHECK_OFFSET(r12, AMD64_CTX_R12);
CHECK_OFFSET(r13, AMD64_CTX_R13);
CHECK_OFFSET(r14, AMD64_CTX_R14);
CHECK_OFFSET(r15, AMD64_CTX_R15);
CHECK_OFFSET(rsp, AMD64_CTX_RSP);
CHECK_OFFSET(rip, AMD64_CTX_RIP);
_Static_assert(sizeof(struct amd64_context) == AMD64_CTX_SIZE, "context size");

extern void amd64_context_start(void);

int amd64_context_init(struct amd64_context *ctx, void *stack, size_t size,
                       amd64_context_entry entry, void *arg,
                       amd64_context_finish finish)
{
    uintptr_t bottom = (uintptr_t)stack;
    uintptr_t top;

    if (!ctx || !stack || !entry || !finish || size > UINTPTR_MAX - bottom)
        return 0;
    top = (bottom + size) & ~(uintptr_t)15;
    if (top < bottom || top - bottom < 256)
        return 0;

    /* The assembly trampoline receives these values in saved registers. */
    ctx->rbx = 0;
    ctx->rbp = 0;
    ctx->r12 = (uintptr_t)entry;
    ctx->r13 = (uintptr_t)arg;
    ctx->r14 = (uintptr_t)finish;
    ctx->r15 = 0;
    ctx->rsp = top;
    ctx->rip = (uintptr_t)amd64_context_start;
    return 1;
}
