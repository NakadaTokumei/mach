#ifndef _AMD64_SETJMP_H_
#define _AMD64_SETJMP_H_
/* SysV AMD64 callee-saved GPRs, post-return RSP and RIP. No FPU state. */
typedef struct jmp_buf {
    unsigned long jmp_buf[8];
} jmp_buf_t;
int _setjmp(jmp_buf_t *) __attribute__((returns_twice));
void _longjmp(jmp_buf_t *, int) __attribute__((noreturn));
#endif
