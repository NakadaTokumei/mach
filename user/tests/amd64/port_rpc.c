/* A real C program linked against original libmach and generated MIG code. */
#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach/mig_support.h>
#include <mach/mach_interface.h>
#include <mach/mig_errors.h>
#include <mach/task_special_ports.h>
#include <mach/thread_special_ports.h>
#include <mach/thread_status.h>
#include <mach/notify.h>

static int unsupported_rpc(mach_port_t task, mach_port_t reply, mach_msg_id_t id)
{
    mig_reply_header_t msg = {0};
    msg.Head.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
    msg.Head.msgh_remote_port = task;
    msg.Head.msgh_local_port = reply;
    msg.Head.msgh_size = sizeof(msg.Head);
    msg.Head.msgh_id = id;
    return mach_msg(&msg.Head, MACH_SEND_MSG | MACH_RCV_MSG, sizeof(msg.Head),
        sizeof(msg), reply, 0, MACH_PORT_NULL) == MACH_MSG_SUCCESS &&
        msg.Head.msgh_id == id + 100 && msg.RetCode == MIG_BAD_ID;
}

/* A public libmach client sends a page by reference, rather than embedding
 * it in the message. Direct user COW access is checked on hardware only. */
static int ool_client_check(mach_port_t task)
{
    const vm_size_t page = 4096;
    vm_address_t source = 0x40009000;
    mach_port_t channel = mach_reply_port();
    if (vm_allocate(task, &source, page, FALSE)) return 71;
    mach_msg_header_t seed = {0};
    seed.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    seed.msgh_remote_port = channel;
    seed.msgh_id = 7104;
    if (mach_msg(&seed, MACH_SEND_MSG, sizeof(seed), 0, 0, 0, 0) ||
        mach_msg((mach_msg_header_t *)source, MACH_RCV_MSG, 0, sizeof(seed), channel, 0, 0)) return 72;
    struct {
        mach_msg_header_t head;
        mach_msg_type_long_t type;
        vm_address_t address;
    } m = {0};
    m.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    m.head.msgh_remote_port = channel;
    m.head.msgh_id = 7105;
    m.type.msgtl_header.msgt_longform = 1;
    m.type.msgtl_name = MACH_MSG_TYPE_BYTE;
    m.type.msgtl_size = 8;
    m.type.msgtl_number = page;
    m.address = source;
    if (mach_msg(&m.head, MACH_SEND_MSG, sizeof(m), 0, 0, 0, 0)) return 73;
#ifndef AMD64_RPC_NATIVE
    ((volatile mach_msg_header_t *)source)->msgh_id = 7106;
#endif
    if (mach_msg(&m.head, MACH_RCV_MSG, 0, sizeof(m), channel, 0, 0) ||
        m.head.msgh_id != 7105 || !m.type.msgtl_header.msgt_deallocate ||
        m.type.msgtl_number != page || m.address == source) return 74;
#ifndef AMD64_RPC_NATIVE
    if (((volatile mach_msg_header_t *)m.address)->msgh_id != 7104 ||
        ((volatile mach_msg_header_t *)source)->msgh_id != 7106) return 75;
#endif
    if (vm_deallocate(task, m.address, page) || vm_deallocate(task, source, page) ||
        mach_port_destroy(task, channel)) return 76;
    return 0;
}

/* Original VM RPCs, exercised through the real native trap bridge too.
 * Send the readback page as a Mach message: the kernel resolves any demand
 * fault, so the native model need not directly touch a lazy host mapping. */
static int remote_vm_check(mach_port_t task, mach_port_t child) {
  const vm_size_t page_size = 4096;
  vm_offset_t source = 0;
  vm_offset_t target = 0;
  vm_offset_t copy = 0;
  mach_msg_type_number_t count = 0;
  mach_port_t channel = mach_reply_port();
  mach_msg_header_t msg = {0};
  if (!MACH_PORT_VALID(channel) ||
      vm_allocate(task, &source, page_size, TRUE) ||
      vm_allocate(child, &target, page_size, TRUE)) {
    return 240;
  }
  msg.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
  msg.msgh_remote_port = channel;
  msg.msgh_size = sizeof(msg);
  msg.msgh_id = 6841;
  if (mach_msg(&msg, MACH_SEND_MSG, sizeof(msg), 0, 0, 0, 0) ||
      mach_msg((mach_msg_header_t *)source, MACH_RCV_MSG, 0, sizeof(msg),
               channel, 0, 0)) {
    return 241;
  }

  /* The source is now resident and contains a valid local send header. */
  *(mach_msg_header_t *)source = msg;
  kern_return_t kr = vm_write(child, target, source, page_size);
  if (kr != KERN_SUCCESS) {
    return 0x72000000U | ((unsigned)kr & 0x0fffffff);
  }

  /* Modify the staging page through copyout after the first copy. */
  msg.msgh_id = 6842;
  if (mach_msg(&msg, MACH_SEND_MSG, sizeof(msg), 0, 0, 0, 0) ||
      mach_msg((mach_msg_header_t *)source, MACH_RCV_MSG, 0, sizeof(msg),
               channel, 0, 0)) {
    return 243;
  }
  if (vm_read(child, target, page_size, &copy, &count) || count != page_size) {
    return 244;
  }
  if (mach_msg((mach_msg_header_t *)copy, MACH_SEND_MSG, sizeof(msg),
               0, 0, 0, 0) ||
      mach_msg(&msg, MACH_RCV_MSG, 0, sizeof(msg), channel, 0, 0) ||
      msg.msgh_id != 6841) {
    return 245;
  }
  if (vm_deallocate(task, copy, count)) {
    return 246;
  }

  /* Malformed sends can consume the header's send-once right. Discard the
   * reply port (and any send-once notification) before the next RPC. */
  kr = vm_write(child, target, source + 1, page_size);
  if (kr != MACH_SEND_INVALID_TYPE) {
    return 0x81000000U | ((unsigned)kr & 0xffffff);
  }
  mig_dealloc_reply_port(mig_get_reply_port());
  kr = vm_write(child, target, source, page_size - 1);
  if (kr != MACH_SEND_INVALID_TYPE) {
    return 0x82000000U | ((unsigned)kr & 0xffffff);
  }
  mig_dealloc_reply_port(mig_get_reply_port());
  kr = vm_write(child, target + 1, source, page_size);
  if (kr != KERN_INVALID_ARGUMENT) {
    return 0x83000000U | ((unsigned)kr & 0xffffff);
  }

  const vm_prot_t rx = VM_PROT_READ | VM_PROT_EXECUTE;
  const vm_prot_t rw = VM_PROT_READ | VM_PROT_WRITE;
  if (vm_protect(child, target, page_size, FALSE, rx) ||
      vm_protect(child, target, page_size, TRUE, rx) ||
      vm_write(child, target, source, page_size) != KERN_PROTECTION_FAILURE ||
      vm_protect(child, target, page_size, FALSE, rw) !=
          KERN_PROTECTION_FAILURE) {
    return 247;
  }
  if (vm_read(child, target, page_size - 1, &copy, &count) !=
      KERN_INVALID_ARGUMENT) {
    return 248;
  }
  if (vm_deallocate(task, source, page_size) ||
      vm_deallocate(child, target, page_size) ||
      mach_port_destroy(task, channel)) {
    return 249;
  }
  return 0;
}

/* Public C ABI coverage for the new OOL paths. Unlike the aligned COW
 * test these mappings may be read directly in the native bridge too. */
static int ool_extended_check(mach_port_t task, mach_port_t bootstrap)
{
    mach_port_t channel = mach_reply_port();
    unsigned char sample[] = {0xa5, 0x11, 0x22, 0x5a};
    struct { mach_msg_header_t head; mach_msg_type_t type; vm_address_t address; } msg = {0};
    msg.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    msg.head.msgh_remote_port = channel;
    msg.head.msgh_id = 7112;
    msg.type = (mach_msg_type_t){ .msgt_name = MACH_MSG_TYPE_BYTE, .msgt_size = 8,
        .msgt_number = 2 };
    msg.address = (vm_address_t)&sample[1];
    if (mach_msg(&msg.head, MACH_SEND_MSG, sizeof(msg), 0, 0, 0, 0) ||
        mach_msg(&msg.head, MACH_RCV_MSG, 0, sizeof(msg), channel, 0, 0) ||
        msg.head.msgh_id != 7112 || !msg.type.msgt_deallocate) return 91;
    /* Native model lacks host fault recovery; direct demand access is
     * exercised only by the hardware build. */
#ifndef AMD64_RPC_NATIVE
    volatile unsigned char *received = (void *)msg.address;
    if (received[0] != 0x11 || received[1] != 0x22) return 92;
#endif
    if (vm_deallocate(task, msg.address, 2)) return 93;
    mach_port_t names[2] = {bootstrap, bootstrap};
    msg.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    msg.head.msgh_remote_port = channel;
    msg.head.msgh_local_port = 0;
    msg.head.msgh_id = 7113;
    msg.type = (mach_msg_type_t){ .msgt_name = MACH_MSG_TYPE_COPY_SEND,
        .msgt_size = 64, .msgt_number = 2 };
    msg.address = (vm_address_t)names;
    if (mach_msg(&msg.head, MACH_SEND_MSG, sizeof(msg), 0, 0, 0, 0) ||
        mach_msg(&msg.head, MACH_RCV_MSG, 0, sizeof(msg), channel, 0, 0) ||
        msg.head.msgh_id != 7113 || msg.type.msgt_name != MACH_MSG_TYPE_PORT_SEND ||
        !msg.type.msgt_deallocate) return 94;
    /* OOL port copyout populates the receiving page before returning. */
    volatile mach_port_t *ports = (void *)msg.address;
    if (ports[0] != bootstrap || ports[1] != bootstrap) return 95;
    if (mach_port_deallocate(task, ports[0]) || mach_port_deallocate(task, ports[1]) ||
        vm_deallocate(task, msg.address, sizeof(names)) || mach_port_destroy(task, channel)) return 96;
    return 0;
}

/* Exercise original long-form layout and pseudo-receive after a full queue.
 * A too-small MACH_RCV_LARGE buffer must leave the message queued. */
static int ipc_failure_check(mach_port_t task)
{
    mach_port_t channel = mach_reply_port(), watched = mach_reply_port();
    struct {
        mach_msg_header_t head;
        mach_msg_type_long_t right_type;
        mach_port_t right;
        mach_msg_type_long_t bytes_type;
        unsigned char bytes[8];
    } m = {0};
    m.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    m.head.msgh_remote_port = channel;
    m.head.msgh_id = 7120;
    m.right_type.msgtl_header.msgt_longform = 1;
    m.right_type.msgtl_header.msgt_inline = 1;
    m.right_type.msgtl_name = MACH_MSG_TYPE_MAKE_SEND;
    m.right_type.msgtl_size = 64;
    m.right_type.msgtl_number = 1;
    m.right = watched;
    m.bytes_type.msgtl_header.msgt_longform = 1;
    m.bytes_type.msgtl_header.msgt_inline = 1;
    m.bytes_type.msgtl_name = MACH_MSG_TYPE_BYTE;
    m.bytes_type.msgtl_size = 8;
    m.bytes_type.msgtl_number = sizeof(m.bytes);
    m.bytes[0] = 0x37;
    m.bytes[7] = 0x71;
    mach_msg_header_t seed = {0};
    for (unsigned int i = 0; i < MACH_PORT_QLIMIT_DEFAULT; ++i) {
        seed.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
        seed.msgh_remote_port = channel;
        seed.msgh_id = 7121;
        if (mach_msg(&seed, MACH_SEND_MSG, sizeof(seed), 0, 0, 0, 0)) return 101;
    }
    if (mach_msg(&m.head, MACH_SEND_MSG | MACH_SEND_TIMEOUT, sizeof(m), 0, 0, 0, 0)
            != MACH_SEND_TIMED_OUT || m.right != watched ||
        m.right_type.msgtl_name != MACH_MSG_TYPE_PORT_SEND ||
        MACH_MSGH_BITS_REMOTE(m.head.msgh_bits) != MACH_MSG_TYPE_PORT_SEND) return 102;
    mach_port_urefs_t refs = 0;
    if (mach_port_get_refs(task, watched, MACH_PORT_RIGHT_SEND, &refs) || refs != 1) return 103;
    if (mach_msg((mach_msg_header_t *)0x100000UL, MACH_RCV_MSG | MACH_RCV_TIMEOUT,
        0, sizeof(seed), channel, 0, 0) != MACH_RCV_INVALID_DATA) return 104;
    if (mach_msg(&seed, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(seed), channel, 0, 0) ||
        seed.msgh_id != 7121) return 105;
    /* Resend the pseudo-received message with its returned MOVE_SEND rights. */
    if (mach_msg(&m.head, MACH_SEND_MSG | MACH_SEND_TIMEOUT, sizeof(m), 0, 0, 0, 0)) return 106;
    for (unsigned int i = 1; i < MACH_PORT_QLIMIT_DEFAULT; ++i)
        if (mach_msg(&seed, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(seed), channel, 0, 0) ||
            seed.msgh_id != 7121) return 107;
    if (mach_msg(&seed, MACH_RCV_MSG | MACH_RCV_TIMEOUT | MACH_RCV_LARGE, 0,
        sizeof(seed), channel, 0, 0) != MACH_RCV_TOO_LARGE || seed.msgh_size != sizeof(m)) return 108;
    if (mach_msg(&m.head, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(m), channel, 0, 0) ||
        m.head.msgh_id != 7120 || m.right != watched || m.bytes[0] != 0x37 || m.bytes[7] != 0x71 ||
        m.right_type.msgtl_name != MACH_MSG_TYPE_PORT_SEND) return 109;
    if (mach_port_deallocate(task, m.right)) return 110;
    /* Header fits, but body crosses into the unmapped guard page. The
     * dequeued message must be destroyed before any right is published. */
    vm_address_t page = 0x40009000UL;
    if (vm_allocate(task, &page, 4096, FALSE)) return 127;
    m.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    m.head.msgh_remote_port = channel;
    m.head.msgh_local_port = 0;
    m.right_type.msgtl_name = MACH_MSG_TYPE_MAKE_SEND;
    m.right = watched;
    if (mach_msg(&m.head, MACH_SEND_MSG, sizeof(m), 0, 0, 0, 0) ||
        mach_msg((mach_msg_header_t *)(page + 4096 - sizeof(seed)), MACH_RCV_MSG | MACH_RCV_TIMEOUT,
            0, sizeof(m), channel, 0, 0) != MACH_RCV_INVALID_DATA ||
        mach_port_get_refs(task, watched, MACH_PORT_RIGHT_SEND, &refs) || refs != 0) return 128;
    if (mach_msg(&seed, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(seed), channel, 0, 0)
        != MACH_RCV_TIMED_OUT) return 129;
    /* A read-only send buffer is valid for copyin, but cannot accept a
     * pseudo-receive. Destroy the failed in-transit rights instead. */
    for (unsigned int i = 0; i < sizeof(m); ++i)
        ((volatile unsigned char *)page)[i] = ((unsigned char *)&m)[i];
    if (vm_protect(task, page, 4096, FALSE, VM_PROT_READ)) return 130;
    for (unsigned int i = 0; i < MACH_PORT_QLIMIT_DEFAULT; ++i) {
        seed.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
        seed.msgh_remote_port = channel;
        seed.msgh_local_port = MACH_PORT_NULL;
        if (mach_msg(&seed, MACH_SEND_MSG, sizeof(seed), 0, 0, 0, 0)) return 131;
    }
    if (mach_msg((mach_msg_header_t *)page, MACH_SEND_MSG | MACH_SEND_TIMEOUT,
        sizeof(m), 0, 0, 0, 0) != (MACH_SEND_TIMED_OUT | MACH_MSG_VM_SPACE) ||
        mach_port_get_refs(task, watched, MACH_PORT_RIGHT_SEND, &refs) || refs != 0) return 132;
    if (vm_deallocate(task, page, 4096) || mach_port_destroy(task, watched) ||
        mach_port_destroy(task, channel)) return 133;
    return 0;
}

/* OOL arrays use the same right-disposition engine as inline descriptors. */
static int ool_disposition_check(mach_port_t task)
{
    mach_port_t channel = mach_reply_port(), watched = mach_reply_port();
    mach_port_t right = watched;
    const mach_msg_type_name_t dispositions[] = { MACH_MSG_TYPE_MAKE_SEND,
        MACH_MSG_TYPE_MOVE_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE,
        MACH_MSG_TYPE_MOVE_SEND_ONCE, MACH_MSG_TYPE_MOVE_RECEIVE };
    const mach_port_type_t expected[] = { MACH_PORT_TYPE_SEND, MACH_PORT_TYPE_SEND,
        MACH_PORT_TYPE_SEND_ONCE, MACH_PORT_TYPE_SEND_ONCE, MACH_PORT_TYPE_RECEIVE };
    for (unsigned int i = 0; i < sizeof(dispositions)/sizeof(dispositions[0]); ++i) {
        struct { mach_msg_header_t head; mach_msg_type_t type; vm_address_t address; } m = {0};
        if (i == 2 || i == 4) right = watched;
        m.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
        m.head.msgh_remote_port = channel;
        m.head.msgh_id = 7122;
        m.type = (mach_msg_type_t){ .msgt_name = dispositions[i], .msgt_size = 64, .msgt_number = 1 };
        m.address = (vm_address_t)&right;
        if (mach_msg(&m.head, MACH_SEND_MSG, sizeof(m), 0, 0, 0, 0) ||
            mach_msg(&m.head, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(m), channel, 0, 0)) return 111 + i;
        right = *(volatile mach_port_t *)m.address;
        mach_port_type_t type = 0;
        if (mach_port_type(task, right, &type) || !(type & expected[i]) ||
            vm_deallocate(task, m.address, sizeof(right))) return 116 + i;
        if (i == 1 || i == 3) {
            if (mach_port_deallocate(task, right)) return 121 + i;
        }
    }
    if (mach_port_destroy(task, right) || mach_port_destroy(task, channel)) return 126;
    return 0;
}

/* Original MIG notification request; the no-senders event is immediate
 * for a newly allocated receive right with sync=0. */
static int notification_check(mach_port_t task)
{
    mach_port_t watched = mach_reply_port(), notify = mach_reply_port();
    mach_port_t previous = MACH_PORT_DEAD;
    mach_no_senders_notification_t event = {0};
    if (mach_port_request_notification(task, watched, MACH_NOTIFY_NO_SENDERS, 0,
        notify, MACH_MSG_TYPE_MAKE_SEND_ONCE, &previous) || previous != MACH_PORT_NULL)
        return 81;
    if (mach_msg(&event.not_header, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0,
        sizeof(event), notify, 0, MACH_PORT_NULL) ||
        event.not_header.msgh_id != MACH_NOTIFY_NO_SENDERS || event.not_count != 0)
        return 82;
    /* Make a send right in the same namespace, request dead-name delivery,
     * then drop only the receive right. */
    struct { mach_msg_header_t head; mach_msg_type_t type; mach_port_t right; } msg = {0};
    msg.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    msg.head.msgh_remote_port = watched;
    msg.type = (mach_msg_type_t){ .msgt_name = MACH_MSG_TYPE_MAKE_SEND,
        .msgt_size = 64, .msgt_number = 1, .msgt_inline = 1 };
    msg.right = watched;
    if (mach_msg(&msg.head, MACH_SEND_MSG, sizeof(msg), 0, 0, 0, 0) ||
        mach_msg(&msg.head, MACH_RCV_MSG, 0, sizeof(msg), watched, 0, 0) ||
        msg.right != watched) return 83;
    if (mach_port_request_notification(task, watched, MACH_NOTIFY_DEAD_NAME, 0,
        notify, MACH_MSG_TYPE_MAKE_SEND_ONCE, &previous) || previous != MACH_PORT_NULL)
        return 84;
    if (mach_port_mod_refs(task, watched, MACH_PORT_RIGHT_RECEIVE, -1)) return 85;
    mach_dead_name_notification_t dead = {0};
    if (mach_msg(&dead.not_header, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0,
        sizeof(dead), notify, 0, MACH_PORT_NULL) ||
        dead.not_header.msgh_id != MACH_NOTIFY_DEAD_NAME || dead.not_port != watched)
        return 86;
    mach_port_urefs_t refs = 0;
    if (mach_port_get_refs(task, watched, MACH_PORT_RIGHT_DEAD_NAME, &refs) || refs != 2 ||
        mach_port_mod_refs(task, watched, MACH_PORT_RIGHT_DEAD_NAME, -2) ||
        mach_port_destroy(task, notify)) return 87;
    return 0;
}

/* Verify real p_memsz > p_filesz BSS, independently of MIG cache init. */
static volatile unsigned long elf_bss_probe;
static volatile unsigned long elf_data_probe = 0x6d616368454c4636UL;

extern unsigned int device_rpc_check(mach_port_t);
extern int libmach_rpc_check(mach_port_t);
extern mach_port_t rpc_device_master;

/* Keep the regression entry within the fixed ELF text aperture. */
__attribute__((minsize)) int port_rpc_main(void)
{
    if (elf_bss_probe || elf_data_probe != 0x6d616368454c4636UL) return 24;
    elf_bss_probe = elf_data_probe;
    if (elf_bss_probe != elf_data_probe) return 25;
    mach_port_t task = mach_task_self(), name = MACH_PORT_NULL;
    mach_port_t thread = mach_thread_self();
    mach_port_type_t type = 0;
    if (!MACH_PORT_VALID(task) || !MACH_PORT_VALID(thread) ||
        !MACH_PORT_VALID(mach_host_self())) return 1;
    mig_init(0);
    mach_port_t reply = mig_get_reply_port();
    if (!MACH_PORT_VALID(reply)) return 2;
    if (mach_port_type(task, reply, &type) || !(type & MACH_PORT_TYPE_RECEIVE)) return 3;
    if (mach_port_allocate(task, MACH_PORT_RIGHT_RECEIVE, &name) ||
        !MACH_PORT_VALID(name)) return 4;
    if (mach_port_type(task, name, &type) || type != MACH_PORT_TYPE_RECEIVE) return 5;
    mach_port_urefs_t refs = 0;
    if (mach_port_get_refs(task, name, MACH_PORT_RIGHT_RECEIVE, &refs) || refs != 1) return 10;
    if (mach_port_mod_refs(task, name, MACH_PORT_RIGHT_RECEIVE, -1)) return 6;
    if (mach_port_type(task, name, &type) != KERN_INVALID_NAME) return 7;
    if (mig_get_reply_port() != reply) return 8;
    if (mach_port_allocate(task, MACH_PORT_RIGHT_RECEIVE, &name) ||
        mach_port_destroy(task, name) ||
        mach_port_type(task, name, &type) != KERN_INVALID_NAME) return 20;
    mig_dealloc_reply_port(reply);
    if (mach_port_type(task, reply, &type) != KERN_INVALID_NAME) return 9;
    /* Real generated task/thread and VM RPCs, not in-kernel direct calls. */
    task_basic_info_data_t ti = {0};
    mach_msg_type_number_t count = TASK_BASIC_INFO_COUNT;
    if (task_info(task, TASK_BASIC_INFO, (task_info_t)&ti, &count) ||
        count != TASK_BASIC_INFO_COUNT || !ti.virtual_size || !ti.resident_size) return 11;
    thread_basic_info_data_t thi = {0};
    count = THREAD_BASIC_INFO_COUNT;
    if (thread_info(thread, THREAD_BASIC_INFO, (thread_info_t)&thi, &count) ||
        count != THREAD_BASIC_INFO_COUNT || thi.run_state != TH_STATE_RUNNING) return 12;
    vm_address_t addr = 0x40009000;
    if (vm_allocate(task, &addr, 4096, FALSE) || addr != 0x40009000) return 13;
    /* Receive into a nonresident page: the kernel copyout must resolve it. */
    mach_msg_header_t msg = {0};
    reply = mig_get_reply_port();
    msg.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    msg.msgh_remote_port = reply;
    msg.msgh_size = sizeof(msg);
    msg.msgh_id = 6501;
    if (mach_msg(&msg, MACH_SEND_MSG, sizeof(msg), 0, MACH_PORT_NULL, 0, MACH_PORT_NULL)) return 14;
    if (mach_msg((mach_msg_header_t *)addr, MACH_RCV_MSG, 0, sizeof(msg), reply, 0, MACH_PORT_NULL)) return 15;
    if (((mach_msg_header_t *)addr)->msgh_id != 6501) return 16;
    if (vm_protect(task, addr, 4096, FALSE, VM_PROT_READ)) return 17;
    if (((mach_msg_header_t *)addr)->msgh_id != 6501) return 18;
    if (vm_deallocate(task, addr, 4096)) return 19;
    if (task_info(task, -1, (task_info_t)&ti, &count) != KERN_INVALID_ARGUMENT) return 21;
    if (!unsupported_rpc(task, mig_get_reply_port(), 3200) ||
        !unsupported_rpc(task, mig_get_reply_port(), 2009)) return 23;
    mach_port_t bootstrap, child, child_thread, inherited;
    if (task_get_bootstrap_port(task, &bootstrap) || !MACH_PORT_VALID(bootstrap)) return 30;
    if (task_create(mach_host_self(), TRUE, &child) != MIG_BAD_ID) return 45;
    /* The Linux trap bridge cannot resolve a host SIGSEGV when the C
     * caller's own stack becomes COW. Hardware tests use the real fork. */
#ifdef AMD64_RPC_NATIVE
    const boolean_t inherit_memory = FALSE;
#else
    const boolean_t inherit_memory = TRUE;
#endif
    if (task_create(task, inherit_memory, &child) || !MACH_PORT_VALID(child)) return 31;
    if (task_get_bootstrap_port(child, &inherited) || inherited != bootstrap) return 32;
    kern_return_t set_result = task_set_bootstrap_port(child, MACH_PORT_NULL);
    if (set_result) return 0x33000000 | ((unsigned)set_result & 0xffffff);
    set_result = task_get_bootstrap_port(child, &inherited);
    if (set_result) return 0x34000000 | ((unsigned)set_result & 0xffffff);
    if (inherited != MACH_PORT_NULL) return 0x35000000 | (unsigned)inherited;
    if (task_set_bootstrap_port(child, bootstrap) ||
        task_get_bootstrap_port(child, &inherited) || inherited != bootstrap) return 34;
    if (thread_create(child, &child_thread) || !MACH_PORT_VALID(child_thread)) return 35;
    if (thread_resume(child_thread) != KERN_INVALID_ARGUMENT) return 36;
    struct amd64_thread_state state = { .rip = 0x40000000, .rsp = 0x4000f000,
        .cs = 0x23, .ss = 0x1b, .rflags = 0x202 }, readback = {0};
    if (thread_set_state(child_thread, AMD64_THREAD_STATE, (thread_state_t)&state,
        AMD64_THREAD_STATE_COUNT)) return 37;
    count = AMD64_THREAD_STATE_COUNT;
    if (thread_get_state(child_thread, AMD64_THREAD_STATE, (thread_state_t)&readback, &count) ||
        count != AMD64_THREAD_STATE_COUNT || readback.rip != state.rip || readback.rsp != state.rsp) return 38;
    /* Phase 7.6: original MIG scalar state array, not a native PCB cast. */
    {
        struct amd64_float_state fp;
        count = AMD64_FLOAT_STATE_COUNT;
        if (thread_get_state(child_thread, AMD64_FLOAT_STATE, (thread_state_t)&fp, &count) ||
            count != AMD64_FLOAT_STATE_COUNT || fp.control != 0x037f || fp.mxcsr != 0x1f80) return 170;
        fp.mxcsr |= 0x80000000U;
        if (thread_set_state(child_thread, AMD64_FLOAT_STATE, (thread_state_t)&fp,
            AMD64_FLOAT_STATE_COUNT) != KERN_INVALID_ARGUMENT) return 171;
        fp.mxcsr = 0x1f80;
        fp.xmm[15][0] = 0x5a;
        if (thread_set_state(child_thread, AMD64_FLOAT_STATE, (thread_state_t)&fp,
            AMD64_FLOAT_STATE_COUNT) || thread_get_state(child_thread, AMD64_FLOAT_STATE,
            (thread_state_t)&fp, &count) || fp.xmm[15][0] != 0x5a) return 172;
        mach_port_t self_thread = mach_thread_self();
        struct amd64_tls_state tls = { 0x40008000 };
        count = AMD64_TLS_STATE_COUNT;
        if (thread_set_state(self_thread, AMD64_TLS_STATE, (thread_state_t)&tls, count) ||
            thread_get_state(self_thread, AMD64_TLS_STATE, (thread_state_t)&tls, &count) ||
            tls.fs_base != 0x40008000) return 173;
        tls.fs_base = 0;
        if (thread_set_state(self_thread, AMD64_TLS_STATE, (thread_state_t)&tls, count) ||
            mach_port_deallocate(task, self_thread)) return 174;
    }
    /* Phase 7.2 preflight: exercise the original task exception special
     * port RPC before wiring the AMD64 exception delivery path. The child
     * is disposable; do not change the parent exception port. */
    {
        mach_port_t selected = MACH_PORT_NULL;
        mach_port_urefs_t before = 0, after = 0;
        if (mach_port_get_refs(task, bootstrap, MACH_PORT_RIGHT_SEND, &before)) return 140;
        if (task_set_special_port(child, TASK_EXCEPTION_PORT, bootstrap)) return 141;
        if (task_get_special_port(child, TASK_EXCEPTION_PORT, &selected) ||
            selected != bootstrap) return 142;
        if (mach_port_deallocate(task, selected)) return 143;
        if (task_set_special_port(child, TASK_EXCEPTION_PORT, task)) return 144;
        if (task_get_special_port(child, TASK_EXCEPTION_PORT, &selected) ||
            selected != task) return 145;
        if (mach_port_deallocate(task, selected)) return 146;
        if (task_set_special_port(child, TASK_EXCEPTION_PORT, MACH_PORT_NULL)) return 147;
        if (task_get_special_port(child, TASK_EXCEPTION_PORT, &selected) ||
            selected != MACH_PORT_NULL) return 148;
        if (thread_set_special_port(child_thread, THREAD_EXCEPTION_PORT, bootstrap) ||
            thread_get_special_port(child_thread, THREAD_EXCEPTION_PORT, &selected) ||
            selected != bootstrap || mach_port_deallocate(task, selected)) return 150;
        if (thread_set_special_port(child_thread, THREAD_EXCEPTION_PORT, task) ||
            thread_get_special_port(child_thread, THREAD_EXCEPTION_PORT, &selected) ||
            selected != task || mach_port_deallocate(task, selected)) return 151;
        if (thread_set_special_port(child_thread, THREAD_EXCEPTION_PORT, MACH_PORT_NULL) ||
            thread_get_special_port(child_thread, THREAD_EXCEPTION_PORT, &selected) ||
            selected != MACH_PORT_NULL) return 152;
        if (mach_port_get_refs(task, bootstrap, MACH_PORT_RIGHT_SEND, &after) ||
            after != before) return 149;
    }
    /* Supervisor allocates a service endpoint in an independent namespace,
     * extracts a send right and then proves the local insert/merge path. */
    {
        mach_port_t remote, send, local;
        mach_msg_type_name_t disposition;
        if (mach_port_allocate(child, MACH_PORT_RIGHT_RECEIVE, &remote) ||
            mach_port_extract_right(child, remote, MACH_MSG_TYPE_MAKE_SEND,
                &send, &disposition) || disposition != MACH_MSG_TYPE_PORT_SEND ||
            mach_port_type(task, send, &type) || type != MACH_PORT_TYPE_SEND) return 160;
        /* A supervisor has only a send right to an independent pager.
         * Copyin must reach the host privilege check, not require a local
         * receive right. A denied registration must preserve the send uref. */
        mach_port_t host = mach_host_self(), manager = send;
        kern_return_t kr = vm_set_default_memory_manager(host, &manager);
        if (kr != KERN_INVALID_HOST) return 0x80000000 | (unsigned)kr;
        if (manager != send ||
            mach_port_get_refs(task, send, MACH_PORT_RIGHT_SEND, &refs) || refs != 1 ||
            mach_port_deallocate(task, host) || mach_port_deallocate(task, send) ||
            mach_port_destroy(child, remote)) return 162;
        if (mach_port_allocate(task, MACH_PORT_RIGHT_RECEIVE, &local) ||
            mach_port_insert_right(task, local, local, MACH_MSG_TYPE_MAKE_SEND) ||
            mach_port_get_refs(task, local, MACH_PORT_RIGHT_SEND, &refs) || refs != 1 ||
            mach_port_destroy(task, local)) return 161;
    }
    int vm_result = remote_vm_check(task, child);
    if (vm_result) {
        return vm_result;
    }
    if (thread_terminate(child_thread) || task_terminate(child)) return 39;
    if (mach_port_deallocate(task, child_thread) || mach_port_deallocate(task, child)) return 40;
    /* Real descriptor translation through the original IPC queue. Reject
     * malformed or out-of-line port arrays before consuming header/body rights. */
    struct { mach_msg_header_t head; mach_msg_type_t type; mach_port_t right; } cm = {0};
    mach_port_t channel = mach_reply_port();
    cm.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    cm.head.msgh_remote_port = channel;
    cm.head.msgh_id = 6800;
    cm.type = (mach_msg_type_t){ .msgt_name = MACH_MSG_TYPE_COPY_SEND, .msgt_size = 64,
        .msgt_number = 1, .msgt_inline = 0 };
    cm.right = 1;
    if (mach_msg(&cm.head, MACH_SEND_MSG, sizeof(cm), 0, 0, 0, 0) != MACH_SEND_INVALID_DATA) return 41;
    cm.type.msgt_inline = 1;
    cm.type.msgt_number = 2;
    if (mach_msg(&cm.head, MACH_SEND_MSG, sizeof(cm), 0, 0, 0, 0) != MACH_SEND_INVALID_DATA) return 42;
    cm.type.msgt_number = 1;
    cm.type.msgt_name = MACH_MSG_TYPE_MOVE_RECEIVE;
    cm.right = task; /* task self has no receive right */
    if (mach_msg(&cm.head, MACH_SEND_MSG, sizeof(cm), 0, 0, 0, 0) != MACH_SEND_INVALID_RIGHT) return 43;
    cm.type.msgt_name = MACH_MSG_TYPE_COPY_SEND;
    cm.right = bootstrap;
    cm.head.msgh_bits |= MACH_MSGH_BITS_COMPLEX_DATA;
    if (mach_msg(&cm.head, MACH_SEND_MSG, sizeof(cm), 0, 0, 0, 0) != MACH_SEND_INVALID_DATA) return 46;
    cm.head.msgh_bits &= ~MACH_MSGH_BITS_COMPLEX_DATA;
    if (mach_msg(&cm.head, MACH_SEND_MSG, sizeof(cm), 0, 0, 0, 0) ||
        mach_msg(&cm.head, MACH_RCV_MSG, 0, sizeof(cm), channel, 0, 0) ||
        cm.head.msgh_id != 6800 || cm.right != bootstrap ||
        cm.type.msgt_name != MACH_MSG_TYPE_PORT_SEND ||
        mach_port_deallocate(task, cm.right) || mach_port_destroy(task, channel)) return 44;
    int ool_result = ool_client_check(task);
    if (ool_result) return ool_result;
    int extended_result = ool_extended_check(task, bootstrap);
    if (extended_result) return extended_result;
    int failure_result = ipc_failure_check(task);
    if (failure_result) return failure_result;
    int disposition_result = ool_disposition_check(task);
    if (disposition_result) return disposition_result;
    int notification_result = notification_check(task);
    if (notification_result) return notification_result;
    /* The loader installs a capability in the reserved second data word. */
    unsigned int device_step = device_rpc_check(rpc_device_master);
    if (device_step) return 180 + device_step;
    if (mach_port_deallocate(task, rpc_device_master)) return 198;
    if (mach_port_deallocate(task, thread)) return 22;
    int libmach_result = libmach_rpc_check(task);
    if (libmach_result) return 220 + libmach_result;
    mig_dealloc_reply_port(mig_get_reply_port());
    return 0;
}
