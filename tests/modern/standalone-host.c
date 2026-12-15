/* Real target code, with only Mach RPCs replaced by host implementations. */
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <mach.h>
#include <mach_error.h>
#include <mach/task_special_ports.h>
#include <mach/bootstrap.h>
#include <device/device.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "standalone check %d: %s\n", __LINE__, #x); abort(); } } while (0)
extern boolean_t standalone_check(void);
extern void *sa_malloc(size_t), *sa_calloc(size_t, size_t), *sa_realloc(void *, size_t);
extern void sa_free(void *);
extern int sa_snprintf(char *, size_t, const char *, ...), sa_printf(const char *, ...);
extern void mach_sa_set_console(mach_port_t);
extern int sa_atexit(void (*)(void));
extern _Noreturn void sa_exit(int);
extern void _run_atexits(void);
extern kern_return_t get_privileged_ports(mach_port_t *, mach_port_t *);

mach_port_t mach_task_self_ = 42;
vm_size_t vm_page_size = 4096;
static unsigned int fail_alloc, allocations, deallocations, drops;
static unsigned int exit_order;
static int privileged;
#undef mach_task_self
mach_port_t mach_task_self(void) { return mach_task_self_; }
int mach_init(void) { return KERN_SUCCESS; }
kern_return_t vm_allocate(mach_port_t task, vm_address_t *where, vm_size_t size, boolean_t anywhere)
{
    CHECK(task == 42 && anywhere && size && !(size & 4095));
    if (__atomic_load_n(&fail_alloc, __ATOMIC_RELAXED)) return KERN_RESOURCE_SHORTAGE;
    void *p = mmap(0, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return KERN_RESOURCE_SHORTAGE;
    *where = (vm_address_t)p;
    __atomic_add_fetch(&allocations, 1, __ATOMIC_RELAXED);
    return KERN_SUCCESS;
}
kern_return_t vm_deallocate(mach_port_t task, vm_address_t addr, vm_size_t size)
{
    CHECK(task == 42 && size && !(size & 4095) && !munmap((void *)addr, size));
    __atomic_add_fetch(&deallocations, 1, __ATOMIC_RELAXED);
    return KERN_SUCCESS;
}
kern_return_t task_get_special_port(mach_port_t task, int which, mach_port_t *port)
{
    CHECK(task == 42 && which == TASK_BOOTSTRAP_PORT); *port = 7; return KERN_SUCCESS;
}
kern_return_t bootstrap_privileged_ports(mach_port_t boot, mach_port_t *host, mach_port_t *device)
{
    CHECK(boot == 7);
    if (!privileged) return KERN_NO_ACCESS;
    *host = 8; *device = 9; return KERN_SUCCESS;
}
kern_return_t mach_port_deallocate(mach_port_t task, mach_port_t port)
{
    CHECK(task == 42 && port == 7); ++drops; return KERN_SUCCESS;
}
kern_return_t task_terminate(mach_port_t task)
{
    CHECK(task == 42);
    _exit(exit_order == 21 ? 0 : 9);
}
static char output[512];
static unsigned int used;
static int write_mode;
kern_return_t device_write_inband(mach_port_t device, dev_mode_t mode, recnum_t rec,
    io_buf_ptr_inband_t data, mach_msg_type_number_t count, int *written)
{
    CHECK(device == 9 && mode == D_WRITE && !rec && count <= 128);
    if (write_mode == 1) { *written = 0; return D_SUCCESS; }
    if (write_mode == 2) return D_IO_ERROR;
    if (write_mode == 3) { *written = count + 1; return D_SUCCESS; }
    unsigned int n = count > 7 ? 7 : count;
    CHECK(used + n <= sizeof(output));
    memcpy(output + used, data, n); used += n; *written = n;
    return D_SUCCESS;
}
static void *worker(void *arg)
{
    unsigned char marker = (uintptr_t)arg;
    for (size_t i = 0; i < 1000; ++i) {
        size_t n = 1 + (i * 137 % 9000);
        unsigned char *p = sa_malloc(n);
        CHECK(p && (uintptr_t)p % _Alignof(max_align_t) == 0);
        memset(p, marker, n);
        unsigned char *q = sa_realloc(p, n + 73);
        CHECK(q);
        for (size_t j = 0; j < n; ++j) CHECK(q[j] == marker);
        sa_free(q);
    }
    return 0;
}
static void first(void) { exit_order = exit_order * 10 + 1; }
static void second(void) { exit_order = exit_order * 10 + 2; }
int main(void)
{
    CHECK(standalone_check() && drops == 1 && deallocations == 1);
    char buf[256], expected[256];
    const char *format = "%+08d|%-6.3s|%#08x|%#.0o|%#.0x|%ld|%llu|%.*u|%*s";
    int n = sa_snprintf(buf, sizeof(buf), format, -3, "hello", 0x35U, 0U, 0U,
        LONG_MIN, ULLONG_MAX, 6, 4U, -5, "ab");
    int m = snprintf(expected, sizeof(expected), format, -3, "hello", 0x35U, 0U, 0U,
        LONG_MIN, ULLONG_MAX, 6, 4U, -5, "ab");
    CHECK(n == m && !strcmp(buf, expected));
    CHECK(sa_snprintf(buf, sizeof(buf), "%b", 3U, "\10\2BITTWO\1BITONE") == (int)strlen("3<BITTWO,BITONE>") &&
        !strcmp(buf, "3<BITTWO,BITONE>"));
    CHECK(sa_snprintf(buf, sizeof(buf), "%lb", 11UL, "\20\4\3FIELD=\2BITTWO\1BITONE") > 0 &&
        !strcmp(buf, "b<FIELD=2,BITTWO,BITONE>"));
    CHECK(sa_snprintf(buf, sizeof(buf), "bad:%f", 1.0) == -1);
    CHECK(sa_snprintf(buf, sizeof(buf), "bad:%n", &n) == -1);
    CHECK(sa_snprintf(buf, sizeof(buf), "bad:%") == -1);
    CHECK(sa_snprintf(buf, sizeof(buf), "%2147483648d", 1) == -1);
    CHECK(sa_printf("no port") == -1);
    mach_sa_set_console(9);
    CHECK(sa_printf("%0150u", 1U) == 150 && used == 150 && output[149] == '1');
    for (unsigned int i = 0; i < 149; ++i) CHECK(output[i] == '0');
    used = 0;
    mach_error("diagnostic:", KERN_SUCCESS);
    CHECK(used > 12 && !memcmp(output, "diagnostic: ", 12));
    for (write_mode = 1; write_mode <= 3; ++write_mode) CHECK(sa_printf("bad") == -1);
    mach_sa_set_console(MACH_PORT_NULL);
    privileged = 1;
    mach_port_t host, device;
    CHECK(!get_privileged_ports(&host, &device) && host == 8 && device == 9 && drops == 2);
    unsigned char *p = sa_malloc(32);
    CHECK(p); memset(p, 0x5a, 32);
    fail_alloc = 1;
    CHECK(!sa_malloc(8192) && !sa_realloc(p, 8192));
    for (unsigned i = 0; i < 32; ++i) CHECK(p[i] == 0x5a);
    fail_alloc = 0; sa_free(p);
    CHECK(!sa_calloc(SIZE_MAX, 2));
    pthread_t t[4];
    for (uintptr_t i = 0; i < 4; ++i) CHECK(!pthread_create(&t[i], 0, worker, (void *)(i+1)));
    for (unsigned i = 0; i < 4; ++i) CHECK(!pthread_join(t[i], 0));
    CHECK(allocations > deallocations && deallocations > 1000);
    for (unsigned i = 0; i < 32; ++i) CHECK(!sa_atexit(first));
    CHECK(sa_atexit(first) == -1);
    _run_atexits(); exit_order = 0;
    pid_t child = fork(); CHECK(child >= 0);
    if (!child) { CHECK(!sa_atexit(first) && !sa_atexit(second)); sa_exit(7); }
    int status; CHECK(waitpid(child, &status, 0) == child && WIFEXITED(status) && !WEXITSTATUS(status));
    return 0;
}
