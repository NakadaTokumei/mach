/* Compile this translation unit with SSE2, unlike the register-live probe.
 * The integer-only external boundary is compatible with the old fixtures;
 * the internal call exercises the SysV double-argument/return convention. */
#include <mach/machine/vm_types.h>

static __attribute__((noinline)) double scale(double value, double factor)
{
    return value * factor;
}

int abi_math_check(natural_t cookie)
{
    unsigned int n = (unsigned int)(cookie & 0xff);
    volatile double value = (double)n + 0.5;
    volatile double factor = 2.0;
    return scale(value, factor) == (double)(2 * n + 1);
}
