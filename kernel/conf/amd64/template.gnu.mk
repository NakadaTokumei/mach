# AMD64 machine-dependent compilation and linking policy.
include $(ROOT)/kernel/conf/amd64/flags.gnu.mk

KERNEL_ARCH_CPPFLAGS := -DAMD64_IPC_BOOT -DAMD64_SCHED_BOOT -DAMD64_USER_TRAPS
KERNEL_AS_CPPFLAGS := -DAMD64_VM_BOOT
KERNEL_EXTRA_RULES := $(ROOT)/user/libmach/amd64/build.gnu.mk
KERNEL_MACHINE_CFLAGS := $(MACHINE_CFLAGS) -fcommon -Wno-extra-tokens \
    -Wno-ignored-qualifiers -Wno-deprecated-non-prototype
KERNEL_LINKER_SCRIPT := $(KERNEL)/amd64/probe.ld
KERNEL_LDFLAGS := -m elf_x86_64 -nostdlib --gc-sections --build-id=none \
    -z max-page-size=0x1000

# Bootstrap and test modes are AMD64-specific, not common make policy.
BUILD_MODE ?= kernel
VM_BOOT_PORT_MIG ?= 1
ifneq ($(filter $(BUILD_MODE),kernel native),$(BUILD_MODE))
$(error Unsupported BUILD_MODE=$(BUILD_MODE))
endif
ifneq ($(filter $(VM_BOOT_PORT_MIG),0 1),$(VM_BOOT_PORT_MIG))
$(error VM_BOOT_PORT_MIG must be 0 or 1)
endif

# The diagnostic configuration is separate and never replaces the normal image.
BUILD_DIR := $(CONFIG_DIR)
ifeq ($(BUILD_MODE),native)
BUILD_DIR := $(CONFIG_DIR)/native
else ifeq ($(VM_BOOT_PORT_MIG),0)
BUILD_DIR := $(CONFIG_DIR)/diagnostic
endif
KERNEL_OBJ := $(BUILD_DIR)/obj$(if $(filter 0,$(VM_BOOT_PORT_MIG)),-no-port-mig)

ifeq ($(VM_BOOT_PORT_MIG),1)
KERNEL_ARCH_CPPFLAGS += -DAMD64_IPC_BOOT_PORT_MIG
endif
ifeq ($(BUILD_MODE),native)
KERNEL_EXTRA_CFLAGS += -DAMD64_VM_NATIVE_TEST
endif

ifeq ($(VM_BOOT_PORT_MIG),0)
KERNEL_EXCLUDED += mach_port_server.o mach_boot_server.o device_server.o
endif

# Linux model substitutes privileged hardware and the boot entry only.
# This is a test exclusion list, not an alternative kernel source manifest.
ifeq ($(BUILD_MODE),native)
KERNEL_EXCLUDED += descriptor.o segmentation.o segments.o trap.o trap_entry.o \
    console.o pmap_hw.o start.o _setjmp.o vm_boot.o
KERNEL_TEST_RULES := $(ROOT)/tests/modern/amd64-native.mk
endif

.PHONY: check-source-manifest
check-source-manifest:
	$(PYTHON) $(ROOT)/tests/modern/config-manifest.py $(CONFIG_DIR) \
	    $(foreach obj,$(SELECTED_OBJS),$($(obj)_SOURCE))
