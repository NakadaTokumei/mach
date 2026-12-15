# Phase 8.3 — freestanding AMD64 C Threads foundation

The original MK83A M:N implementation (`cthreads.c`, `cprocs.c`, `stack.c`,
`malloc.c`, `mig_support.c`, historical headers and MD backends) remains in
place. It depends on a libc/setjmp environment and is not the implementation
linked into this checkpoint. The `amd64/` backend provides a **1:1, joinable
subset** of the historical C Threads API on the existing Mach thread RPCs.
Its test-and-test-and-set spin-lock algorithm follows the original `sync.c`.
It is not a drop-in replacement for the entire CMU library.

* The CRT initializes `mach_init`, static TLS and a private TCB. The original
  C Threads MIG policy is adapted in libmach: transfer the startup reply port
  to the initial TCB, then allocate/cache one receive right per managed thread.
  Legacy register-entry clients keep the global single-thread reply slot.
* Call `cthread_init()` once on the initial CRT thread before spawning. A
  nonzero return denotes success (the current stack, not a replacement stack).
* `cthread_fork` allocates a control record, a 64 KiB stack plus guard page,
  and a fresh TLS block from the original ELF template. It creates a suspended
  Mach thread, sets integer state and FS base through original MIG routines,
  and resumes the thread. No libc allocator or separate scheduler is required.
* `cthread_self`, `cthread_join`, `cthread_exit`, name/data accessors, spin locks,
  mutexes and condition wait/signal/broadcast are provided. `cthread_yield`
  invokes the existing `swtch` Mach trap (-60), now enabled on AMD64. Waits
  use voluntary rescheduling, not a new IPC wait protocol. Use condition waits
  with an associated mutex and a predicate loop.
* A returning worker publishes its result and yields until its one joiner
  terminates it. Only after the thread is halted does the joiner release its
  reply receive right, thread right, stack, TLS and record. A failed termination
  leaves the record intact; `cthread_join_result` exposes that error and permits
  retry. A successful join consumes the handle; concurrent joins, use-after-join,
  and joining the initial thread are not supported. Allocation rollback is
  best effort; if a possibly started thread cannot be terminated its mappings
  are deliberately not freed. Errors from final resource-destruction RPCs are
  not recoverable by the historical pointer-returning join API.
* `mig_dealloc_reply_port` checks that the name belongs to the current cached
  slot and uses a new reply port for the cleanup RPC. Repeated nested cleanup
  failure is bounded (a right can remain until task teardown). No reentrant
  MIG calls in a single thread, fork reset, asynchronous cancellation, or
  unmanaged Mach threads with arbitrary FS base are supported.

`cthread_exit` on the initial thread and return from CRT `main` terminate
the task, so join workers first. Detached threads, cproc multiplexing,
priority/limit/wire APIs, original stack-mask identity, private key APIs,
POSIX pthreads, SMP bring-up and dynamic TLS are deliberately deferred.

## Build and checks

```
make -j8 user-threads user-sdk
make check-mach-threads check-mach-crt check-mach-sdk
make check-mach-abi-native check-mach-abi
make run-bootstrap-ata
```

`libthreads.a` and `cthreads.h` are copied into the relocatable SDK. Link
`crt0.o`, application objects, `libthreads.a`, `libcrt.a`, then `libmach.a`
with the SDK linker script (local-exec TLS, no libc). `make check-mach-threads`
links the real archives to mocked Mach RPCs and uses Linux pthreads to execute
worker entry functions, without modifying host FS or running Mach traps.
It checks failed launch rollback, TLS copies, separate reply slots, signal and
broadcast, failed join retry and resource cleanup. The SDK check is link-only.
The rebuilt echo image exercises real Mach thread creation, FS-based TLS,
concurrent MIG calls and joins before the normal echo RPC can succeed; this
requires QEMU or hardware. Phase 8.3 used MACHBT03; Phase 8.4 increases the echo image aperture and uses MACHBT04.
