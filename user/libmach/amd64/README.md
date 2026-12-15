# AMD64 libmach — Phase 8.1

This checkpoint is based on Phase 7.6, not any of the experimental Phase 7.8
patches. The existing archive, original MIG compiler, message IDs, trap ABI,
config-generated kernel source manifest, and fixed-address test layout remain
in use. `vm_statistics` is the only newly enabled kernel MIG routine; its
implementation is already in the original VM subsystem.

## Build and use

From the source root:

```
make user-libmach
make check-libmach-helpers
make check-mach-abi-native
make check-mach-abi
```

The target archive is `out/amd64/config/AMD64/user-rpc/libmach.a` (with the
usual OUT and CONFIG overrides). Generated client/dispatcher headers are in
its sibling `include` directory. Use the existing `USER_CFLAGS` in
`user/Makefile` for now: generated headers, `out/amd64/include`, `kernel`, and
`user/libmach`, with `AMD64_USER_LIBMACH` defined and no `KERNEL` definition.
The native-model archive in `native/user-rpc` has a different trap bridge
and must not be used for real userspace images.

A standalone program using `<mach.h>` must call `mach_init()` and check for
`KERN_SUCCESS` before using `mach_task_self()` (cached task right), the
page-size macros, or the original `mig_allocate`/`mig_deallocate` helpers.
Startup must be single-threaded. The task self right is owned by libmach;
callers must not deallocate the cached right. Direct trap clients that do
not include `<mach.h>` retain the old trap interface. `mach_init()` is
idempotent for the lifetime of the task and leaves an existing MIG reply
port alone. It does not implement fork reinitialization. The old registered
port globals remain null; bootstrap capabilities must still be obtained
explicitly. Unix-emulation privilege macros are not provided on this port.

The original message send/receive, MIG allocation/reply, and error-table
helpers are included in the archive. `mig_reply_setup` takes a *received*
request and follows the original generated userspace dispatcher convention:
its reply right is in `msgh_remote_port`. It does not set the return code.
`mach_error_string` and `mach_error_type` are available without libc;
`mach_error` (stdio output) is not yet ported.

## Tests and limits

`check-libmach-helpers` links the actual archive into a Linux executable
and checks error strings and the LP64 MIG reply header. The `port_rpc.elf`
regression tests initialization, exactly one additional self send uref,
page size, allocation/removal and fixed-address reuse, and a real message
send/receive through generated MIG and the Mach trap path. The existing
native check executes this with a Linux mapping/trap model; `make run-kernel`
is the corresponding hardware/CPL3 regression. `make run-bootstrap-ata`
checks existing persistent services. Only the port RPC, device RPC and libmach RPC test C translation units use
`-Oz` to fit within the unchanged 24 KiB RPC text aperture.

The 8.1a checkpoint did not include the message server or SDK; those are
described below. Thread-safe reply ports, cthreads, CRT, libc and a general
application loader remain outside Phase 8.1. No Phase 7.8 VM/pageout/device
changes are included.

## Phase 8.1b — message server runtime

The original `mach_msg_server(demux, max_size, receive_name)` API is available
in `<mach.h>`. The freestanding implementation obtains two VM-backed buffers
using the existing MIG allocation helpers, initializes the task runtime,
receives requests, invokes a MIG-style demultiplexer and sends replies.
It uses separate send and receive traps to keep ownership unambiguous;
non-send-once replies use a zero-timeout send. The demux must fit its reply in
`max_size`, preserve the normal MIG reply-right contract, and take ownership
of the request when returning `MIG_NO_REPLY`. `MIG_DESTROY_REQUEST` causes the
loop to destroy the request. Ordinary error replies keep the reply right
while cleaning up the request. Oversized receives and failed delivery are
handled; unexpected IPC errors return to the caller after freeing the two
buffers. Invalid demux output is a programming error, not an untrusted input
validation boundary. Phase 8.3 adds a per-thread reply port after CRT TLS initialization;
legacy register-entry clients retain the single-thread startup slot.

The separate echo image now uses this loop and the bootstrap namespace test
checks success and MIG_BAD_ID responses. Pager and exception service loops
remain independent: their special resource ownership and paging constraints
are not generalized in this checkpoint. `make check-libmach-server` tests
the real archive implementation with a deterministic mock transport and VM
allocator; `make run-bootstrap-ata` exercises the new echo path on hardware.

## Phase 8.1c — public SDK export

```
make user-sdk
make check-mach-sdk
```

The default SDK output is `out/amd64/config/AMD64/sdk`:

* `include/mach.h`, `mach_init.h`, `mach_error.h`: libmach API.
* `include/mach/`, `include/mach/machine/`, `include/device/`: selected
  public MK83A types and generated supported MIG interface headers.
* `lib/libmach.a`: the freestanding target archive, never the native model.

Files are copied, not symlinked, and may be relocated. Use
`clang --target=x86_64-unknown-none-elf -ffreestanding -fno-builtin
-fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-mmx
-msoft-float -DAMD64_USER_LIBMACH -I<SDK>/include` and link with
`ld.lld -m elf_x86_64 -nostdlib` and `<SDK>/lib/libmach.a`. Supply an entry
point and linker script appropriate to the intended address space. The SDK
is not a complete sysroot: no libc, general loader, host MIG executable,
MIG IDL toolchain, POSIX headers or unsupported kernel interfaces are provided.
Historical public type constants do not imply all corresponding RPCs are
implemented. `mach_error()` is provided by the Phase 8.4 standalone archive, not libmach.a. The SDK smoke
check compiles and links a static ELF using exported headers and archive
only (plus Clang builtin headers); it does not execute that ELF.

Phase 8.2 adds a static CRT and TLS ABI to the exported SDK. See
[`user/crt/README.md`](../../crt/README.md) for the entry contract and link command.

Phase 8.4 restores the alternate standalone archive, `libmach_sa.a`.
See [the standalone runtime guide](../README.standalone.md) for its API,
SDK usage and limitations.
