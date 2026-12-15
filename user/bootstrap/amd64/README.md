# AMD64 initial bootstrap environment

The MK83A `bootstrap/mach/bootstrap.defs` privileged-ports RPC is built
with the original MIG compiler. The inherited public bootstrap port is
not a privilege grant. The initial task owns a separate admin endpoint,
which it may explicitly install as a trusted startup task's bootstrap
special port. Only that endpoint answers `bootstrap_privileged_ports`.

The local `service_registry.defs` extension (ID 6800) is deliberately
separate from the historical ABI. Public clients can look up a name and
receive a copied send right. The supervisor registers names locally; it
transfers one existing send uref per successful registration. The table
is bounded to eight entries with NUL-terminated names of at most 31
bytes. A private notification port receives dead-name notifications and
reclaims each registered send/dead-name reference. Operations run on the
bootstrap receive loop; no concurrent registry access is supported.

`bootstrap.bundle` is a single Multiboot module with four static ELF64
files. The 40-byte little-endian header (`MACHBT05`, followed by four
file lengths) precedes the bootstrap, echo, default pager and exception
server images in that order. `MACHBT01` through `MACHBT04` are deliberately rejected; rebuild
all images and the bundle together. The kernel checks the size and ELF
constraints, creates independent task address spaces and passes the
three preloaded service task capabilities to the supervisor. The
supervisor creates and resumes their threads using `launcher.c`.
No privileged host or device master right is granted to those tasks.

The default pager (`default_pager.c`) owns its memory-object receive
rights, port set and bounded RAM backing store. The supervisor alone
registers the manager using its host-privileged capability. The AMD64
MIG subset uses COPY_SEND rather than MAKE_SEND for the manager argument
because the supervisor does not own the pager's receive right. Both
translate to PORT_SEND in the kernel; the original message ID, layout,
reply and host privilege conversion are unchanged. The legacy source
`mach/mach.defs` retains its original declaration. The
exception server (`exception_server.c`) owns the exception receive
right and dispatches the original `exc.defs` interface. The initial
private probe verifies UD, LP64 page fault, breakpoint and state
recovery before rejecting the last exception; subsequent exceptions
are rejected rather than guessed at or resumed. The supervisor
installs that endpoint as its task exception port and tests inheritance
with a second independent probe. The startup status capability is a
private bootstrap special port, cleared by each service at startup.
After the startup reports are consumed, the supervisor releases its
local startup rights. The services remain in their own receive loops.

The existing CPL3 regression runs the original privileged RPC on a
trusted child, rejects it on the public endpoint, looks up the echo
service, performs an IPC round trip to the independent ELF, terminates
that task, and verifies dead-name cleanup and name reuse. The registry
then remains available on the persistent port set. The test echo service
itself is terminated by the regression.

Run `make check-mach-bootstrap` and `make check-mach-device-native` for
structural and existing native regression checks. `make run-bootstrap`
and `make run-bootstrap-ata` boot the bundle for actual CPL3 coverage.
The namespace success log is emitted only after report ID 6703;
failures report `6790 + 500 + step` (namespace init: 7290, namespace
checks: 7291–7301, port-set join: 7302). The exception check reports
`6790 + 100 + step`, and default pager failures use `6790 + 300 + step`.
A second default pager round trip runs after the namespace loop has
started, proving that it does not need to dispatch pager requests.

Current scope: fixed four-image bundle, local registration, preloaded
static task launch, RAM-backed default pager and a reject-by-default
exception service with a bring-up probe policy. A general userspace ELF
loader, dynamic service registration, automatic restart, production
exception policies, wired pager memory, automatic pageout and disk
backing remain outside the initial bootstrap-isolation phase. APIC/SMP remain outside this port.

## AMD64 userspace ABI (Phase 7.6)

The UP kernel uses eager FXSAVE64/FXRSTOR64 at thread context switches.
It requires x87, FXSR and SSE2, enables CR0.MP/NE and CR4.OSFXSR/
OSXMMEXCPT, and leaves AVX/OSXSAVE and FSGSBASE disabled. Kernel C,
interrupt handlers and the integer-only libmach test fixtures still build
without FP/SIMD. Do not use SIMD in kernel code without a separate kernel
FP ownership protocol. The zone-backed PCB aligns its 512-byte save image
explicitly; a new thread starts with empty x87 tags and zero data registers.

The existing AMD64_THREAD_STATE integer flavor is unchanged. Two additional
flavors use the original thread_get_state/thread_set_state MIG routines:

* AMD64_FLOAT_STATE: 64 natural_t words (FXSAVE64 layout). Only a stopped,
  non-current user thread may be inspected/changed; MXCSR reserved bits are
  rejected and the kernel supplies the MXCSR mask and clears reserved bytes.
* AMD64_TLS_STATE: one natural_t (FS base). Zero disables the TLS anchor;
  nonzero addresses must be in the user VM range. The original MI routines
  additionally permit this flavor for the current AMD64 user thread, so a
  CRT can install its own TLS base. The live FS MSR is updated at splsched.
  FS/GS selectors and GS base are not part of this ABI and are reset on
  switch. This is FS-based TLS support, not a full ELF PT_TLS loader or TCB
  allocation/runtime implementation.

`make check-mach-abi-native` checks state validation and original MIG
roundtrips in the Linux model. It intentionally does not touch host FS or
execute privileged context switching. `make check-mach-abi` checks the
kernel and independent ELF images. `make run-bootstrap-ata` additionally
runs two CPL3 workers with different x87, MXCSR, XMM15 and TLS values across
blocking IPC, inspects their saved state via MIG, tests self TLS changes,
and runs compiled SSE2 scalar C arithmetic. `make run-kernel` exercises
native-style RPC regression on the hardware kernel. Real CPU quirks,
AVX/XSAVE, SMP, GS TLS and ELF PT_TLS are outside this bring-up scope.

## Phase 8.2 — CRT-backed echo service

The echo image uses `crt0.o`, `libcrt.a` and compiler-generated static TLS
accesses. The kernel prepares the initial stack with an opt-in CRT loader;
the supervisor starts the echo thread at `BOOT_SERVER_TOP -
MACH_STARTUP_STACK_SIZE` and passes its receive right in RDI. The other
three images retain their existing startup ABI. See `user/crt/README.md`.

Phase 8.3 extends the CRT echo fixture with two joinable C Threads workers.
The new image checks TLS isolation, mutex/condition synchronization and separate
MIG reply ports before it accepts the namespace echo RPC. The MACHBT04 loader
format remains unchanged; rebuild the complete bundle for this check.

Phase 8.4 links the echo image against `libmach_sa.a` and runs standalone
formatting, memory, allocator (including both C Threads workers), nonlocal
jump, exit-handler and privilege-rejection checks before serving echo RPC.
The larger echo image moves its data to 0x41005000 and guarded stack to
0x41007000–0x4100b000. MACHBT04 requires rebuilding the kernel and bundle.

Phase 8.5 keeps the four-image boot bundle but embeds a separate static ELF
inside the supervisor. The supervisor launches it using `libloader.a` and
original Mach VM/task/thread RPCs, not a fifth kernel-preloaded task.
`MACHBT05` requires rebuilding the kernel and bundle together. See
`user/loader/README.md` for the loader contract and regression status IDs.
