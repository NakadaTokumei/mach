/* Debugger and network boundaries; original IPC scheduling is active. */
#include <kern/thread.h>
#include <kern/sched_prim.h>
#include <kern/sched.h>
#include <ipc/ipc_kmsg.h>
#include <machine/console.h>

extern _Noreturn void amd64_vm_boot_fail(const char *message);

void Debugger(const char *message)
{
    amd64_vm_boot_fail(message);
}

/* No network driver can create a network-owned message at this stage. */
void net_kmsg_put(ipc_kmsg_t kmsg)
{
    (void)kmsg;
    amd64_vm_boot_fail("network message before network initialization");
}

/* No network subsystem has been registered yet. */
void net_ast(void)
{
    amd64_vm_boot_fail("network AST before network initialization");
}
