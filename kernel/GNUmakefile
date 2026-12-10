# Kernel build orchestration; configuration owns the linked source list.
.DEFAULT_GOAL := all
.DELETE_ON_ERROR:
include $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../Makeconf.gnu)

# Public build and check targets ----------------------------------------------
.PHONY: all host-tools configure kernel-smoke check check-core clean
all: host-tools
check: all check-core mig-smoke check-build-graph

ifeq ($(ARCH),amd64)
# The bootable VM/IPC kernel is the normal build, not the architecture probe.
all: mach-kernel
check: check-config-build mach-mig-objects mach-config-objects check-mach-ipc check-mach-ipc-native $(if $(filter 0,$(VM_BOOT_PORT_MIG)),,check-mach-bootstrap)
else
# i386 is still a compile-only port; do not imply a bootable kernel exists.
all: configure kernel-smoke mig-smoke
endif

include $(KERNEL)/src/GNUmakefile
include $(CONF)/GNUmakefile
include $(CONF)/$(ARCH)/targets.gnu.mk
include $(ROOT)/tests/modern/mig-smoke.mk

# Core checks intentionally do not need Bison, Flex, or QEMU.
.PHONY: host-tools-core check-build-graph
host-tools-core: $(HOST_BIN)/makeboot $(HOST_BIN)/doconf $(HOST_BIN)/mig \
    $(filter-out %/parser.o %/lexxer.o,$(MIG_OBJS))

check-core: host-tools-core kernel-smoke
	$(PYTHON) $(ROOT)/tests/modern/makeboot.py $(HOST_BIN)/makeboot

check-build-graph:
	$(PYTHON) $(ROOT)/tests/modern/make-graph.py

clean:
	rm -rf -- '$(HOST)' '$(OBJ)'
