#include <mach/message.h>
#include <mach/machine/vm_param.h>
#include <cross64.h>
#include <machine/setjmp.h>
#define OFF(type, member) __builtin_offsetof(type, member)
_Static_assert(sizeof(void *) == 8 && sizeof(long) == 8, "LP64 target");
_Static_assert(sizeof(natural_t) == word_size && sizeof(integer_t) == word_size, "MIG word size");
_Static_assert(sizeof(vm_offset_t) == 8 && sizeof(vm_size_t) == 8, "VM address size");
_Static_assert(sizeof(mach_port_t) == 8, "historical native-width Mach ports");
_Static_assert(sizeof(mach_msg_header_t) == sizeof_mach_msg_header_t, "MIG header");
_Static_assert(sizeof(mach_msg_type_t) == sizeof_mach_msg_type_t, "MIG short type");
_Static_assert(sizeof(mach_msg_type_long_t) == sizeof_mach_msg_type_long_t, "MIG long type");
_Static_assert(OFF(mach_msg_header_t, msgh_remote_port) == 8, "remote port offset");
_Static_assert(OFF(mach_msg_header_t, msgh_local_port) == 16, "local port offset");
_Static_assert(OFF(mach_msg_header_t, msgh_seqno) == 24, "seqno offset");
_Static_assert(OFF(mach_msg_header_t, msgh_id) == 32, "message ID offset");
_Static_assert(OFF(mach_msg_type_long_t, msgtl_number) == 8, "long count offset");
_Static_assert(sizeof(jmp_buf_t) == 64, "jump buffer");
_Static_assert(AMD64_PGBYTES == 4096, "page size");
