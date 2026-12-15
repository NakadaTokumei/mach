# Public entry points for the config-generated kernel makefile.
VM_BOOT_PORT_MIG ?= 1
KERNEL_IMAGE_DIR := $(CONFIG_DIR)$(if $(filter 0,$(VM_BOOT_PORT_MIG)),/diagnostic)
VM_BOOT_ELF := $(KERNEL_IMAGE_DIR)/mach_kernel.elf
VM_BOOT_MB := $(KERNEL_IMAGE_DIR)/mach_kernel.mb
KERNEL_MAKE = $(MAKE) -C $(CONFIG_DIR) -f Makefile.internal \
    OUT=$(OUT) ARCH=$(ARCH) CONFIG=$(CONFIG) VM_BOOT_PORT_MIG=$(VM_BOOT_PORT_MIG)

.PHONY: mach-kernel kernel kernel_only kernel-only check-mach-vm check-mach-ipc run-kernel
# The configured graph is the sole writer of kernel and user outputs.
# A user-only invocation builds only the requested goals. Mixed requests use
# the normal kernel build and share one recursive make (also with -j).
USER_GOALS := user-libmach user-rpc user-bootstrap check-libmach-helpers \
    user-sdk user-crt check-mach-sdk check-libmach-server check-mach-crt user-threads check-mach-threads user-libmach-sa check-mach-sa user-loader check-mach-loader
CONFIG_GOALS := all user-rpc $(if $(filter 1,$(VM_BOOT_PORT_MIG)),user-bootstrap)
ifneq ($(strip $(MAKECMDGOALS)),)
ifeq ($(filter-out $(USER_GOALS),$(MAKECMDGOALS)),)
CONFIG_GOALS := $(MAKECMDGOALS)
else
CONFIG_GOALS := $(sort $(CONFIG_GOALS) $(filter $(USER_GOALS),$(MAKECMDGOALS)))
endif
endif
ifneq ($(filter check,$(MAKECMDGOALS)),)
CONFIG_GOALS := $(sort $(CONFIG_GOALS) check-libmach-helpers check-libmach-server check-mach-sdk check-mach-crt check-mach-threads check-mach-sa check-mach-loader)
endif

.PHONY: configured-build $(USER_GOALS)
mach-kernel $(USER_GOALS): configured-build
configured-build: configure $(HOST_BIN)/mig $(HOST_BIN)/migcom | $(TARGET_HEADERS)
	$(KERNEL_MAKE) $(CONFIG_GOALS)
kernel kernel_only kernel-only: mach-kernel
check-mach-vm: mach-kernel
	$(PYTHON) $(ROOT)/tests/modern/amd64-image.py $(VM_BOOT_ELF) $(VM_BOOT_MB) --vm-bootstrap --ipc-bootstrap --scheduler --scheduler-services --hardware-clock --preemption --task-vm --user-entry --user-traps --user-faults $(if $(filter 1,$(VM_BOOT_PORT_MIG)),--port-mig --user-rpc)
	$(PYTHON) $(ROOT)/tests/modern/amd64-user-rpc.py $(KERNEL_IMAGE_DIR)/user-rpc
check-mach-ipc: check-mach-vm
run-kernel: check-mach-vm
	$(QEMU) $(QEMU_FLAGS) $(QEMU_EXTRA) -kernel $(VM_BOOT_MB) $(if $(filter 1,$(VM_BOOT_PORT_MIG)),-initrd $(KERNEL_IMAGE_DIR)/user-rpc/port_rpc.elf); rc=$$?; test $$rc -eq 33

.PHONY: check-mach-vm-native check-mach-ipc-native
check-mach-ipc-native: check-mach-vm-native
check-mach-vm-native: configure $(HOST_BIN)/mig $(HOST_BIN)/migcom | $(TARGET_HEADERS)
	$(KERNEL_MAKE) BUILD_MODE=native check-native

.PHONY: check-config-build
check-config-build: configure
	$(KERNEL_MAKE) VM_BOOT_PORT_MIG=1 check-source-manifest

.PHONY: check-mach-scheduler check-mach-scheduler-native
check-mach-scheduler: check-mach-ipc
check-mach-scheduler-native: check-mach-ipc-native

.PHONY: check-mach-scheduler-services check-mach-scheduler-services-native
check-mach-scheduler-services: check-mach-scheduler
check-mach-scheduler-services-native: check-mach-scheduler-native

.PHONY: check-mach-clock check-mach-clock-native
check-mach-clock: check-mach-scheduler-services
check-mach-clock-native: check-mach-scheduler-services-native

.PHONY: check-mach-preemption check-mach-preemption-native
check-mach-preemption: check-mach-clock
check-mach-preemption-native: check-mach-clock-native

.PHONY: check-mach-task-vm check-mach-task-vm-native
check-mach-task-vm: check-mach-preemption
check-mach-task-vm-native: check-mach-preemption-native

.PHONY: check-mach-user check-mach-user-native
check-mach-user: check-mach-task-vm
check-mach-user-native: check-mach-task-vm-native

.PHONY: check-mach-user-traps check-mach-user-traps-native
check-mach-user-traps: check-mach-user
check-mach-user-traps-native: check-mach-user-native

.PHONY: check-mach-user-faults check-mach-user-faults-native
check-mach-user-faults: check-mach-user-traps
check-mach-user-faults-native: check-mach-user-traps-native

.PHONY: check-mach-user-rpc check-mach-user-rpc-native
check-mach-user-rpc: check-mach-user-faults
check-mach-user-rpc-native: check-mach-user-faults-native

.PHONY: user-libmach user-rpc

.PHONY: check-mach-user-elf check-mach-user-elf-native
check-mach-user-elf: check-mach-user-rpc
check-mach-user-elf-native: check-mach-user-rpc-native

.PHONY: user-bootstrap run-bootstrap check-mach-bootstrap check-mach-bootstrap-native
check-mach-bootstrap-native: check-mach-user-elf-native
check-mach-bootstrap: check-mach-user-elf
	@test "$(VM_BOOT_PORT_MIG)" = 1 || { echo "bootstrap requires VM_BOOT_PORT_MIG=1"; exit 1; }
	$(PYTHON) $(ROOT)/tests/modern/amd64-bootstrap.py $(KERNEL_IMAGE_DIR)/user-rpc/bootstrap.elf
run-bootstrap: check-mach-bootstrap
	$(QEMU) $(QEMU_FLAGS) $(QEMU_EXTRA) -kernel $(VM_BOOT_MB) -initrd $(KERNEL_IMAGE_DIR)/user-rpc/bootstrap.bundle -append mach-bootstrap

.PHONY: check-mach-ool check-mach-ool-native
check-mach-ool: check-mach-bootstrap
check-mach-ool-native: check-mach-bootstrap-native

# Phase 7.2: structural checks and the native IPC/continuation regression.
# Actual CPL3 recovery and the MIG exception server run via run-bootstrap.
.PHONY: check-mach-exception check-mach-exception-native
check-mach-exception: check-mach-bootstrap
check-mach-exception-native: check-mach-ool-native

# Phase 7.3a-d: original external memory manager (read-only page-in).
# run-bootstrap exercises the independent CPL3 pager and client.
.PHONY: check-mach-pager check-mach-pager-native
check-mach-pager: check-mach-bootstrap
check-mach-pager-native: check-mach-exception-native

# Phase 7.4: original device service, resident mapping and generated clients.
.PHONY: check-mach-device check-mach-device-native
check-mach-device: check-mach-bootstrap
check-mach-device-native: check-mach-pager-native

# The fixture is disposable and QEMU uses a temporary overlay. The kernel
# driver itself does not implement media writes.
ATA_FIXTURE := $(KERNEL_IMAGE_DIR)/ata-fixture.img
$(ATA_FIXTURE): $(ROOT)/tests/modern/ata-fixture.py
	mkdir -p $(@D)
	$(PYTHON) $< $@
.PHONY: run-bootstrap-ata
run-bootstrap-ata: check-mach-bootstrap $(ATA_FIXTURE)
	$(QEMU) $(QEMU_FLAGS) $(QEMU_EXTRA) -drive file=$(ATA_FIXTURE),format=raw,if=ide,index=0,snapshot=on -kernel $(VM_BOOT_MB) -initrd $(KERNEL_IMAGE_DIR)/user-rpc/bootstrap.bundle -append mach-bootstrap

# Phase 7.6: state validation in the Linux model; actual x87/SSE2/TLS
# switching is exercised by the two CPL3 workers in run-bootstrap.
.PHONY: check-mach-abi check-mach-abi-native
check-mach-abi: check-mach-bootstrap
check-mach-abi-native: check-mach-bootstrap-native
