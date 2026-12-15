/* Supervisor regression: load an ordinary image, not a kernel boot module.
 * The report capability is explicitly selected. */
#include <mach.h>
#include <mach/machine/vm_param.h>

#include "../../loader/mach_loader.h"

#define PROBE_SUCCESS_ID 6820
#define PROBE_TEXT_ADDRESS 0x40000000UL
#define PROBE_TIMEOUT_MS 5000
#define TRUNCATED_ELF_SIZE 63

extern const unsigned char loader_probe_start[];
extern const unsigned char loader_probe_end[];

static boolean_t check_protection(mach_port_t task) {
  return vm_protect(task, PROBE_TEXT_ADDRESS, AMD64_PGBYTES, FALSE,
                    VM_PROT_READ | VM_PROT_WRITE) == KERN_PROTECTION_FAILURE &&
         vm_protect(task, MACH_ELF_STACK_TOP - AMD64_PGBYTES, AMD64_PGBYTES,
                    FALSE, VM_PROT_READ | VM_PROT_EXECUTE) ==
             KERN_PROTECTION_FAILURE;
}

unsigned int loader_rpc_check(void) {
  struct mach_elf_task child = {0};
  const char *const argv[] = {"loader-probe", "argument", 0};
  const char *const envp[] = {"MACH=1", 0};
  size_t size = (size_t)(loader_probe_end - loader_probe_start);
  mach_port_t report = MACH_PORT_NULL;
  unsigned int step = 1;
  if (mach_init() || mach_port_allocate(mach_task_self(),
                                      MACH_PORT_RIGHT_RECEIVE, &report)) {
    return step;
  }
  if (mach_port_insert_right(mach_task_self(), report, report,
                             MACH_MSG_TYPE_MAKE_SEND)) {
    goto cleanup;
  }

  step = 2;
  if (mach_elf_launch(loader_probe_start, TRUNCATED_ELF_SIZE, argv, envp,
                      report, &child) != KERN_INVALID_ARGUMENT ||
      child.task || child.thread) {
    goto cleanup;
  }
  step = 3;
  if (mach_elf_launch(loader_probe_start, size, argv, envp, report, &child)) {
    goto cleanup;
  }
  step = 4;
  mach_msg_header_t result = {0};
  if (mach_msg(&result, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(result),
               report, PROBE_TIMEOUT_MS, MACH_PORT_NULL) ||
      result.msgh_id != PROBE_SUCCESS_ID ||
      result.msgh_size != sizeof(result)) {
    goto cleanup;
  }
  step = 5;
  if (!check_protection(child.task)) {
    goto cleanup;
  }
  step = 6;
  if (mach_elf_terminate(&child) || child.task || child.thread) {
    goto cleanup;
  }
  step = 0;

cleanup:
  if (child.task) {
    (void)mach_elf_terminate(&child);
  }
  if (child.thread && !child.task) {
    (void)mach_elf_release(&child);
  }
  if (mach_port_destroy(mach_task_self(), report) && !step) {
    step = 7;
  }
  return step;
}
