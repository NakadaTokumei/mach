#!/usr/bin/env python3
"""Check root orchestration independently of the generated kernel makefile."""

import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def plan(out, *args):
    env = os.environ.copy()
    for key in ("MAKEFLAGS", "MFLAGS", "MAKEOVERRIDES", "GNUMAKEFLAGS"):
        env.pop(key, None)
    # GNU Make executes recursive recipes even with -n. Echo the child command
    # because the real config directory does not exist in a fresh dry-run.
    return subprocess.check_output(
        ["make", "--no-print-directory", "-n", "MAKE=echo", f"OUT={out}", *args],
        cwd=ROOT, env=env, text=True, stderr=subprocess.STDOUT,
    )


def require(text, *parts):
    for part in parts:
        assert part in text, f"missing build step: {part}"


def exclude(text, *parts):
    for part in parts:
        assert part not in text, f"unexpected build step: {part}"


def main():
    with tempfile.TemporaryDirectory(prefix="mach-make-graph-") as out:
        conf = f"{out}/amd64/config/AMD64"
        normal = plan(out, "ARCH=amd64")
        require(normal, "/bin/config", "/bin/migcom", "/bin/makeboot",
                "files.bootstrap", "template.gnu.mk", f"-C {conf} -f Makefile.internal")
        exclude(normal, "qemu-system", "/mach-amd64-probe.elf", "/mig-smoke/",
                "/configured-objects/", "/mach-objects/", "/mig-objects/")

        core = plan(out, "ARCH=amd64", "check-core")
        require(core, "/mach-amd64-probe.elf", "/mach-objects/", "makeboot.py")
        exclude(core, "bison -d", "flex -o", "-f Makefile.internal", "qemu-system")

        configured = plan(out, "ARCH=amd64", "mach-config-objects")
        require(configured, "/configured-objects/kern/startup.o", "/bin/config")
        exclude(configured, "-f Makefile.internal")

        ipc = plan(out, "ARCH=amd64", "run-kernel")
        require(ipc, f"-C {conf} -f Makefile.internal", "--port-mig",
                f"-kernel {conf}/mach_kernel.mb")
        probe = plan(out, "ARCH=amd64", "run")
        require(probe, f"-kernel {out}/amd64/mach-amd64-probe.mb")
        exclude(probe, "-f Makefile.internal")

        legacy = plan(out, "ARCH=i386")
        require(legacy, "/i386/smoke/strings.o", "/i386/smoke/_setjmp.o",
                "/i386/smoke/abi.o", "/i386/mig-smoke")
        exclude(legacy, "-f Makefile.internal", "files.bootstrap")
    print("GNU Make root orchestration / config handoff / separate checks: PASS (dry-run)")


if __name__ == "__main__":
    main()
