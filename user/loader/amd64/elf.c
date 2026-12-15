/* Static ELF64 validation derived from kernel/amd64/user_elf.c.
 * All address-space changes below use public Mach RPCs. */
#include "../mach_loader.h"

#include <mach.h>
#include <mach/machine/startup.h>
#include <mach/machine/vm_param.h>
#include <mach/task_special_ports.h>
#include <stdint.h>

#define PAGE_SIZE AMD64_PGBYTES
#define ELF_HEADER_SIZE 64
#define ELF_PHDR_SIZE 56
#define ELF_MAX_PHDR 16
#define ELF_MAX_MEMORY (64UL * 1024 * 1024)
#define ELF_MAGIC 0x464c457fU
#define ELF_CLASS_64 2
#define ELF_DATA_LSB 1
#define ELF_VERSION 1
#define ELF_TYPE_EXEC 2
#define ELF_MACHINE_AMD64 62
#define PT_NULL 0
#define PT_LOAD 1
#define PT_NOTE 4
#define PT_PHDR 6
#define PT_TLS 7
#define PT_GNU_STACK 0x6474e551U
#define PF_X 1
#define PF_W 2
#define PF_R 4
#define AMD64_USER_CODE_SELECTOR 0x23
#define AMD64_USER_DATA_SELECTOR 0x1b
#define AMD64_INITIAL_RFLAGS 0x202
#define STACK_ALIGNMENT 16

struct program_header {
  uint32_t type;
  uint32_t flags;
  uint64_t offset;
  uint64_t address;
  uint64_t file_size;
  uint64_t memory_size;
  uint64_t alignment;
};

struct segment {
  uint64_t address;
  uint64_t offset;
  uint64_t file_size;
  uint64_t memory_size;
  uint64_t end;
  vm_prot_t protection;
};

struct tls_template {
  uint64_t address;
  uint64_t offset;
  uint64_t file_size;
  uint64_t memory_size;
  uint64_t alignment;
};

struct image {
  struct segment loads[ELF_MAX_PHDR];
  unsigned count;
  vm_offset_t entry;
  struct tls_template tls;
  boolean_t tls_seen;
};

/* ELF fields are decoded explicitly: input need not be naturally aligned. */
static uint64_t read_le(const unsigned char *bytes, unsigned count) {
  uint64_t value = 0;
  for (unsigned i = 0; i < count; ++i) {
    value |= (uint64_t)bytes[i] << (8 * i);
  }
  return value;
}

static struct program_header read_phdr(const unsigned char *bytes) {
  return (struct program_header){
      .type = read_le(bytes, 4),
      .flags = read_le(bytes + 4, 4),
      .offset = read_le(bytes + 8, 8),
      .address = read_le(bytes + 16, 8),
      .file_size = read_le(bytes + 32, 8),
      .memory_size = read_le(bytes + 40, 8),
      .alignment = read_le(bytes + 48, 8),
  };
}

static boolean_t is_power_of_two(uint64_t value) {
  return value && !(value & (value - 1));
}

static boolean_t file_range_valid(const struct program_header *header,
                                  size_t size) {
  return header->file_size <= header->memory_size &&
         header->offset <= size &&
         header->file_size <= size - header->offset;
}

static boolean_t user_range_valid(const struct program_header *header) {
  return header->address >= VM_MIN_ADDRESS &&
         header->address < VM_MAX_ADDRESS &&
         header->memory_size <= VM_MAX_ADDRESS - header->address;
}

static boolean_t valid_elf_header(const unsigned char *bytes, size_t size) {
  return bytes && size >= ELF_HEADER_SIZE &&
         read_le(bytes, 4) == ELF_MAGIC && bytes[4] == ELF_CLASS_64 &&
         bytes[5] == ELF_DATA_LSB && bytes[6] == ELF_VERSION &&
         read_le(bytes + 16, 2) == ELF_TYPE_EXEC &&
         read_le(bytes + 18, 2) == ELF_MACHINE_AMD64 &&
         read_le(bytes + 20, 4) == ELF_VERSION &&
         read_le(bytes + 52, 2) == ELF_HEADER_SIZE &&
         read_le(bytes + 54, 2) == ELF_PHDR_SIZE;
}

static kern_return_t parse_tls(const struct program_header *header,
                               size_t size, struct image *image) {
  if (image->tls_seen) {
    return KERN_INVALID_ARGUMENT;
  }
  image->tls_seen = TRUE;

  /* Static linker scripts can emit an empty PT_TLS without TLS variables. */
  if (!header->file_size && !header->memory_size && header->flags == PF_R) {
    return KERN_SUCCESS;
  }

  /* Variant II requires a zero first-byte offset and a bounded template. */
  if (!header->memory_size || header->memory_size > MACH_TLS_MAX_SIZE ||
      !file_range_valid(header, size) || !user_range_valid(header) ||
      !is_power_of_two(header->alignment) ||
      header->alignment > MACH_TLS_MAX_ALIGN ||
      ((header->address | header->offset) & (header->alignment - 1)) ||
      header->flags != PF_R) {
    return KERN_INVALID_ARGUMENT;
  }

  image->tls = (struct tls_template){
      .address = header->address,
      .offset = header->offset,
      .file_size = header->file_size,
      .memory_size = header->memory_size,
      .alignment = header->alignment,
  };
  return KERN_SUCCESS;
}

static boolean_t overlaps(uint64_t start, uint64_t end,
                          uint64_t other_start, uint64_t other_end) {
  return start < other_end && end > other_start;
}

static kern_return_t parse_load(const struct program_header *header,
                                size_t size, vm_offset_t stack,
                                vm_offset_t top, uint64_t *total,
                                struct image *image) {
  uint32_t flags = header->flags;
  uint64_t alignment = header->alignment;
  if ((flags & ~(PF_R | PF_W | PF_X)) || !(flags & PF_R) ||
      ((flags & PF_W) && (flags & PF_X)) || !header->memory_size ||
      !file_range_valid(header, size) || !user_range_valid(header) ||
      ((header->address | header->offset) & (PAGE_SIZE - 1))) {
    return KERN_INVALID_ARGUMENT;
  }
  if (alignment > 1 &&
      (!is_power_of_two(alignment) ||
       ((header->address ^ header->offset) & (alignment - 1)))) {
    return KERN_INVALID_ARGUMENT;
  }

  uint64_t end = amd64_round_page(header->address + header->memory_size);
  uint64_t span = end - header->address;
  if (end > VM_MAX_ADDRESS ||
      overlaps(header->address, end, stack - PAGE_SIZE, top) ||
      span > ELF_MAX_MEMORY - *total) {
    return KERN_INVALID_ADDRESS;
  }
  for (unsigned i = 0; i < image->count; ++i) {
    const struct segment *other = &image->loads[i];
    if (overlaps(header->address, end, other->address, other->end)) {
      return KERN_INVALID_ADDRESS;
    }
  }

  vm_prot_t protection = VM_PROT_READ;
  if (flags & PF_W) {
    protection |= VM_PROT_WRITE;
  }
  if (flags & PF_X) {
    protection |= VM_PROT_EXECUTE;
  }
  image->loads[image->count++] = (struct segment){
      .address = header->address,
      .offset = header->offset,
      .file_size = header->file_size,
      .memory_size = header->memory_size,
      .end = end,
      .protection = protection,
  };
  *total += span;
  return KERN_SUCCESS;
}

static boolean_t tls_is_contained(const struct image *image) {
  const struct tls_template *tls = &image->tls;
  if (!tls->memory_size) {
    return TRUE;
  }
  for (unsigned i = 0; i < image->count; ++i) {
    const struct segment *segment = &image->loads[i];
    if ((segment->protection & VM_PROT_EXECUTE) ||
        tls->address < segment->address) {
      continue;
    }
    uint64_t delta = tls->address - segment->address;
    if (delta > segment->memory_size ||
        tls->memory_size > segment->memory_size - delta) {
      continue;
    }
    /* Initialized TLS must use the same LOAD bytes; TBSS has none. */
    if (!tls->file_size ||
        (delta <= segment->file_size &&
         tls->file_size <= segment->file_size - delta &&
         tls->offset == segment->offset + delta)) {
      return TRUE;
    }
  }
  return FALSE;
}

static boolean_t entry_is_executable(const struct image *image) {
  for (unsigned i = 0; i < image->count; ++i) {
    const struct segment *segment = &image->loads[i];
    if ((segment->protection & VM_PROT_EXECUTE) &&
        image->entry >= segment->address &&
        image->entry - segment->address < segment->file_size) {
      return TRUE;
    }
  }
  return FALSE;
}

static kern_return_t parse_image(const unsigned char *bytes, size_t size,
                                 vm_offset_t stack, vm_offset_t top,
                                 struct image *image) {
  if (!valid_elf_header(bytes, size)) {
    return KERN_INVALID_ARGUMENT;
  }
  if (stack < VM_MIN_ADDRESS + PAGE_SIZE || top > VM_MAX_ADDRESS ||
      stack >= top || ((stack | top) & (PAGE_SIZE - 1)) ||
      top - stack > ELF_MAX_MEMORY) {
    return KERN_INVALID_ADDRESS;
  }
  uint64_t phoff = read_le(bytes + 32, 8);
  unsigned phnum = read_le(bytes + 56, 2);
  if (!phnum || phnum > ELF_MAX_PHDR || phoff < ELF_HEADER_SIZE ||
      phoff > size || phnum > (size - phoff) / ELF_PHDR_SIZE) {
    return KERN_INVALID_ARGUMENT;
  }

  *image = (struct image){0};
  image->entry = read_le(bytes + 24, 8);
  uint64_t total = top - stack;
  for (unsigned i = 0; i < phnum; ++i) {
    struct program_header header = read_phdr(bytes + phoff + i * ELF_PHDR_SIZE);
    kern_return_t kr;
    switch (header.type) {
      case PT_LOAD:
        kr = parse_load(&header, size, stack, top, &total, image);
        break;
      case PT_TLS:
        kr = parse_tls(&header, size, image);
        break;
      case PT_NULL:
      case PT_NOTE:
      case PT_PHDR:
        continue;
      case PT_GNU_STACK:
        if (!(header.flags & PF_X)) {
          continue;
        }
        return KERN_INVALID_ARGUMENT;
      default:
        /* No interpreter, dynamic linker or unknown segment semantics. */
        return KERN_INVALID_ARGUMENT;
    }
    if (kr != KERN_SUCCESS) {
      return kr;
    }
  }
  if (!tls_is_contained(image) || !entry_is_executable(image)) {
    return KERN_INVALID_ARGUMENT;
  }
  return KERN_SUCCESS;
}

static void clear_page(unsigned char *page) {
  for (size_t i = 0; i < PAGE_SIZE; ++i) {
    page[i] = 0;
  }
}

static kern_return_t copy_strings(unsigned char *page,
                                  const char *const strings[],
                                  natural_t addresses[], unsigned *count,
                                  size_t *cursor) {
  *count = 0;
  if (!strings) {
    return KERN_SUCCESS;
  }
  for (unsigned i = 0; strings[i]; ++i) {
    if (i == MACH_ELF_MAX_ARGS) {
      return KERN_INVALID_ARGUMENT;
    }
    size_t length = 0;
    while (length < *cursor && strings[i][length]) {
      ++length;
    }
    if (length == *cursor) {
      return KERN_NO_SPACE;
    }
    *cursor -= length + 1;
    for (size_t j = 0; j <= length; ++j) {
      page[*cursor + j] = strings[i][j];
    }
    addresses[i] = MACH_ELF_STACK_TOP - PAGE_SIZE + *cursor;
    ++*count;
  }
  return KERN_SUCCESS;
}

/* Only the top page needs contents. Other stack pages remain demand-zero. */
static kern_return_t build_stack_page(unsigned char *page,
                                      const struct image *image,
                                      const char *const argv[],
                                      const char *const envp[],
                                      vm_offset_t *sp) {
  natural_t argument_addresses[MACH_ELF_MAX_ARGS];
  natural_t environment_addresses[MACH_ELF_MAX_ARGS];
  unsigned argc, envc;
  size_t cursor = PAGE_SIZE;
  clear_page(page);

  kern_return_t kr = copy_strings(page, argv, argument_addresses, &argc,
                                  &cursor);
  if (kr != KERN_SUCCESS) {
    return kr;
  }
  kr = copy_strings(page, envp, environment_addresses, &envc, &cursor);
  if (kr != KERN_SUCCESS) {
    return kr;
  }

  const natural_t aux[] = {
      MACH_AT_PAGESZ, PAGE_SIZE,
      MACH_AT_TLS_IMAGE, image->tls.address,
      MACH_AT_TLS_FILESZ, image->tls.file_size,
      MACH_AT_TLS_MEMSZ, image->tls.memory_size,
      MACH_AT_TLS_ALIGN, image->tls.alignment,
      MACH_AT_NULL, 0,
  };
  size_t words = 3 + argc + envc + sizeof(aux) / sizeof(aux[0]);
  size_t vector_size = words * sizeof(natural_t);
  if (cursor < vector_size) {
    return KERN_NO_SPACE;
  }
  cursor = (cursor - vector_size) & ~(size_t)(STACK_ALIGNMENT - 1);
  natural_t *output = (natural_t *)(page + cursor);
  *output++ = argc;
  for (unsigned i = 0; i < argc; ++i) {
    *output++ = argument_addresses[i];
  }
  *output++ = 0;
  for (unsigned i = 0; i < envc; ++i) {
    *output++ = environment_addresses[i];
  }
  *output++ = 0;
  for (unsigned i = 0; i < sizeof(aux) / sizeof(aux[0]); ++i) {
    *output++ = aux[i];
  }
  *sp = MACH_ELF_STACK_TOP - PAGE_SIZE + cursor;
  return KERN_SUCCESS;
}

static kern_return_t map_segment(mach_port_t task,
                                 const struct segment *segment,
                                 const unsigned char *bytes,
                                 unsigned char *page) {
  vm_offset_t address = segment->address;
  vm_size_t span = segment->end - segment->address;
  kern_return_t kr = vm_allocate(task, &address, span, FALSE);
  if (kr != KERN_SUCCESS) {
    return kr;
  }
  if (address != segment->address) {
    return KERN_INVALID_ADDRESS;
  }

  /* The synchronous page-sized OOL RPC preserves COW when page is reused. */
  for (vm_size_t offset = 0; offset < segment->file_size; offset += PAGE_SIZE) {
    for (vm_size_t i = 0; i < PAGE_SIZE; ++i) {
      page[i] = offset + i < segment->file_size
                    ? bytes[segment->offset + offset + i]
                    : 0;
    }
    kr = vm_write(task, address + offset, (vm_offset_t)page, PAGE_SIZE);
    if (kr != KERN_SUCCESS) {
      return kr;
    }
  }

  /* Tighten both current and maximum permissions before starting a thread. */
  kr = vm_protect(task, address, span, FALSE, segment->protection);
  if (kr != KERN_SUCCESS) {
    return kr;
  }
  return vm_protect(task, address, span, TRUE, segment->protection);
}

static kern_return_t map_stack(mach_port_t task, vm_offset_t stack,
                               unsigned char *page,
                               const struct image *image,
                               const char *const argv[],
                               const char *const envp[], vm_offset_t *sp) {
  vm_offset_t base = stack;
  kern_return_t kr = vm_allocate(task, &base, MACH_ELF_STACK_SIZE, FALSE);
  if (kr != KERN_SUCCESS) {
    return kr;
  }
  if (base != stack) {
    return KERN_INVALID_ADDRESS;
  }
  kr = build_stack_page(page, image, argv, envp, sp);
  if (kr != KERN_SUCCESS) {
    return kr;
  }
  kr = vm_write(task, MACH_ELF_STACK_TOP - PAGE_SIZE, (vm_offset_t)page,
                PAGE_SIZE);
  if (kr != KERN_SUCCESS) {
    return kr;
  }
  return vm_protect(task, stack, MACH_ELF_STACK_SIZE, TRUE,
                    VM_PROT_READ | VM_PROT_WRITE);
}

static kern_return_t start_thread(struct mach_elf_task *child,
                                  vm_offset_t entry, vm_offset_t sp) {
  kern_return_t kr = thread_create(child->task, &child->thread);
  if (kr != KERN_SUCCESS) {
    return kr;
  }
  struct amd64_thread_state state = {
      .rip = entry,
      .rsp = sp,
      .cs = AMD64_USER_CODE_SELECTOR,
      .ss = AMD64_USER_DATA_SELECTOR,
      .rflags = AMD64_INITIAL_RFLAGS,
  };
  kr = thread_set_state(child->thread, AMD64_THREAD_STATE,
                        (thread_state_t)&state, AMD64_THREAD_STATE_COUNT);
  if (kr != KERN_SUCCESS) {
    return kr;
  }
  return thread_resume(child->thread);
}

kern_return_t mach_elf_release(struct mach_elf_task *child) {
  if (!child) {
    return KERN_INVALID_ARGUMENT;
  }
  kern_return_t result = KERN_SUCCESS;
  if (MACH_PORT_VALID(child->thread)) {
    result = mach_port_deallocate(mach_task_self(), child->thread);
    if (result == KERN_SUCCESS) {
      child->thread = MACH_PORT_NULL;
    }
  }
  if (MACH_PORT_VALID(child->task)) {
    kern_return_t kr = mach_port_deallocate(mach_task_self(), child->task);
    if (kr == KERN_SUCCESS) {
      child->task = MACH_PORT_NULL;
    }
    if (result == KERN_SUCCESS) {
      result = kr;
    }
  }
  return result;
}

kern_return_t mach_elf_terminate(struct mach_elf_task *child) {
  if (!child || !MACH_PORT_VALID(child->task)) {
    return KERN_INVALID_ARGUMENT;
  }
  kern_return_t kr = task_terminate(child->task);
  if (kr != KERN_SUCCESS) {
    return kr;
  }
  return mach_elf_release(child);
}

kern_return_t mach_elf_launch(const void *bytes, size_t size,
                              const char *const argv[],
                              const char *const envp[], mach_port_t bootstrap,
                              struct mach_elf_task *out) {
  if (!out) {
    return KERN_INVALID_ARGUMENT;
  }
  *out = (struct mach_elf_task){0};
  if (size > MACH_ELF_MAX_IMAGE || bootstrap == MACH_PORT_DEAD) {
    return KERN_INVALID_ARGUMENT;
  }

  const vm_offset_t stack = MACH_ELF_STACK_TOP - MACH_ELF_STACK_SIZE;
  struct image image;
  kern_return_t kr =
      parse_image(bytes, size, stack, MACH_ELF_STACK_TOP, &image);
  if (kr != KERN_SUCCESS) {
    return kr;
  }
  kr = mach_init();
  if (kr != KERN_SUCCESS) {
    return kr;
  }
  if (vm_page_size != PAGE_SIZE) {
    return KERN_FAILURE;
  }

  vm_offset_t scratch = 0;
  vm_offset_t sp;
  kr = vm_allocate(mach_task_self(), &scratch, PAGE_SIZE, TRUE);
  if (kr != KERN_SUCCESS) {
    return kr;
  }
  unsigned char *page = (unsigned char *)scratch;

  /* Check arguments before creating a child. Segment writes reuse page. */
  kr = build_stack_page(page, &image, argv, envp, &sp);
  if (kr != KERN_SUCCESS) {
    goto cleanup;
  }
  kr = task_create(mach_task_self(), FALSE, &out->task);
  if (kr != KERN_SUCCESS) {
    goto cleanup;
  }
  kr = task_set_bootstrap_port(out->task, bootstrap);
  if (kr != KERN_SUCCESS) {
    goto cleanup;
  }
  for (unsigned i = 0; i < image.count; ++i) {
    kr = map_segment(out->task, &image.loads[i], bytes, page);
    if (kr != KERN_SUCCESS) {
      goto cleanup;
    }
  }
  kr = map_stack(out->task, stack, page, &image, argv, envp, &sp);
  if (kr != KERN_SUCCESS) {
    goto cleanup;
  }

  /* Drop the local staging mapping before the child can run. */
  kr = vm_deallocate(mach_task_self(), scratch, PAGE_SIZE);
  if (kr != KERN_SUCCESS) {
    goto cleanup;
  }
  scratch = 0;
  kr = start_thread(out, image.entry, sp);

cleanup:
  if (scratch) {
    (void)vm_deallocate(mach_task_self(), scratch, PAGE_SIZE);
  }
  if (kr != KERN_SUCCESS && MACH_PORT_VALID(out->task)) {
    /* Keep residual handles in out if rollback itself fails. */
    (void)mach_elf_terminate(out);
  }
  return kr;
}
