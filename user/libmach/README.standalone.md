# AMD64 standalone Mach runtime (Phase 8.4)

This checkpoint restores the original MK83A `libmach_sa.a` concept without
adding a BSD or POSIX environment. The existing freestanding `libmach.a`
remains available with its unchanged 25 members. The standalone archive
includes those same objects and adds the SA routines; link **one** of the
archives, not both. No original M:N cproc scheduler is enabled.

* `strlen`, `strcmp`, `strcpy`, `strncpy`, `strcat` retain their original MI
  implementations with ANSI prototypes, size_t and unsigned comparison.
  `memmove`, `memcmp`, `bcopy`, `bzero` complement existing `memcpy`, `memset`.
* AMD64 `setjmp`/`longjmp` and `_setjmp`/`_longjmp` save callee-preserved
  integer registers, continuation SP/PC, MXCSR and x87 control word; zero
  jump value becomes one. Only live frames in the same thread are valid;
  no Unix signal mask, cross-thread jump, or C++ exception unwinding.
* `amd64/sa_malloc.c` adapts the original CMU C Threads bucket allocator
  (Eric Cooper, 1988). It uses max_align_t, checked size arithmetic, cached
  power-of-two small blocks, and separate large VM mappings returned on free.
  The original `user/threads/malloc.c` is preserved for future cproc work.
  Call after mach_init/CRT initialization. Bucket locks protect free lists;
  no IPC is performed while locked. No invalid-free detection, real-time
  wait guarantees or small-page reclamation; small pages live until task
  teardown. A failed large vm_deallocate is best-effort (free has no status).
* The original `_doprnt` callback architecture is modernized for stdarg
  and LP64. `printf`, `vprintf`, `sprintf`, `vsprintf`, `snprintf`,
  `vsnprintf` support integer and string conversions (`d i u o x X p c s %`),
  widths, precision, `*`, flags, `l`, `ll`, `z`, and historical Mach `%b`
  (bit/field descriptor, one-based bits up to 32; `%lb` for unsigned long).
  Unsupported conversions (including floating point, `%n`, `h`/`j`/`t`
  lengths, historical `r/n/z` radix variants) return -1. This is not a
  full ISO C stdio implementation. Use trusted format strings and snprintf
  for bounded buffers; sprintf has the usual unbounded caller contract.
* `mach_sa_set_console(port)` borrows an already-open stream device send
  right. The caller retains it while output is active. There is no automatic
  privileged-port acquisition. `printf` and standalone `mach_error` use
  device_write_inband, handle short writes, and fail on zero progress or
  device errors. Concurrent output may interleave. No FILE, stdin, line
  input, real console device driver, or POSIX descriptor is introduced.
  Existing device fixtures are not stream consoles; output is tested via
  mock RPC, not a new actual console device.
* `get_privileged_ports` uses the supported original bootstrap MIG RPC
  rather than the obsolete magic request. Public endpoint rejection is
  tested; it does not grant new rights. `panic` prints and terminates the
  calling task rather than rebooting the host.
* `atexit` has 32 slots, called in reverse order on `exit` or CRT main
  return when linked. Register handlers and exit on the initial thread
  after joining workers. `_exit` and `mach_exit` are immediate termination;
  exit status is not reported to a parent (no process/wait ABI yet).

## Build and SDK

```
make user-libmach-sa
make user-sdk
make check-mach-sa check-mach-sdk
make check
make run-bootstrap-ata
```

`make -C user/libmach` builds both variants. `user-libmach` and
`user-libmach-sa` separately build just the selected archive. The common
`RULES_MK` handles both `LIBRARIES` declarations and per-archive `_OFILES`
with module-local snapshots, preserving the existing compile/ archive recipe.

The SDK now exports `include/mach_sa.h`, `include/setjmp.h`, and
`lib/libmach_sa.a` in addition to Phase 8.3. It does not install a complete
standard C header set; use `mach_sa.h` for the supported APIs.

```
SDK="$PWD/out/amd64/config/AMD64/sdk"
clang --target=x86_64-unknown-none-elf -ffreestanding -fno-builtin \
  -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-mmx \
  -msoft-float -ftls-model=local-exec -DAMD64_USER_LIBMACH \
  -I"$SDK/include" -c main.c -o main.o
ld.lld -m elf_x86_64 -nostdlib --gc-sections -T "$SDK/lib/mach-static.ld" \
  "$SDK/lib/crt0.o" main.o "$SDK/lib/libthreads.a" "$SDK/lib/libcrt.a" \
  "$SDK/lib/libmach_sa.a" -o main.elf
```

`check-mach-sa` runs real target objects with namespaced C symbols on Linux
and mock Mach RPCs (including allocator failure, four pthread workers,
nonlocal jump, exit, and device short/failing writes). It also tests archive
membership/isolation/removal. `check-mach-sdk` links both archive variants
using only the exported SDK plus compiler builtin headers.

The echo service runs standalone checks before entering its common Mach
message server; both C Threads workers also exercise the allocator. The
larger echo text region is 0x41000000–0x41005000, data is
0x41005000–0x41006000, and the guarded stack is 0x41007000–0x4100b000.
The bundle is now MACHBT04. Rebuild kernel and bundle together. Expected
QEMU milestone after the namespace regression:

```
Mach standalone: libmach_sa / LP64 format / setjmp / allocator / exit handlers / unprivileged RPC PASS
```

The persistent service test checks the exit handler dispatcher but does not
terminate the echo task through CRT main return. Actual CPL3 execution and
console driver integration require further verification. BSD libc and its
syscall/Unix emulation dependencies are deliberately deferred; no general
ELF process loader, full libc, signals, file descriptors, or POSIX ABI is
provided by this checkpoint.
