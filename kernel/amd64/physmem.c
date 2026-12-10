#include <machine/physmem.h>

#define PAGE_COUNT (AMD64_DIRECT_SIZE / AMD64_PAGE_SIZE)
#define BITMAP_WORDS (PAGE_COUNT / 64)
#define BOOT_FLOOR UINT64_C(0x1000000)
#define MB_MEMORY_MAP (1U << 6)
#define MB_MODULES (1U << 3)

static uint64_t available[BITMAP_WORDS];
static uint64_t allocated[BITMAP_WORDS];
static uint64_t table_pool[BITMAP_WORDS];
static uint64_t vm_owned[BITMAP_WORDS];
static size_t free_count, vm_count, vm_hint;
static int partitioned;
static size_t hint;
static uintptr_t module_start, module_end;
static int bootstrap_mode;

static uint32_t read32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
        (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t read64(const unsigned char *p)
{
    return read32(p) | (uint64_t)read32(p + 4) << 32;
}

static uint64_t bit(size_t page)
{
    return UINT64_C(1) << (page % 64);
}

static void set_available(size_t page, int value)
{
    if (value)
        available[page / 64] |= bit(page);
    else
        available[page / 64] &= ~bit(page);
}

static void clear_state(void)
{
    for (size_t i = 0; i < BITMAP_WORDS; ++i) {
        available[i] = 0;
        allocated[i] = 0;
        table_pool[i] = 0;
        vm_owned[i] = 0;
    }
    module_start = module_end = 0;
    bootstrap_mode = 0;
    hint = 0;
    free_count = 0;
    vm_count = vm_hint = 0;
    partitioned = 0;
}

/* Available ranges are rounded inward; reservations are rounded outward. */
static void mark_range(uint64_t start, uint64_t size, int usable)
{
    if (!size || start >= AMD64_DIRECT_SIZE)
        return;
    uint64_t end = size > AMD64_DIRECT_SIZE - start ? AMD64_DIRECT_SIZE : start + size;
    if (usable) {
        start = (start + AMD64_PAGE_SIZE - 1) & ~(AMD64_PAGE_SIZE - 1);
        end &= ~(AMD64_PAGE_SIZE - 1);
    } else {
        start &= ~(AMD64_PAGE_SIZE - 1);
        end = (end + AMD64_PAGE_SIZE - 1) & ~(AMD64_PAGE_SIZE - 1);
    }
    for (size_t page = start / AMD64_PAGE_SIZE; page < end / AMD64_PAGE_SIZE; ++page)
        set_available(page, usable);
}

static int parse_map(const unsigned char *p, size_t length, int usable)
{
    while (length) {
        if (length < 24)
            return 0;
        uint32_t size = read32(p);
        if (size < 20 || size > length - 4)
            return 0;
        if ((read32(p + 20) == 1) == usable)
            mark_range(read64(p + 4), read64(p + 12), usable);
        size_t step = (size_t)size + 4;
        p += step;
        length -= step;
    }
    return 1;
}

int amd64_physmem_init_map(const void *buffer, size_t length, uintptr_t floor)
{
    clear_state();
    if (!buffer || !length || !parse_map(buffer, length, 1) ||
        !parse_map(buffer, length, 0)) {
        clear_state();
        return 0;
    }
    /* Physical zero is the allocation failure sentinel. */
    mark_range(0, floor < AMD64_PAGE_SIZE ? AMD64_PAGE_SIZE : floor, 0);
    for (size_t i = 0; i < BITMAP_WORDS; ++i) {
        uint64_t word = available[i];
        while (word) {
            word &= word - 1;
            ++free_count;
        }
    }
    return free_count != 0;
}

/* QEMU may prepend the kernel filename to the Multiboot command line.
 * Match a complete bounded token, not a path substring. */
static int bootstrap_option(uint32_t address)
{
    static const char option[] = "mach-bootstrap";
    if (!address || address >= AMD64_DIRECT_SIZE) return 0;
    const char *text = (const char *)(uintptr_t)address;
    size_t n = AMD64_DIRECT_SIZE - address;
    if (n > 1024) n = 1024;
    size_t begin = 0;
    for (size_t i = 0; i < n; ++i) {
        if (text[i] && text[i] != ' ' && text[i] != '\t') continue;
        if (i - begin == sizeof(option) - 1) {
            size_t j = 0;
            while (j < sizeof(option) - 1 && text[begin + j] == option[j]) ++j;
            if (j == sizeof(option) - 1) return 1;
        }
        if (!text[i]) break;
        begin = i + 1;
    }
    return 0;
}

int amd64_physmem_bootstrap_mode(void) { return bootstrap_mode; }

int amd64_physmem_init(unsigned int multiboot_info, uintptr_t image_end)
{
    clear_state();
    if (!multiboot_info || multiboot_info > AMD64_DIRECT_SIZE - 52)
        return 0;
    const unsigned char *info = (const unsigned char *)(uintptr_t)multiboot_info;
    uint32_t flags = read32(info);
    /* Consume boot metadata before handing pages to VM. */
    if (!(flags & MB_MEMORY_MAP))
        return 0;
    uint32_t length = read32(info + 44);
    uint32_t address = read32(info + 48);
    if (!address || address >= AMD64_DIRECT_SIZE || length > AMD64_DIRECT_SIZE - address)
        return 0;
    uintptr_t floor = image_end > BOOT_FLOOR ? image_end : BOOT_FLOOR;
    uintptr_t start = 0, end = 0;
    if ((flags & MB_MODULES) && read32(info + 20)) {
        uint32_t modules = read32(info + 24);
        if (read32(info + 20) != 1 || !modules || modules > AMD64_DIRECT_SIZE - 16)
            return 0;
        const unsigned char *mod = (const unsigned char *)(uintptr_t)modules;
        start = read32(mod);
        end = read32(mod + 4);
        if (start < image_end || end <= start || end > AMD64_DIRECT_SIZE)
            return 0;
    }
    int service = (flags & (1U << 2)) && bootstrap_option(read32(info + 16));
    if (!amd64_physmem_init_map((const void *)(uintptr_t)address, length, floor))
        return 0;
    bootstrap_mode = service;
    /* Reserve module pages for the boot lifetime; VM ownership is one-way. */
    if (start) {
        for (size_t page = start / AMD64_PAGE_SIZE;
             page < (end + AMD64_PAGE_SIZE - 1) / AMD64_PAGE_SIZE; ++page) {
            if (available[page / 64] & bit(page)) {
                set_available(page, 0);
                --free_count;
            }
        }
        module_start = start;
        module_end = end;
    }
    return free_count != 0;
}

size_t amd64_physmem_free_count(void)
{
    return free_count;
}

uintptr_t amd64_physmem_alloc(void)
{
    if (!free_count)
        return 0;
    for (size_t i = 0; i < PAGE_COUNT; ++i) {
        size_t page = (hint + i) % PAGE_COUNT;
        uint64_t mask = bit(page);
        size_t word = page / 64;
        if ((available[word] & mask) && !(allocated[word] & mask) &&
            (!partitioned || (table_pool[word] & mask))) {
            allocated[word] |= mask;
            --free_count;
            hint = (page + 1) % PAGE_COUNT;
            return page * AMD64_PAGE_SIZE;
        }
    }
    return 0;
}

int amd64_physmem_free(uintptr_t pa)
{
    if (pa >= AMD64_DIRECT_SIZE || (pa & (AMD64_PAGE_SIZE - 1)))
        return 0;
    size_t page = pa / AMD64_PAGE_SIZE;
    if (!(allocated[page / 64] & bit(page)))
        return 0;
    allocated[page / 64] &= ~bit(page);
    ++free_count;
    hint = page;
    return 1;
}

static uintptr_t alloc_page(void *arg)
{
    (void)arg;
    return amd64_physmem_alloc();
}

static void release_page(void *arg, uintptr_t pa)
{
    (void)arg;
    (void)amd64_physmem_free(pa);
}

static uint64_t *access_page(void *arg, uintptr_t pa)
{
    (void)arg;
    return (uint64_t *)pa;
}

const struct amd64_page_ops amd64_physmem_ops = {
    .allocate = alloc_page, .release = release_page, .access = access_page,
    .arg = 0,
};

/* Reserve before constructing the Mach kernel root. No allocated pages may
 * predate the split; otherwise ownership of those pages is ambiguous. */
int amd64_physmem_reserve_tables(size_t count)
{
    if (partitioned || !count || count >= free_count)
        return 0;
    for (size_t i = 0; i < BITMAP_WORDS; ++i)
        if (allocated[i])
            return 0;
    size_t left = count;
    for (size_t page = 0; page < PAGE_COUNT && left; ++page) {
        if (available[page / 64] & bit(page)) {
            table_pool[page / 64] |= bit(page);
            --left;
        }
    }
    vm_count = free_count - count;
    free_count = count;
    partitioned = 1;
    hint = vm_hint = 0;
    return 1;
}

size_t amd64_physmem_vm_count(void)
{
    return vm_count;
}

uintptr_t amd64_physmem_take_vm_page(void)
{
    if (!partitioned || !vm_count)
        return 0;
    for (; vm_hint < PAGE_COUNT; ++vm_hint) {
        size_t word = vm_hint / 64;
        uint64_t mask = bit(vm_hint);
        if ((available[word] & mask) && !(table_pool[word] & mask)) {
            uintptr_t pa = vm_hint * AMD64_PAGE_SIZE;
            available[word] &= ~mask;
            vm_owned[word] |= mask;
            --vm_count;
            ++vm_hint;
            return pa;
        }
    }
    return 0;
}

int amd64_physmem_is_vm_owned(uintptr_t pa)
{
    if (pa >= AMD64_DIRECT_SIZE || (pa & (AMD64_PAGE_SIZE - 1)))
        return 0;
    size_t page = pa / AMD64_PAGE_SIZE;
    return !!(vm_owned[page / 64] & bit(page));
}

int amd64_physmem_is_table_pool(uintptr_t pa)
{
    if (pa >= AMD64_DIRECT_SIZE || (pa & (AMD64_PAGE_SIZE - 1)))
        return 0;
    size_t page = pa / AMD64_PAGE_SIZE;
    return !!(table_pool[page / 64] & bit(page));
}

/* vm_resident's descriptor-size estimate can leave a few unused frames.
 * They have not been handed off, so recycle them into the table pool. */
void amd64_physmem_finish_vm(void)
{
    if (!partitioned)
        return;
    for (size_t i = 0; i < BITMAP_WORDS; ++i)
        table_pool[i] |= available[i] & ~table_pool[i];
    free_count += vm_count;
    vm_count = 0;
}

const void *amd64_physmem_boot_module(size_t *size)
{
    if (size) *size = module_end - module_start;
    return (const void *)module_start;
}
