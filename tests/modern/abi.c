#include <mach/message.h>
#include <mach/boot_info.h>
#include <i386/exec.h>
#include <cross64.h>

_Static_assert(sizeof(void *) == 4, "target pointer size");
_Static_assert(sizeof(mach_msg_header_t) == sizeof_mach_msg_header_t, "MIG header ABI");
_Static_assert(sizeof(mach_msg_type_t) == sizeof_mach_msg_type_t, "MIG short descriptor ABI");
_Static_assert(sizeof(mach_msg_type_long_t) == sizeof_mach_msg_type_long_t, "MIG long descriptor ABI");
_Static_assert(sizeof(struct exec) == 32, "a.out header ABI");
_Static_assert(sizeof(struct boot_info) == 16, "boot_info ABI");
_Static_assert(sizeof(struct loader_info) == 44, "loader_info ABI");
