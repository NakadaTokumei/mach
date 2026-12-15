#!/usr/bin/env python3
"""Check root orchestration independently of the generated kernel makefile."""

import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def plan(out, *args, cwd=ROOT):
    env = os.environ.copy()
    for key in ("MAKEFLAGS", "MFLAGS", "MAKEOVERRIDES", "GNUMAKEFLAGS"):
        env.pop(key, None)
    # GNU Make executes recursive recipes even with -n. Echo the child command
    # because the real config directory does not exist in a fresh dry-run.
    return subprocess.check_output(
        ["make", "--no-print-directory", "-n", "MAKE=echo", f"OUT={out}", *args],
        cwd=cwd, env=env, text=True, stderr=subprocess.STDOUT,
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

        # The directory aggregate derives its outputs from the leaf Makefiles.
        host = plan(out, "ARCH=amd64", "host-tools")
        require(host, "/bin/migcom", "/bin/config", "/bin/makeboot", "/bin/doconf")
        exclude(host, "-f Makefile.internal", "files.bootstrap")
        host_dir = plan(out, "ARCH=amd64", "build-dir/kernel/src")
        assert host == host_dir, "host-tools and directory aggregate differ"

        # A module owns its real recipes even when invoked directly.
        for module, outputs, unrelated in (
            ("doconf", ("/bin/doconf",), ("/bin/config", "/bin/migcom", "/bin/makeboot")),
            ("config", ("/bin/config", "gram.y", "parse.l"), ("/bin/doconf", "/bin/migcom", "/bin/makeboot")),
            ("mig", ("/bin/migcom", "parser.y", "lexxer.l"), ("/bin/config", "/bin/doconf", "/bin/makeboot")),
            ("makeboot", ("/bin/makeboot", "i386/exec.c"), ("/bin/config", "/bin/migcom", "/bin/doconf")),
        ):
            direct = plan(out, "ARCH=amd64", cwd=ROOT / "kernel/src" / module)
            selected = plan(out, "ARCH=amd64", f"build-dir/kernel/src/{module}")
            assert direct == selected, f"{module}: direct and parent rules differ"
            require(direct, *outputs)
            exclude(direct, *unrelated, "echo -C", "-f Makefile.internal")

        # doconf alone must remain independent of the config parser and MIG.
        target_config = plan(out, "ARCH=amd64", "target-config")
        require(target_config, "/bin/doconf", f"{conf}/AMD64.tmp")
        exclude(target_config, "bison -d", "flex -o", "/bin/config", "/bin/migcom")

        # Configuration stages its inputs and invokes only the original tools.
        config_only = plan(out, "ARCH=amd64", "configure")
        require(config_only, "files.bootstrap", f"{conf}/conf/amd64/files",
                f"{conf}/conf/amd64/template.mk", "/bin/config -o .. -c conf",
                f"ln -sfn Makefile.internal {conf}/Makefile")
        exclude(config_only, "/bin/migcom", "-f Makefile.internal", "qemu-system")
        direct_conf = plan(out, "ARCH=amd64", "configure", cwd=ROOT / "kernel/conf")
        require(direct_conf, "/bin/doconf", "/bin/config -o .. -c conf")
        exclude(direct_conf, "/bin/migcom", "/bin/makeboot", "-f Makefile.internal")

        # Multiple user goals must use one configured writer, not one per goal.
        multi = plan(out, "ARCH=amd64", "all", "user-libmach", "user-rpc",
                     "user-bootstrap")
        assert multi.count(f"-C {conf} -f Makefile.internal") == 1, multi
        user_only = plan(out, "ARCH=amd64", "user-libmach", "user-rpc",
                         "user-bootstrap")
        assert user_only.count(f"-C {conf} -f Makefile.internal") == 1, user_only
        require(user_only, "user-libmach user-rpc user-bootstrap")
        exclude(user_only, "VM_BOOT_PORT_MIG=1 all")

        # Pure libmach helper tests share the configured writer, and do not
        # trigger a kernel or bootstrap build when requested alone.
        helper = plan(out, "ARCH=amd64", "check-libmach-helpers")
        require(helper, "VM_BOOT_PORT_MIG=1 check-libmach-helpers")
        exclude(helper, "VM_BOOT_PORT_MIG=1 all", "user-bootstrap", "user-rpc")
        mixed = plan(out, "ARCH=amd64", "user-libmach", "check-libmach-helpers")
        assert mixed.count(f"-C {conf} -f Makefile.internal") == 1, mixed
        require(mixed, "user-libmach check-libmach-helpers")

        sdk = plan(out, "ARCH=amd64", "user-sdk", "check-libmach-server", "check-mach-sdk")
        assert sdk.count(f"-C {conf} -f Makefile.internal") == 1, sdk
        require(sdk, "user-sdk check-libmach-server check-mach-sdk")
        exclude(sdk, "VM_BOOT_PORT_MIG=1 all", "user-bootstrap", "user-rpc")

        crt = plan(out, "ARCH=amd64", "user-crt", "check-mach-crt", "user-sdk")
        assert crt.count(f"-C {conf} -f Makefile.internal") == 1, crt
        require(crt, "user-crt check-mach-crt user-sdk")
        exclude(crt, "VM_BOOT_PORT_MIG=1 all", "user-bootstrap", "user-rpc")

        threads = plan(out, "ARCH=amd64", "user-threads", "check-mach-threads", "user-sdk")
        assert threads.count(f"-C {conf} -f Makefile.internal") == 1, threads
        require(threads, "user-threads check-mach-threads user-sdk")
        exclude(threads, "VM_BOOT_PORT_MIG=1 all", "user-bootstrap", "user-rpc")

        sa = plan(out, "ARCH=amd64", "user-libmach-sa", "check-mach-sa", "user-sdk")
        assert sa.count(f"-C {conf} -f Makefile.internal") == 1, sa
        require(sa, "user-libmach-sa check-mach-sa user-sdk")
        exclude(sa, "VM_BOOT_PORT_MIG=1 all", "user-bootstrap", "user-rpc")

        loader = plan(out, "ARCH=amd64", "user-loader", "check-mach-loader", "user-sdk")
        assert loader.count(f"-C {conf} -f Makefile.internal") == 1, loader
        require(loader, "user-loader check-mach-loader user-sdk")
        exclude(loader, "VM_BOOT_PORT_MIG=1 all", "user-bootstrap", "user-rpc")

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
    print("GNU Make directory aggregates / isolated leaf entry / config handoff: PASS (dry-run)")


if __name__ == "__main__":
    main()
