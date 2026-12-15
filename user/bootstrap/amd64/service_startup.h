#ifndef AMD64_SERVICE_STARTUP_H
#define AMD64_SERVICE_STARTUP_H
#include <mach/message.h>
#include <mach/thread_status.h>

/* Private, one-shot startup channel. These IDs are not a public MIG ABI. */
enum {
    SERVICE_READY = 6830,
    SERVICE_COMPLETE = 6831,
    SERVICE_PERSISTENT = 6832,
    SERVICE_FAILED = 6840
};

struct service_startup {
    mach_port_t task;
    mach_port_t endpoint;    /* Supervisor's send right. */
    mach_port_t receive;     /* Service's local receive name. */
    mach_port_t report;      /* Supervisor's private receive right. */
    mach_port_t thread;
};

kern_return_t service_startup_prepare(mach_port_t task, struct service_startup *startup);
kern_return_t service_startup_wait(struct service_startup *startup, mach_msg_id_t expected);
void service_startup_abort(struct service_startup *startup);
void service_startup_release(struct service_startup *startup);
mach_port_t service_startup_report(void);
kern_return_t service_send_status(mach_port_t port, mach_msg_id_t id);
_Noreturn void service_park(void);
#endif
