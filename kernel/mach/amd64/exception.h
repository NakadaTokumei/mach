#ifndef MACH_AMD64_EXCEPTION_H
#define MACH_AMD64_EXCEPTION_H

/* Machine-dependent codes for the original Mach exception interface.
 * EXC_BAD_ACCESS uses kern_return_t instead, with the full fault address
 * in subcode. Other exceptions use the architectural vector as code. */
#define EXC_AMD64_DIVIDE       0
#define EXC_AMD64_DEBUG        1
#define EXC_AMD64_BREAKPOINT   3
#define EXC_AMD64_OVERFLOW     4
#define EXC_AMD64_BOUND        5
#define EXC_AMD64_INVALID_OP   6
#define EXC_AMD64_NO_FPU       7
#define EXC_AMD64_SEGMENT     11
#define EXC_AMD64_STACK       12
#define EXC_AMD64_GP          13
#define EXC_AMD64_X87         16
#define EXC_AMD64_ALIGNMENT   17
#define EXC_AMD64_SIMD        19

#endif
