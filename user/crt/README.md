# Phase 8.2 — static AMD64 CRT and TLS

`make user-crt` builds `crt0.o` and `libcrt.a`; `make user-sdk` copies them,
`mach_crt.h`, the public AMD64 `startup.h`, and `mach-static.ld` into the SDK.
The CRT uses the existing ODE-style target rules, not a separate compiler or
archive recipe. `libmach.a` remains a standalone library.

## Entry ABI

The opt-in `amd64_elf_load_startup()` maps a static ET_EXEC image with the
same W^X and guard-page checks as the existing register-only loader. The
initial stack begins at `stack_top - MACH_STARTUP_STACK_SIZE`, is 16-byte
aligned, and contains argc, argv terminator, envp terminator, auxiliary
key/value pairs, and AT_NULL. The current boot preloader supplies empty
argv/envp (argc=0). Real argument strings, environment construction, exec,
process wait status, and a general userspace loader are not implemented.
The startup receive port is passed in RDI and published as `mach_startup_port`;
ordinary applications should receive MACH_PORT_NULL. The old entry ABI still
serves the supervisor, pager, exception server and native RPC fixture.

`crt0.S` preserves the incoming stack pointer and startup port, aligns the
stack for SysV AMD64 C calls, and enters `mach_crt_start()`. The runtime calls
`mig_init(0)`, `mach_init()`, initializes TLS, and calls
`main(int argc, char **argv, char **envp)`. On return `mach_exit()` terminates
the task; its status is currently discarded because no process parent/wait
ABI exists. No C++ constructors, destructors, atexit, libc or POSIX emulation
are implemented. Startup runs on the initial thread before C Threads can be created.

## ELF static TLS

Only a single static PT_TLS segment, local-exec TLS and AMD64 variant II are
supported. The template must be contained in a non-executable PT_LOAD; its
file-backed bytes must refer to the same file range. The validator rejects
oversized/misaligned or duplicate TLS segments, invalid lengths and dynamic
ELF features. The maximum TLS memory size is 1 MiB, maximum alignment 4096,
and nonzero first-byte alignment offsets are unsupported. Zero-size PT_TLS
metadata is accepted for images without TLS.

The loader records TLS image address, file size, memory size and alignment
in Mach-specific auxiliary tags. The CRT allocates independent writable
memory using vm_allocate, copies .tdata, zeroes .tbss and alignment padding,
and sets the current thread's FS base through the existing AMD64_TLS_STATE
MIG flavor. The thread pointer points at a self-pointer word; TLS variables
use negative offsets from it. Phase 8.3 adds a private TCB reply-port slot
and a C Threads handle, and preserves the template for new managed threads.
There is no DTV or dynamic TLS. See `../threads/README.amd64.md`.

## SDK example

```
make user-sdk
SDK=$PWD/out/amd64/config/AMD64/sdk
clang --target=x86_64-unknown-none-elf -ffreestanding -fno-builtin \
  -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-mmx \
  -msoft-float -ftls-model=local-exec -DAMD64_USER_LIBMACH \
  -I"$SDK/include" -c main.c -o main.o
ld.lld -m elf_x86_64 -nostdlib --gc-sections -T "$SDK/lib/mach-static.ld" \
  "$SDK/lib/crt0.o" main.o "$SDK/lib/libcrt.a" "$SDK/lib/libmach.a" -o main.elf
```

The SDK script uses a fixed 0x40000000 image base. It produces a linkable
static ELF, not a general application launch mechanism. The kernel boot
bundle continues to use its explicit per-service fixed address layout.
The independent echo fixture now uses the CRT and checks compiler-generated
TLS accesses before serving its namespace/echo RPC. Phase 8.2 introduced MACHBT03; Phase 8.4 uses MACHBT04. Rebuild all
four images and the kernel together. Normal return from main runs the optional
standalone `_run_atexits` hook when that archive member is linked.

## Checks

* `make check-mach-crt`: links actual TLS implementation with mock VM/thread
  RPCs to check copied bytes, zero fill, alignment, TCB, validation and
  rollback; never changes the Linux host FS base.
* `make check-mach-sdk`: compiles and links a CRT/TLS executable with only the
  exported SDK and compiler builtin headers.
* `make check-mach-abi-native`: exercises actual kernel loader/VM mapping
  and initial stack with synthetic TLS images, not actual privileged FS.
* `make run-bootstrap-ata`: actual CPL3 startup, FS and echo namespace path.
  This last check requires QEMU and is distinct from the native checks.
