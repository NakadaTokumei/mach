/* Link the actual freestanding loader; mock only Mach RPCs. */
#include <mach.h>
#include <mach/machine/startup.h>
#include <mach/machine/vm_param.h>
#include <mach/task_special_ports.h>
#include <mach/thread_status.h>
#include <stdint.h>

#include "../../user/loader/mach_loader.h"

#define CHECK(x)         \
  do {                   \
    if (!(x)) {          \
      return __LINE__;   \
    }                    \
  } while (0)

#define PAGE 4096UL
#define TEXT 0x40000000UL
#define DATA 0x40002000UL
#define STACK (MACH_ELF_STACK_TOP - MACH_ELF_STACK_SIZE)
#define PARENT_TASK 11
#define CHILD_TASK 22
#define CHILD_THREAD 33
#define BOOTSTRAP_PORT 44

mach_port_t mach_task_self_ = PARENT_TASK;
vm_size_t vm_page_size = PAGE;
static _Alignas(PAGE) unsigned char scratch[PAGE];
static unsigned char text[PAGE * 2];
static unsigned char data[PAGE * 2];
static unsigned char stack[MACH_ELF_STACK_SIZE];
static unsigned char fixture[PAGE * 3 + 64];
static unsigned calls, fail_at, created, terminated;
static unsigned dropped, allocs, frees, resumed;
static boolean_t alive, started, fail_terminate, has_scratch;
static mach_port_t bootstrap_port;
static struct amd64_thread_state initial;

struct mapping {
  vm_offset_t addr;
  vm_size_t span;
  vm_prot_t current;
  vm_prot_t max;
  unsigned char *bytes;
};

static struct mapping maps[3];
static unsigned map_count;

static kern_return_t attempt(void) {
  ++calls;
  return calls == fail_at ? KERN_RESOURCE_SHORTAGE : KERN_SUCCESS;
}

static void reset(void) {
  calls = fail_at = created = terminated = 0;
  dropped = allocs = frees = resumed = map_count = 0;
  alive = started = fail_terminate = has_scratch = FALSE;
  bootstrap_port = MACH_PORT_DEAD;
  initial = (struct amd64_thread_state){0};
}

static struct mapping *find(vm_offset_t addr, vm_size_t size) {
  for (unsigned i = 0; i < map_count; ++i) {
    if (addr >= maps[i].addr && addr - maps[i].addr <= maps[i].span &&
        size <= maps[i].span - (addr - maps[i].addr)) {
      return &maps[i];
    }
  }
  return 0;
}

int mach_init(void) {
  return KERN_SUCCESS;
}

kern_return_t vm_allocate(mach_port_t task, vm_offset_t *addr, vm_size_t size,
                          boolean_t anywhere) {
  kern_return_t kr = attempt();
  if (kr) {
    return kr;
  }
  if (task == PARENT_TASK && anywhere && size == PAGE && !has_scratch) {
    *addr = (vm_offset_t)scratch;
    has_scratch = TRUE;
    ++allocs;
    return 0;
  }
  if (task != CHILD_TASK || !alive || anywhere || started || map_count >= 3) {
    return KERN_INVALID_ARGUMENT;
  }
  unsigned char *bytes = 0;
  if (*addr == TEXT && size == sizeof(text)) {
    bytes = text;
  }
  if (*addr == DATA && size == sizeof(data)) {
    bytes = data;
  }
  if (*addr == STACK && size == sizeof(stack)) {
    bytes = stack;
  }
  if (!bytes) {
    return KERN_INVALID_ADDRESS;
  }
  for (vm_size_t i = 0; i < size; ++i) {
    bytes[i] = 0;
  }
  maps[map_count++] = (struct mapping){
      .addr = *addr,
      .span = size,
      .current = VM_PROT_READ | VM_PROT_WRITE,
      .max = VM_PROT_ALL,
      .bytes = bytes,
  };
  return 0;
}

kern_return_t vm_deallocate(mach_port_t task, vm_offset_t addr,
                            vm_size_t size) {
  if (task != PARENT_TASK || addr != (vm_offset_t)scratch || size != PAGE ||
      !has_scratch) {
    return KERN_INVALID_ARGUMENT;
  }
  has_scratch = FALSE;
  ++frees;
  return 0;
}

kern_return_t vm_write(mach_port_t task, vm_offset_t addr, vm_offset_t source,
                       mach_msg_type_number_t count) {
  kern_return_t kr = attempt();
  if (kr) {
    return kr;
  }
  struct mapping *m = find(addr, count);
  if (task != CHILD_TASK || !alive || started || !has_scratch ||
      source != (vm_offset_t)scratch || count != PAGE ||
      (addr & (PAGE - 1)) || !m ||
      m->current != (VM_PROT_READ | VM_PROT_WRITE)) {
    return KERN_INVALID_ARGUMENT;
  }
  for (unsigned i = 0; i < PAGE; ++i) {
    m->bytes[addr - m->addr + i] = scratch[i];
  }
  return 0;
}

kern_return_t vm_protect(mach_port_t task, vm_offset_t addr, vm_size_t size,
                         boolean_t maximum, vm_prot_t prot) {
  kern_return_t kr = attempt();
  if (kr) {
    return kr;
  }
  struct mapping *m = find(addr, size);
  if (task != CHILD_TASK || !alive || started || !m || m->addr != addr ||
      m->span != size ||
      ((prot & VM_PROT_WRITE) && (prot & VM_PROT_EXECUTE)) ||
      (prot & ~m->max)) {
    return KERN_INVALID_ARGUMENT;
  }
  if (maximum) {
    m->max = prot;
    m->current &= prot;
  } else {
    m->current = prot;
  }
  return 0;
}

kern_return_t task_create(mach_port_t parent, boolean_t inherit,
                          mach_port_t *child) {
  kern_return_t kr = attempt();
  if (kr) {
    return kr;
  }
  if (parent != PARENT_TASK || inherit || alive) {
    return KERN_INVALID_ARGUMENT;
  }
  *child = CHILD_TASK;
  alive = TRUE;
  ++created;
  return 0;
}

kern_return_t task_set_special_port(mach_port_t task, int which,
                                    mach_port_t port) {
  kern_return_t kr = attempt();
  if (kr) {
    return kr;
  }
  if (task != CHILD_TASK || !alive || started || which != TASK_BOOTSTRAP_PORT) {
    return KERN_INVALID_ARGUMENT;
  }
  bootstrap_port = port;
  return 0;
}

kern_return_t thread_create(mach_port_t task, mach_port_t *thread) {
  kern_return_t kr = attempt();
  if (kr) {
    return kr;
  }
  if (task != CHILD_TASK || !alive || map_count != 3) {
    return KERN_INVALID_ARGUMENT;
  }
  *thread = CHILD_THREAD;
  return 0;
}

kern_return_t thread_set_state(mach_port_t thread, int flavor,
                               thread_state_t state,
                               mach_msg_type_number_t count) {
  kern_return_t kr = attempt();
  if (kr) {
    return kr;
  }
  if (thread != CHILD_THREAD || flavor != AMD64_THREAD_STATE ||
      count != AMD64_THREAD_STATE_COUNT || started) {
    return KERN_INVALID_ARGUMENT;
  }
  initial = *(struct amd64_thread_state *)state;
  return 0;
}

kern_return_t thread_resume(mach_port_t thread) {
  kern_return_t kr = attempt();
  if (kr) {
    return kr;
  }
  if (thread != CHILD_THREAD || initial.rip != TEXT || started ||
      bootstrap_port == MACH_PORT_DEAD) {
    return KERN_INVALID_ARGUMENT;
  }
  started = TRUE;
  ++resumed;
  return 0;
}

kern_return_t task_terminate(mach_port_t task) {
  if (task != CHILD_TASK || !alive || fail_terminate) {
    return KERN_FAILURE;
  }
  alive = started = FALSE;
  ++terminated;
  return 0;
}

kern_return_t mach_port_deallocate(mach_port_t task, mach_port_t right) {
  if (task != PARENT_TASK || alive || (right != CHILD_TASK &&
      right != CHILD_THREAD)) {
    return KERN_INVALID_ARGUMENT;
  }
  ++dropped;
  return 0;
}

static void word(unsigned char *p, uint64_t v, unsigned n) {
  for (unsigned i = 0; i < n; ++i) {
    p[i] = v >> (8 * i);
  }
}

static void phdr(unsigned char *p, unsigned type, unsigned flags, uint64_t off,
                 uint64_t va, uint64_t filesz, uint64_t memsz, uint64_t align) {
  word(p, type, 4);
  word(p + 4, flags, 4);
  word(p + 8, off, 8);
  word(p + 16, va, 8);
  word(p + 32, filesz, 8);
  word(p + 40, memsz, 8);
  word(p + 48, align, 8);
}

static void make_image(void) {
  for (unsigned i = 0; i < sizeof(fixture); ++i) {
    fixture[i] = 0;
  }
  word(fixture, 0x464c457f, 4);
  fixture[4] = 2;
  fixture[5] = 1;
  fixture[6] = 1;
  word(fixture + 16, 2, 2);
  word(fixture + 18, 62, 2);
  word(fixture + 20, 1, 4);
  word(fixture + 24, TEXT, 8);
  word(fixture + 32, 64, 8);
  word(fixture + 52, 64, 2);
  word(fixture + 54, 56, 2);
  word(fixture + 56, 3, 2);
  phdr(fixture + 64, 1, 5, PAGE, TEXT, PAGE + 1, PAGE + 1, PAGE);
  /* One initialized page and demand-zero BSS extending to a second page. */
  phdr(fixture + 120, 1, 6, 3 * PAGE, DATA, 64, PAGE + 16, PAGE);
  phdr(fixture + 176, 7, 4, 3 * PAGE, DATA, 8, 16, 16);
  fixture[PAGE] = 0x90;
  fixture[2 * PAGE] = 0x55;
  fixture[3 * PAGE] = 0xaa;
}

static boolean_t equal(const char *a, const char *b) {
  while (*a && *a == *b) {
    ++a;
    ++b;
  }
  return *a == *b;
}

static const char *stack_string(natural_t addr) {
  if (addr < STACK || addr >= MACH_ELF_STACK_TOP) {
    return "bad pointer";
  }
  return (const char *)stack + addr - STACK;
}

static const char *const av[] = {"test", "arg", 0};
static const char *const ev[] = {"X=1", 0};

static int check_layout(unsigned *success_calls) {
  struct mach_elf_task child;
  reset();
  make_image();
  CHECK(!mach_elf_launch(fixture, sizeof(fixture), av, ev,
        BOOTSTRAP_PORT, &child));
  *success_calls = calls;
  CHECK(created == 1 && resumed == 1 && frees == 1 && !has_scratch &&
      child.task == CHILD_TASK && child.thread == CHILD_THREAD);
  CHECK(bootstrap_port == BOOTSTRAP_PORT && initial.rip == TEXT &&
      !(initial.rsp & 15) && !initial.rdi);
  CHECK(map_count == 3 && maps[0].max == (VM_PROT_READ | VM_PROT_EXECUTE) &&
      maps[0].current == maps[0].max);
  CHECK(maps[1].max == (VM_PROT_READ | VM_PROT_WRITE) &&
      maps[1].current == maps[1].max && maps[2].max == maps[1].max);
  CHECK(!find(STACK - PAGE, PAGE) && text[0] == 0x90 && text[PAGE] == 0x55 &&
      data[0] == 0xaa);
  for (unsigned i = PAGE + 1; i < sizeof(text); ++i) {
    CHECK(!text[i]);
  }
  for (unsigned i = 64; i < sizeof(data); ++i) {
    CHECK(!data[i]);
  }
  natural_t *sp = (natural_t *)(stack + initial.rsp - STACK);
  CHECK(sp[0] == 2 && equal(stack_string(sp[1]), "test") &&
      equal(stack_string(sp[2]), "arg") && !sp[3]);
  CHECK(equal(stack_string(sp[4]), "X=1") && !sp[5]);
  const natural_t aux[] = {
      MACH_AT_PAGESZ, PAGE,
      MACH_AT_TLS_IMAGE, DATA,
      MACH_AT_TLS_FILESZ, 8,
      MACH_AT_TLS_MEMSZ, 16,
      MACH_AT_TLS_ALIGN, 16,
      MACH_AT_NULL, 0,
  };
  for (unsigned i = 0; i < sizeof(aux) / sizeof(aux[0]); ++i) {
    CHECK(sp[6 + i] == aux[i]);
  }
  CHECK(!mach_elf_terminate(&child) && !child.task && !child.thread &&
      terminated == 1 && dropped == 2);
  return 0;
}

static int check_rollback(unsigned success_calls) {
  struct mach_elf_task child;
  /* Every fallible setup RPC is injected once, including thread_resume. */
  for (unsigned fail = 1; fail <= success_calls; ++fail) {
    reset();
    fail_at = fail;
    CHECK(mach_elf_launch(fixture, sizeof(fixture), av, ev,
          BOOTSTRAP_PORT, &child) ==
        KERN_RESOURCE_SHORTAGE);
    CHECK(!child.task && !child.thread && !alive && !has_scratch &&
        allocs == frees && created == terminated && !resumed);
  }
  reset();
  fail_at = success_calls;
  fail_terminate = TRUE;
  CHECK(mach_elf_launch(fixture, sizeof(fixture), av, ev,
        BOOTSTRAP_PORT, &child) ==
        KERN_RESOURCE_SHORTAGE);
  CHECK(child.task == CHILD_TASK && child.thread == CHILD_THREAD && alive &&
      !has_scratch);
  fail_terminate = FALSE;
  CHECK(!mach_elf_terminate(&child));
  return 0;
}

static int check_empty_arguments(void) {
  struct mach_elf_task child;
  reset();
  CHECK(!mach_elf_launch(fixture, sizeof(fixture), 0, 0, MACH_PORT_NULL,
                         &child));
  CHECK(bootstrap_port == MACH_PORT_NULL &&
      !*(natural_t *)(stack + initial.rsp - STACK));
  CHECK(!mach_elf_terminate(&child));
  return 0;
}

static int check_invalid_images(void) {
  struct mach_elf_task child;
  reset();
  CHECK(mach_elf_launch(fixture, 63, av, ev, BOOTSTRAP_PORT, &child) ==
        KERN_INVALID_ARGUMENT && !calls);
  // Reject a writable and executable segment.
  fixture[68] = 7;
  CHECK(mach_elf_launch(fixture, sizeof(fixture), av, ev,
        BOOTSTRAP_PORT, &child) &&
      !calls);
  make_image();
  // Reject overlapping load segments.
  word(fixture + 136, TEXT, 8);
  CHECK(mach_elf_launch(fixture, sizeof(fixture), av, ev,
        BOOTSTRAP_PORT, &child) &&
      !calls);
  make_image();
  // Reject a segment overlapping the stack guard.
  word(fixture + 136, STACK - PAGE, 8);
  CHECK(mach_elf_launch(fixture, sizeof(fixture), av, ev,
        BOOTSTRAP_PORT, &child) &&
      !calls);
  make_image();
  // Reject PT_INTERP and invalid TLS alignment.
  fixture[176] = 3;
  CHECK(mach_elf_launch(fixture, sizeof(fixture), av, ev,
        BOOTSTRAP_PORT, &child) &&
      !calls);
  make_image();
  word(fixture + 224, 3, 8);
  CHECK(mach_elf_launch(fixture, sizeof(fixture), av, ev,
        BOOTSTRAP_PORT, &child) &&
      !calls);
  make_image();
  // Reject an entry point outside executable bytes.
  word(fixture + 24, DATA, 8);
  CHECK(mach_elf_launch(fixture, sizeof(fixture), av, ev,
        BOOTSTRAP_PORT, &child) &&
      !calls);
  make_image();
  CHECK(mach_elf_launch(fixture, sizeof(fixture) - 64, av, ev,
        BOOTSTRAP_PORT, &child) &&
      !calls);
  // Reject excess arguments before creating the child.
  const char *many[MACH_ELF_MAX_ARGS + 2];
  for (unsigned i = 0; i <= MACH_ELF_MAX_ARGS; ++i) {
    many[i] = "x";
  }
  many[MACH_ELF_MAX_ARGS + 1] = 0;
  make_image();
  CHECK(mach_elf_launch(fixture, sizeof(fixture), many, ev,
        BOOTSTRAP_PORT, &child) &&
      !created && allocs == frees);
  return 0;
}

int main(void) {
  unsigned success_calls;
  int result = check_layout(&success_calls);
  if (!result) {
    result = check_rollback(success_calls);
  }
  if (!result) {
    result = check_empty_arguments();
  }
  if (!result) {
    result = check_invalid_images();
  }
  return result ? (result - 1) % 255 + 1 : 0;
}
