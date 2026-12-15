/* A fresh, SDK-style ELF. No kernel preloaded task or inherited address map. */
#include <mach.h>
#include <mach/mig_errors.h>
#include <mach/task_special_ports.h>

#include "../../crt/mach_crt.h"

#define TLS_INITIAL_VALUE 0x123456789abcdef0UL
#define DATA_INITIAL_VALUE 0x8899aabbccddeeffUL
#define BSS_WORDS 600
#define PROBE_SUCCESS_ID 6820
#define PROBE_FAILURE_ID 6821

static _Thread_local volatile unsigned long initialized = TLS_INITIAL_VALUE;
static _Thread_local volatile unsigned long zero_tls;
static volatile unsigned long zero_bss[BSS_WORDS];
static volatile unsigned long data = DATA_INITIAL_VALUE;

static boolean_t equal(const char *a, const char *b) {
  while (*a && *a == *b) {
    ++a;
    ++b;
  }
  return *a == *b;
}

static boolean_t check_startup(int argc, char **argv, char **envp) {
  return argc == 2 && argv[0] && argv[1] && !argv[2] && envp[0] &&
         !envp[1] && equal(argv[0], "loader-probe") &&
         equal(argv[1], "argument") && equal(envp[0], "MACH=1") &&
         !mach_startup_port && initialized == TLS_INITIAL_VALUE &&
         !zero_tls && data == DATA_INITIAL_VALUE;
}

static boolean_t check_runtime(void) {
  boolean_t ok = TRUE;
  for (unsigned i = 0; i < BSS_WORDS; ++i) {
    if (zero_bss[i]) {
      ok = FALSE;
    }
  }
  zero_bss[BSS_WORDS - 1] = 42;
  zero_tls = 23;
  vm_statistics_data_t stat;
  if (vm_statistics(mach_task_self(), &stat) ||
      (vm_size_t)stat.pagesize != vm_page_size || zero_tls != 23 ||
      zero_bss[BSS_WORDS - 1] != 42) {
    ok = FALSE;
  }
  return ok;
}

int main(int argc, char **argv, char **envp) {
  mach_port_t report;
  if (task_get_bootstrap_port(mach_task_self(), &report) ||
      !MACH_PORT_VALID(report)) {
    return 1;
  }
  boolean_t startup_ok = check_startup(argc, argv, envp);
  boolean_t runtime_ok = check_runtime();
  mach_msg_header_t msg = {0};
  msg.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
  msg.msgh_remote_port = report;
  msg.msgh_size = sizeof(msg);
  msg.msgh_id = startup_ok && runtime_ok ? PROBE_SUCCESS_ID : PROBE_FAILURE_ID;
  if (mach_msg_send(&msg)) {
    return 2;
  }

  /* Stay alive for the parent's protection and termination checks. */
  mach_port_t wait = mach_reply_port();
  for (;;) {
    (void)mach_msg(&msg, MACH_RCV_MSG, 0, sizeof(msg), wait, 0, MACH_PORT_NULL);
  }
}
