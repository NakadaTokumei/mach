/* Shared test code: run inside the boot probe and as a freestanding Linux binary. */
#include <kern/strings.h>
#include <kern/queue.h>
#include <machine/setjmp.h>
static jmp_buf_t env;

static int queue_test(void)
{
    queue_head_t q;
    queue_chain_t a, b;
    queue_init(&q);
    enqueue_tail(&q, &a);
    enqueue_head(&q, &b);
    return dequeue_head(&q) == &b && dequeue_tail(&q) == &a && queue_empty(&q);
}

static int jump_test(int value)
{
    int rc = _setjmp(&env);
    if (rc == 0)
        _longjmp(&env, value);
    return rc == (value ? value : 1);
}

int amd64_primitives_test(void)
{
    char text[8];
    strcpy(text, "Mach");
    return strlen(text) == 4 && !strcmp(text, "Mach") && queue_test() &&
           jump_test(37) && jump_test(0);
}
