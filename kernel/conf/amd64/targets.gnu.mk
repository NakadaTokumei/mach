# AMD64 target policy and module selection.
# The bootable VM/IPC kernel is the normal AMD64 build.
$(call dir-target,$(KERNEL)): mach-kernel

include $(ROOT)/kernel/conf/amd64/flags.gnu.mk
MACHINE_OBJS := descriptor.o segmentation.o segments.o trap.o trap_entry.o \
    console.o context.o cswitch.o pmap.o physmem.o pmap_hw.o mach_pmap.o

QEMU ?= qemu-system-x86_64
QEMU_MEMORY ?= 128M
QEMU_CPU ?= qemu64
QEMU_FLAGS := -machine pc -cpu $(QEMU_CPU) -m $(QEMU_MEMORY) -smp 1 \
    -display none -serial stdio -monitor none -no-reboot -no-shutdown \
    -device isa-debug-exit,iobase=0xf4,iosize=0x04
QEMU_EXTRA ?=
include $(ROOT)/tests/modern/amd64-coverage.mk
include $(ROOT)/kernel/conf/amd64/kernel-targets.gnu.mk
include $(ROOT)/tests/modern/amd64-probe.mk

check-core: check-amd64
