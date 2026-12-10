/* Linux x86-64 process model for the original VM bootstrap. Physical frames
 * are a shared file; each invalidated kernel leaf is reflected in host mmap.
 * The real Mach pmap/physmem code and VM allocators execute unchanged, except
 * the test uses a user-canonical direct-map base and models CR3 switches. */
#include <machine/mach_pmap.h>
#include <machine/physmem.h>
#include <machine/console.h>
#include <stdint.h>
#include <stddef.h>

#define PHYS_START 0x01000000UL
#define PHYS_END   0x08000000UL
#define SYS_WRITE 1
#define SYS_MMAP 9
#define SYS_EXIT 60
#define SYS_FTRUNCATE 77
#define SYS_MEMFD_CREATE 319
#define PROT_NONE 0
#define PROT_READ 1
#define PROT_WRITE 2
#define PROT_EXEC 4
#define MAP_SHARED 1
#define MAP_PRIVATE 2
#define MAP_ANONYMOUS 0x20
#define MAP_FIXED 0x10
#define MAP_FIXED_NOREPLACE 0x100000
#define MODEL_VA_START (AMD64_DIRECT_BASE + AMD64_DIRECT_SIZE)
#define MODEL_VA_SIZE (128UL * 1024 * 1024)
#define USER_TEST_START 0x40000000UL
#define USER_TEST_SIZE (16 * AMD64_PAGE_SIZE)

static const struct amd64_pmap *model_active;

static int backing;
static long syscall6(long nr, long a, long b, long c, long d, long e, long f)
{
    register long r10 __asm__("r10") = d;
    register long r8 __asm__("r8") = e;
    register long r9 __asm__("r9") = f;
    long result;
    __asm__ volatile("syscall" : "=a"(result) : "a"(nr), "D"(a), "S"(b),
        "d"(c), "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
    return result;
}
static long call3(long nr, long a, long b, long c)
{
    return syscall6(nr, a, b, c, 0, 0, 0);
}
_Noreturn void amd64_vm_native_exit(int status)
{
    call3(SYS_EXIT, status, 0, 0);
    __builtin_unreachable();
}
void amd64_console_puts(const char *text)
{
    size_t n = 0;
    while (text[n]) ++n;
    call3(SYS_WRITE, 1, (long)text, (long)n);
}
void amd64_console_hex(uint64_t value)
{
    static const char digits[] = "0123456789abcdef";
    char text[19] = "0x";
    for (unsigned int i = 0; i < 16; ++i)
        text[2 + i] = digits[(value >> (60 - 4*i)) & 15];
    amd64_console_puts(text);
}
extern _Noreturn void amd64_vm_boot_fail(const char *message);
extern void amd64_vm_boot_checks(void);
extern void amd64_ipc_boot_checks(void);
extern _Noreturn void amd64_sched_boot_checks(void);

/* Only the sixteen-page test aperture is modeled in userspace. Kernel leaves
 * remain shared and mapped across every simulated root switch. */
static void model_map_leaf(const struct amd64_pmap *map, uintptr_t va)
{
    uintptr_t pa;
    unsigned int prot;
    if (amd64_pmap_extract(map, va, &pa, &prot)) {
        int host_prot = PROT_READ;
        if (prot & AMD64_PMAP_WRITE) host_prot |= PROT_WRITE;
        if (prot & AMD64_PMAP_EXEC) host_prot |= PROT_EXEC;
        if (syscall6(SYS_MMAP, va, AMD64_PAGE_SIZE, host_prot, MAP_SHARED | MAP_FIXED,
            backing, pa) != (long)va)
            amd64_vm_boot_fail("mmap model leaf");
    } else if (syscall6(SYS_MMAP, va, AMD64_PAGE_SIZE, PROT_NONE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != (long)va) {
        amd64_vm_boot_fail("restore unmapped model leaf");
    }
}
static void model_activate(const struct amd64_pmap *map)
{
    model_active = map;
    for (uintptr_t va = USER_TEST_START; va < USER_TEST_START + USER_TEST_SIZE;
         va += AMD64_PAGE_SIZE)
        model_map_leaf(map, va);
}
uintptr_t amd64_vm_native_current_root(void)
{
    return model_active ? model_active->root : 0;
}
static void model_invalidate(uintptr_t va)
{
    if (va >= MODEL_VA_START && va - MODEL_VA_START < MODEL_VA_SIZE)
        model_map_leaf(kernel_pmap, va);
    else if (va >= USER_TEST_START && va - USER_TEST_START < USER_TEST_SIZE)
        model_map_leaf(model_active, va);
    else
        amd64_vm_boot_fail("native mapping outside reserved apertures");
}
#ifdef AMD64_IPC_BOOT_PORT_MIG
extern const unsigned char amd64_rpc_elf[], amd64_rpc_elf_end[];

/* Exercise the real Multiboot parser with a module above the allocator floor.
 * The module data is copied to the same physical backing used by the model. */
static void model_boot_module(const void *region, size_t length)
{
    uint32_t *info = (uint32_t *)PHYS_START;
    uint32_t *desc = (uint32_t *)(PHYS_START + 0x100);
    unsigned char *mmap = (unsigned char *)(PHYS_START + 0x200);
    unsigned char *module = (unsigned char *)0x02000000UL;
    size_t size = (uintptr_t)amd64_rpc_elf_end - (uintptr_t)amd64_rpc_elf;
    if (!size || size > PHYS_END - (uintptr_t)module)
        amd64_vm_boot_fail("native boot module size");
    for (size_t i = 0; i < length; ++i) mmap[i] = ((const unsigned char *)region)[i];
    for (size_t i = 0; i < size; ++i) module[i] = amd64_rpc_elf[i];
    info[0] = (1U << 6) | (1U << 3);
    info[5] = 1;
    info[6] = (uint32_t)(uintptr_t)desc;
    info[11] = length;
    info[12] = (uint32_t)(uintptr_t)mmap;
    desc[0] = (uint32_t)(uintptr_t)module;
    desc[1] = desc[0] + size;
    if (!amd64_physmem_init_map(region, length, PHYS_START))
        amd64_vm_boot_fail("native boot module baseline");
    size_t baseline = amd64_physmem_free_count();
    if (!amd64_physmem_init(PHYS_START, PHYS_START) ||
        amd64_physmem_free_count() != baseline - (size + AMD64_PAGE_SIZE - 1) / AMD64_PAGE_SIZE)
        amd64_vm_boot_fail("native boot module reservation");
    if (amd64_physmem_bootstrap_mode()) amd64_vm_boot_fail("default diagnostic boot mode");
    char *command = (char *)(PHYS_START + 0x180);
    const char positive[] = "kernel mach-bootstrap";
    const char negative[] = "kernel mach-bootstrap-extra";
    info[0] |= (1U << 2);
    info[4] = (uint32_t)(uintptr_t)command;
    for (size_t i = 0; i < sizeof(positive); ++i) command[i] = positive[i];
    if (!amd64_physmem_init(PHYS_START, PHYS_START) || !amd64_physmem_bootstrap_mode())
        amd64_vm_boot_fail("bootstrap mode token");
    for (size_t i = 0; i < sizeof(negative); ++i) command[i] = negative[i];
    if (!amd64_physmem_init(PHYS_START, PHYS_START) || amd64_physmem_bootstrap_mode())
        amd64_vm_boot_fail("bootstrap mode exact match");
    amd64_console_puts("Mach bootstrap: Multiboot command line mode selection PASS (model)\r\n");
    size_t found;
    if (amd64_physmem_boot_module(&found) != module || found != size)
        amd64_vm_boot_fail("native boot module metadata");
}

static void model_check_module_ownership(void)
{
    size_t size;
    const unsigned char *module = amd64_physmem_boot_module(&size);
    for (size_t i = 0; i < size; i += AMD64_PAGE_SIZE)
        if (amd64_physmem_is_table_pool((uintptr_t)module + i) ||
            amd64_physmem_is_vm_owned((uintptr_t)module + i))
            amd64_vm_boot_fail("native module ownership");
    for (size_t i = 0; i < size; ++i)
        if (module[i] != amd64_rpc_elf[i]) amd64_vm_boot_fail("native module overwritten");
    amd64_console_puts("Mach ELF: Multiboot module reservation / ownership PASS (model)\r\n");
}
#endif

void amd64_vm_native_main(void)
{
    /* Multiboot map entry: size excluding itself, base, length, available. */
    const struct __attribute__((packed)) {
        uint32_t size;
        uint64_t base, length;
        uint32_t type;
    } region = {20, PHYS_START, PHYS_END - PHYS_START, 1};
    long fd = call3(SYS_MEMFD_CREATE, (long)"mach-physmem", 0, 0);
    if (fd < 0 || call3(SYS_FTRUNCATE, fd, PHYS_END, 0) != 0)
        amd64_vm_boot_fail("native physical backing file");
    backing = (int)fd;
    if (syscall6(SYS_MMAP, PHYS_START, PHYS_END - PHYS_START, PROT_READ | PROT_WRITE,
        MAP_SHARED | MAP_FIXED_NOREPLACE, backing, PHYS_START) != PHYS_START)
        amd64_vm_boot_fail("native physical identity mapping");
    /* Own the entire test aperture before using MAP_FIXED within it. */
    if (syscall6(SYS_MMAP, MODEL_VA_START, MODEL_VA_SIZE, PROT_NONE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != (long)MODEL_VA_START)
        amd64_vm_boot_fail("native kernel aperture reservation");
    if (syscall6(SYS_MMAP, USER_TEST_START, USER_TEST_SIZE, PROT_NONE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != USER_TEST_START)
        amd64_vm_boot_fail("native user aperture reservation");
#ifdef AMD64_IPC_BOOT_PORT_MIG
    model_boot_module(&region, sizeof(region));
#else
    if (!amd64_physmem_init_map(&region, sizeof(region), PHYS_START))
        amd64_vm_boot_fail("native physical map");
#endif
    if (!amd64_mach_pmap_bootstrap(&amd64_physmem_ops, 4096, model_activate, model_invalidate))
        amd64_vm_boot_fail("native pmap setup");
    amd64_vm_boot_checks();
    amd64_ipc_boot_checks();
#ifdef AMD64_IPC_BOOT_PORT_MIG
    model_check_module_ownership();
#endif
    amd64_sched_boot_checks();
}
