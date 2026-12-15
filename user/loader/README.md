# AMD64 userspace ELF loader (Phase 8.5)

`libloader.a` is a task launcher, not a kernel ELF loader or a process server.
The kernel still loads the initial four boot images. After startup, a caller
with a valid Mach task capability can create an empty child task, populate it
using the original Mach VM RPCs and resume its initial thread. The embedded
loader regression image is ordinary data inside the supervisor, not an extra
Multiboot image. No new trap or BSD libc is required.

## Build and use

```
make user-loader user-sdk
make check-mach-loader
make check
make run-kernel
make run-bootstrap-ata
```

The SDK exports `mach_loader.h` and `libloader.a`. Link `libloader.a` before
`libmach.a` (or `libmach_sa.a`); a CRT-based caller also links `crt0.o` and
`libcrt.a` as usual. The loaded program uses the existing SDK static linker
script and CRT. Example (image bytes already resident in the caller):

```c
struct mach_elf_task child = {0};
const char *const argv[] = {"hello", "argument", 0};
const char *const envp[] = {"MACH=1", 0};
kern_return_t kr = mach_elf_launch(image, size, argv, envp,
    public_bootstrap_port, &child);
/* On success the caller owns task/thread send rights. */
```

`mach_elf_terminate` stops the task and drops its handles;
`mach_elf_release` drops owned names without stopping it. On setup failure
rollback terminates the child and releases rights where possible. If a
termination/rights cleanup RPC fails, remaining handles are returned for
caller cleanup; staging-page cleanup is best effort. Do not overwrite an
existing owned handle with a new launch. No wait/exit status API is provided.

The caller must select an appropriate bootstrap special port (NULL clears
it). `task_create(FALSE)` does not inherit the address map; original exception
and registered-port inheritance is retained. This is not a general sandbox or
an automatic privilege-stripping service.

## Implementation structure

The AMD64 implementation separates ELF header decoding, PT_LOAD validation,
PT_TLS validation, argument/auxv construction, remote mapping and thread
startup. `mach_elf_launch` owns staging-page and child-handle cleanup. Helpers
validate without issuing Mach RPCs until the launch plan is accepted. New C
code uses two-space indentation, explicit control-flow braces and an 80-column
target; existing Mach sources retain their local conventions.

## Supported ELF subset

- ELF64 little-endian AMD64 static ET_EXEC, at most 16 program headers;
  file size and total rounded load/stack footprint each bounded to 64 MiB.
- Page-aligned, nonoverlapping PT_LOAD regions, entry in file-backed executable
  bytes, R/RW/RX protections. Mappings start RW (non-executable), then current
  and maximum protection are narrowed. No W+X segment is accepted.
- Initialized data copied page by page, zeroed partial-page tails and
  demand-zero BSS. One temporary staging page in the launcher is reused.
- Optional bounded PT_TLS, validated against its containing PT_LOAD;
  existing CRT initializes local-exec Variant II TLS using auxiliary values.
- 64 KiB RW non-executable stack below 0x70000000, with an unmapped guard
  page; up to 32 argv and 32 envp strings. Strings, pointers and auxv must fit
  together in the top 4 KiB stack page. Initial RSP is 16-byte aligned.
- No ET_DYN, interpreter, dynamic linking, filesystem/exec service, exit
  status, ASLR or process namespace. Unsupported program headers are rejected.

## Original VM RPC subset

The original MIG `vm_read` (2026) and `vm_write` (2027) are enabled for AMD64.
This bring-up intentionally supports only a single aligned 4 KiB page per RPC.
For kernel-bound OOL input, the existing filter accepts vm_write only for the
exact task-port request layout and a non-deallocating, aligned byte descriptor.
No general kernel OOL allowlist relaxation is made. Deliberately malformed
sends can consume the send-once reply right; a low-level client must discard
that cached reply port before a subsequent RPC (covered by the native test).

## Regression

The loader host test links actual libloader code with mock Mach RPCs and
checks ELF/stack/TLS layout, permissions, malformed images and setup rollback.
The native kernel regression separately exercises real original MIG remote
page writes/reads, COW snapshots, malformed page shapes and RX protection.
Neither is a substitute for actual CPL3 execution.

`run-bootstrap-ata` additionally launches a separate CRT application, checks
argv/envp, initialized data, BSS, static TLS and RPC, checks protection and
terminates it. Bundle version `MACHBT05` requires rebuilding all four boot
images and the kernel together. Expected milestone:

```
Mach loader: userspace ELF / argv / envp / static TLS / W^X / task lifecycle PASS
```

Bootstrap namespace/loader failure ID = 7490 + step for loader failures:
1 report port, 2 truncated ELF rejection, 3 launch, 4 child report (6820
expected; 6821 indicates the child rejected a runtime check), 5 protections,
6 termination, 7 report cleanup. Existing namespace failures retain their
previous IDs. The final persistent-service log is emitted only after both
namespace and loader regressions succeed.
