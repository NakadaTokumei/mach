/* Static ELF64 loader. No dynamic linking, interpreter or runtime relocation. */
#include <machine/user_elf.h>
#include <mach/machine/startup.h>
#include <machine/mach_pmap.h>
#include <kern/task.h>
#include <vm/vm_map.h>
#include <vm/vm_kern.h>
#include <mach/vm_param.h>
#include <stdint.h>

#define ELF_HEADER 64
#define ELF_PHDR 56
#define ELF_MAX_PHDR 16
#define ELF_MAX_MEMORY (64UL * 1024 * 1024)
#define PT_LOAD 1
#define PT_TLS 7
#define PF_X 1
#define PF_W 2
#define PF_R 4

extern kern_return_t vm_allocate(vm_map_t, vm_offset_t *, vm_size_t, boolean_t);
extern kern_return_t vm_protect(vm_map_t, vm_offset_t, vm_size_t, boolean_t, vm_prot_t);
extern kern_return_t vm_fault(vm_map_t, vm_offset_t, vm_prot_t, boolean_t, boolean_t, void (*)(void));

static uint64_t read_le(const unsigned char *p, unsigned n)
{
    uint64_t value = 0;
    for (unsigned i = 0; i < n; ++i) value |= (uint64_t)p[i] << (8 * i);
    return value;
}

struct segment {
    uint64_t addr, offset, file_size, mem_size, end;
    vm_prot_t prot;
};

struct image {
    struct segment loads[ELF_MAX_PHDR];
    unsigned count;
    vm_offset_t entry;
    struct { uint64_t addr, offset, filesz, memsz, align; } tls;
    boolean_t tls_seen;
};

static kern_return_t parse(const unsigned char *bytes, size_t size,
    vm_offset_t stack, vm_offset_t top, boolean_t startup, struct image *image)
{
    if (!bytes || size < ELF_HEADER || read_le(bytes, 4) != 0x464c457f ||
        bytes[4] != 2 || bytes[5] != 1 || bytes[6] != 1 ||
        read_le(bytes + 16, 2) != 2 || read_le(bytes + 18, 2) != 62 ||
        read_le(bytes + 20, 4) != 1 || read_le(bytes + 52, 2) != ELF_HEADER ||
        read_le(bytes + 54, 2) != ELF_PHDR)
        return KERN_INVALID_ARGUMENT;
    if (stack < VM_MIN_ADDRESS + PAGE_SIZE || top > VM_MAX_ADDRESS ||
        stack >= top || (stack & (PAGE_SIZE - 1)) || (top & (PAGE_SIZE - 1)) ||
        top - stack > ELF_MAX_MEMORY)
        return KERN_INVALID_ADDRESS;
    uint64_t phoff = read_le(bytes + 32, 8);
    unsigned phnum = read_le(bytes + 56, 2);
    if (!phnum || phnum > ELF_MAX_PHDR || phoff < ELF_HEADER || phoff > size ||
        phnum > (size - phoff) / ELF_PHDR)
        return KERN_INVALID_ARGUMENT;
    *image = (struct image){0};
    image->entry = read_le(bytes + 24, 8);
    uint64_t total = top - stack;
    int entry_ok = 0;
    for (unsigned i = 0; i < phnum; ++i) {
        const unsigned char *p = bytes + phoff + i * ELF_PHDR;
        unsigned type = read_le(p, 4), flags = read_le(p + 4, 4);
        if (type == PT_TLS && startup) {
            uint64_t offset = read_le(p + 8, 8), addr = read_le(p + 16, 8);
            uint64_t filesz = read_le(p + 32, 8), memsz = read_le(p + 40, 8);
            uint64_t align = read_le(p + 48, 8);
            if (image->tls_seen) return KERN_INVALID_ARGUMENT;
            image->tls_seen = TRUE;
            /* Empty PT_TLS is emitted by static scripts with no TLS variables. */
            if (!filesz && !memsz && flags == PF_R) continue;
            /* Static AMD64 variant II: zero first-byte offset, bounded template. */
            if (!memsz || memsz > MACH_TLS_MAX_SIZE ||
                filesz > memsz || offset > size || filesz > size - offset ||
                addr < VM_MIN_ADDRESS || addr >= VM_MAX_ADDRESS ||
                memsz > VM_MAX_ADDRESS - addr || !align ||
                align > MACH_TLS_MAX_ALIGN || (align & (align - 1)) ||
                ((addr | offset) & (align - 1)) || flags != PF_R)
                return KERN_INVALID_ARGUMENT;
            image->tls.addr = addr;
            image->tls.offset = offset;
            image->tls.filesz = filesz;
            image->tls.memsz = memsz;
            image->tls.align = align;
            continue;
        }
        /* Reject dynamic/interpreter/TLS on the legacy path and unsupported semantics.
         * NULL, NOTE, PHDR and non-executable GNU_STACK are metadata only. */
        if (type != PT_LOAD) {
            if (type == 0 || type == 4 || type == 6 ||
                (type == 0x6474e551 && !(flags & PF_X))) continue;
            return KERN_INVALID_ARGUMENT;
        }
        struct segment *s = &image->loads[image->count];
        s->offset = read_le(p + 8, 8);
        s->addr = read_le(p + 16, 8);
        s->file_size = read_le(p + 32, 8);
        s->mem_size = read_le(p + 40, 8);
        uint64_t align = read_le(p + 48, 8);
        if ((flags & ~7U) || !(flags & PF_R) || ((flags & PF_W) && (flags & PF_X)) ||
            !s->mem_size || s->file_size > s->mem_size || s->offset > size ||
            s->file_size > size - s->offset || s->addr < VM_MIN_ADDRESS ||
            s->addr >= VM_MAX_ADDRESS || s->mem_size > VM_MAX_ADDRESS - s->addr ||
            (s->addr & (PAGE_SIZE - 1)) || (s->offset & (PAGE_SIZE - 1)) ||
            (align > 1 && ((align & (align - 1)) || ((s->addr ^ s->offset) & (align - 1)))))
            return KERN_INVALID_ARGUMENT;
        s->end = round_page(s->addr + s->mem_size);
        if (s->end > VM_MAX_ADDRESS || (s->addr < top && s->end > stack - PAGE_SIZE) ||
            s->end - s->addr > ELF_MAX_MEMORY - total)
            return KERN_INVALID_ADDRESS;
        total += s->end - s->addr;
        for (unsigned j = 0; j < image->count; ++j)
            if (s->addr < image->loads[j].end && s->end > image->loads[j].addr)
                return KERN_INVALID_ADDRESS;
        s->prot = VM_PROT_READ | ((flags & PF_W) ? VM_PROT_WRITE : 0) |
            ((flags & PF_X) ? VM_PROT_EXECUTE : 0);
        if ((flags & PF_X) && image->entry >= s->addr && image->entry - s->addr < s->file_size)
            entry_ok = 1;
        ++image->count;
    }
    if (image->tls.memsz) {
        boolean_t contained = FALSE;
        for (unsigned i = 0; i < image->count; ++i) {
            const struct segment *s = &image->loads[i];
            if (image->tls.addr < s->addr) continue;
            uint64_t delta = image->tls.addr - s->addr;
            /* The initialized template must be backed by the same LOAD bytes.
             * TBSS occupies no file bytes and is zeroed by the CRT. */
            if (!(s->prot & VM_PROT_EXECUTE) && delta <= s->mem_size &&
                image->tls.memsz <= s->mem_size - delta &&
                (!image->tls.filesz || (delta <= s->file_size &&
                    image->tls.filesz <= s->file_size - delta &&
                    image->tls.offset == s->offset + delta)))
                contained = TRUE;
        }
        if (!contained) return KERN_INVALID_ARGUMENT;
    }
    return entry_ok ? KERN_SUCCESS : KERN_INVALID_ARGUMENT;
}

kern_return_t amd64_elf_validate(const void *bytes, size_t size,
    vm_offset_t stack, vm_offset_t top, vm_offset_t *entry)
{
    struct image image;
    kern_return_t kr = parse(bytes, size, stack, top, FALSE, &image);
    if (kr == KERN_SUCCESS && entry) *entry = image.entry;
    return kr;
}

static kern_return_t map_segment(vm_map_t map, const struct segment *s,
    const unsigned char *bytes)
{
    vm_offset_t addr = s->addr;
    vm_size_t span = s->end - s->addr;
    kern_return_t kr = vm_allocate(map, &addr, span, FALSE);
    if (kr != KERN_SUCCESS) return kr;
    for (vm_size_t off = 0; off < span; off += PAGE_SIZE) {
        kr = vm_fault(map, s->addr + off, VM_PROT_READ | VM_PROT_WRITE, FALSE, FALSE, 0);
        if (kr != KERN_SUCCESS) return kr;
        vm_offset_t pa = pmap_extract(vm_map_pmap(map), s->addr + off);
        if (!pa) return KERN_FAILURE;
        unsigned char *dst = (unsigned char *)pa;
        for (vm_size_t i = 0; i < PAGE_SIZE; ++i)
            dst[i] = off + i < s->file_size ? bytes[s->offset + off + i] : 0;
    }
    kr = vm_protect(map, s->addr, span, FALSE, s->prot);
    if (kr != KERN_SUCCESS) return kr;
    kr = vm_protect(map, s->addr, span, TRUE, s->prot);
    if (kr != KERN_SUCCESS) return kr;
    for (vm_size_t off = 0; off < span; off += PAGE_SIZE) {
        kr = vm_fault(map, s->addr + off, s->prot, FALSE, FALSE, 0);
        if (kr != KERN_SUCCESS) return kr;
        unsigned prot;
        unsigned expected = AMD64_PMAP_USER | AMD64_PMAP_READ |
            ((s->prot & VM_PROT_WRITE) ? AMD64_PMAP_WRITE : 0) |
            ((s->prot & VM_PROT_EXECUTE) ? AMD64_PMAP_EXEC : 0);
        if (!amd64_pmap_extract(vm_map_pmap(map), s->addr + off, 0, &prot) || prot != expected)
            return KERN_FAILURE;
    }
    return KERN_SUCCESS;
}

static kern_return_t load(task_t task, const void *bytes, size_t size,
    vm_offset_t stack, vm_offset_t top, boolean_t startup, vm_offset_t *entry)
{
    struct image image;
    if (!task || task->map == kernel_map || !entry) return KERN_INVALID_ARGUMENT;
    kern_return_t kr = parse(bytes, size, stack, top, startup, &image);
    if (kr != KERN_SUCCESS) return kr;
    for (unsigned i = 0; i < image.count; ++i) {
        kr = map_segment(task->map, &image.loads[i], bytes);
        if (kr != KERN_SUCCESS) return kr;
    }
    struct segment stack_segment = { .addr = stack, .end = top,
        .prot = VM_PROT_READ | VM_PROT_WRITE };
    kr = map_segment(task->map, &stack_segment, bytes);
    if (kr != KERN_SUCCESS) return kr;
    if (startup) {
        /* Fixed, 16-byte-aligned initial frame within the final stack page. */
        natural_t words[MACH_STARTUP_STACK_SIZE / sizeof(natural_t)] = {
            0, 0, 0, /* argc, argv terminator, envp terminator */
            MACH_AT_PAGESZ, PAGE_SIZE,
            MACH_AT_TLS_IMAGE, image.tls.addr,
            MACH_AT_TLS_FILESZ, image.tls.filesz,
            MACH_AT_TLS_MEMSZ, image.tls.memsz,
            MACH_AT_TLS_ALIGN, image.tls.align,
            MACH_AT_NULL, 0
        };
        vm_offset_t pa = pmap_extract(vm_map_pmap(task->map), top - sizeof(words));
        if (!pa) return KERN_FAILURE;
        for (unsigned i = 0; i < sizeof(words) / sizeof(words[0]); ++i)
            ((natural_t *)pa)[i] = words[i];
    }
    *entry = image.entry;
    return KERN_SUCCESS;
}

/* The historical register-only loader remains strict about PT_TLS. */
kern_return_t amd64_elf_load(task_t task, const void *bytes, size_t size,
    vm_offset_t stack, vm_offset_t top, vm_offset_t *entry)
{
    return load(task, bytes, size, stack, top, FALSE, entry);
}

kern_return_t amd64_elf_load_startup(task_t task, const void *bytes, size_t size,
    vm_offset_t stack, vm_offset_t top, vm_offset_t *entry)
{
    return load(task, bytes, size, stack, top, TRUE, entry);
}
