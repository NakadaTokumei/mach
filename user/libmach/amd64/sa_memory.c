#include "../mach_sa.h"
#include <stdint.h>

void *memmove(void *dst, const void *src, size_t n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    if ((uintptr_t)d > (uintptr_t)s && (uintptr_t)d - (uintptr_t)s < n) {
        while (n) { --n; d[n] = s[n]; }
    } else {
        for (size_t i = 0; i < n; ++i) d[i] = s[i];
    }
    return dst;
}
int memcmp(const void *lhs, const void *rhs, size_t n)
{
    const unsigned char *a = lhs, *b = rhs;
    for (size_t i = 0; i < n; ++i)
        if (a[i] != b[i]) return (int)a[i] - (int)b[i];
    return 0;
}
void bcopy(const void *src, void *dst, size_t n) { (void)memmove(dst, src, n); }
void bzero(void *dst, size_t n) { (void)memset(dst, 0, n); }
