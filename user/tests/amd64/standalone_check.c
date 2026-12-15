/* CPL3 standalone-library regression; no host libc or privilege grants. */
#include <mach_sa.h>
#include <setjmp.h>
#include <stdint.h>
#include <limits.h>
#include <mach.h>

static jmp_buf jump;
static unsigned int exits;
static void first(void) { exits = exits * 10 + 1; }
static void second(void) { exits = exits * 10 + 2; }
extern void _run_atexits(void);

boolean_t standalone_check(void)
{
    char text[80], small[4];
    if (snprintf(text, sizeof(text), "%d/%#lx/%zu/%lld", -17, 0x123456789UL,
        (size_t)4294967297UL, LLONG_MIN) != 47 ||
        strcmp(text, "-17/0x123456789/4294967297/-9223372036854775808")) return FALSE;
    if (snprintf(small, sizeof(small), "%s", "hello") != 5 || strcmp(small, "hel")) return FALSE;
    if (snprintf(0, 0, "%08X", 0xABU) != 8) return FALSE;
    strncpy(small, "x", sizeof(small));
    if (small[0] != 'x' || small[1] || small[2] || small[3]) return FALSE;
    strcpy(text, "abcd");
    bcopy(text, text + 1, 4);
    if (memcmp(text, "aabcd", 5)) return FALSE;
    bzero(text, sizeof(text));
    strcat(text, "ok");
    if (strlen(text) != 2 || strcmp(text, "ok")) return FALSE;
    int result = setjmp(jump);
    if (!result) longjmp(jump, 0);
    if (result != 1) return FALSE;
    unsigned char *buf = calloc(16, 1);
    if (!buf || (uintptr_t)buf % _Alignof(max_align_t)) return FALSE;
    for (unsigned i = 0; i < 16; ++i) {
        if (buf[i]) return FALSE;
        buf[i] = (unsigned char)i;
    }
    unsigned char *large = realloc(buf, 8192);
    if (!large) { free(buf); return FALSE; }
    for (unsigned i = 0; i < 16; ++i) if (large[i] != i) return FALSE;
    free(large);
    if (malloc(SIZE_MAX) || calloc(SIZE_MAX, 2)) return FALSE;
    if (atexit(first) || atexit(second)) return FALSE;
    _run_atexits();
    if (exits != 21) return FALSE;
    _run_atexits();
    mach_port_t host, device;
    return exits == 21 && get_privileged_ports(&host, &device) == KERN_NO_ACCESS &&
        host == MACH_PORT_NULL && device == MACH_PORT_NULL;
}
