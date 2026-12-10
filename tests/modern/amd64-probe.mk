# Standalone architecture and Mach pmap regressions; not the kernel.
PROBE_CONF := $(OBJ)/probe-config
TARGET_CPPFLAGS := -I$(PROBE_CONF) -I$(TARGET_INC) -I$(KERNEL)
MACHINE_TEST_OBJS := machine-test.o test-switch.o
PROBE_OBJS := $(addprefix $(OBJ)/probe/,start.o probe.o _setjmp.o strings.o \
    queue.o abi.o primitives.o $(MACHINE_OBJS) $(MACHINE_TEST_OBJS) \
    traps-test.o traps-asm.o pmap-hw-test.o pmap-hw-asm.o mach-pmap-hw-test.o)
PROBE_ELF := $(OBJ)/mach-amd64-probe.elf
PROBE_MB := $(OBJ)/mach-amd64-probe.mb

$(PROBE_CONF)/cpus.h $(PROBE_CONF)/mach_ldebug.h $(PROBE_CONF)/mach_ipc_compat.h &: $(ROOT)/tests/modern/amd64-probe.mk
	mkdir -p $(PROBE_CONF)
	printf '#define NCPUS 1\n' > $(PROBE_CONF)/cpus.h
	printf '#define MACH_LDEBUG 0\n' > $(PROBE_CONF)/mach_ldebug.h
	printf '#define MACH_IPC_COMPAT 0\n' > $(PROBE_CONF)/mach_ipc_compat.h
PROBE_HEADERS := $(TARGET_HEADERS) $(PROBE_CONF)/cpus.h $(PROBE_CONF)/mach_ldebug.h $(PROBE_CONF)/mach_ipc_compat.h

$(OBJ)/probe/%.o: $(KERNEL)/amd64/%.S | $(PROBE_HEADERS)
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) $(TARGET_CPPFLAGS) -MMD -MP -c $< -o $@
$(OBJ)/probe/%.o: $(KERNEL)/amd64/%.c | $(PROBE_HEADERS)
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) $(TARGET_CFLAGS) $(MACHINE_CFLAGS) $(TARGET_CPPFLAGS) -DKERNEL -MMD -MP -c $< -o $@
$(OBJ)/probe/%.o: $(KERNEL)/kern/%.c | $(PROBE_HEADERS)
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) $(TARGET_CFLAGS) $(TARGET_LEGACY_CFLAGS) $(TARGET_CPPFLAGS) -DKERNEL -MMD -MP -c $< -o $@
$(OBJ)/probe/abi.o: $(ROOT)/tests/modern/abi-amd64.c | $(PROBE_HEADERS)
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) $(TARGET_CPPFLAGS) -std=gnu11 -DMIG_TARGET_AMD64 -I$(MIG_SRC) -MMD -MP -c $< -o $@
$(OBJ)/probe/primitives.o: $(ROOT)/tests/modern/amd64-primitives.c | $(PROBE_HEADERS)
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) $(TARGET_CFLAGS) $(TARGET_CPPFLAGS) -DKERNEL -MMD -MP -c $< -o $@
$(OBJ)/probe/machine-test.o: $(ROOT)/tests/modern/amd64-machine.c | $(PROBE_HEADERS)
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) $(TARGET_CFLAGS) $(TARGET_CPPFLAGS) $(MACHINE_CFLAGS) -MMD -MP -c $< -o $@
$(OBJ)/probe/test-switch.o: $(ROOT)/tests/modern/amd64-test-switch.S | $(PROBE_HEADERS)
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) $(TARGET_CPPFLAGS) -MMD -MP -c $< -o $@
$(OBJ)/probe/traps-test.o: $(ROOT)/tests/modern/amd64-traps.c | $(PROBE_HEADERS)
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) $(TARGET_CFLAGS) $(MACHINE_CFLAGS) $(TARGET_CPPFLAGS) -MMD -MP -c $< -o $@
$(OBJ)/probe/traps-asm.o: $(ROOT)/tests/modern/amd64-traps.S | $(PROBE_HEADERS)
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) $(TARGET_CPPFLAGS) -MMD -MP -c $< -o $@
$(OBJ)/probe/pmap-test.o: $(ROOT)/tests/modern/amd64-pmap.c | $(PROBE_HEADERS)
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) $(TARGET_CFLAGS) $(TARGET_CPPFLAGS) $(MACHINE_CFLAGS) -MMD -MP -c $< -o $@
$(OBJ)/probe/pmap-hw-test.o: $(ROOT)/tests/modern/amd64-pmap-hw.c | $(PROBE_HEADERS)
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) $(TARGET_CFLAGS) $(TARGET_CPPFLAGS) $(MACHINE_CFLAGS) -MMD -MP -c $< -o $@
$(OBJ)/probe/pmap-hw-asm.o: $(ROOT)/tests/modern/amd64-pmap-hw.S | $(PROBE_HEADERS)
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) $(TARGET_CPPFLAGS) -MMD -MP -c $< -o $@
$(OBJ)/probe/mach-pmap-hw-test.o: $(ROOT)/tests/modern/amd64-mach-pmap-hw.c | $(PROBE_HEADERS)
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) $(TARGET_CFLAGS) $(TARGET_CPPFLAGS) $(MACHINE_CFLAGS) -DKERNEL -MMD -MP -c $< -o $@

MACH_PMAP_TEST := $(OBJ)/amd64-mach-pmap-test
$(MACH_PMAP_TEST): $(ROOT)/tests/modern/amd64-mach-pmap.c $(KERNEL)/amd64/mach_pmap.c $(KERNEL)/amd64/pmap.c $(KERNEL)/amd64/physmem.c $(wildcard $(KERNEL)/amd64/*pmap.h $(KERNEL)/amd64/physmem.h $(KERNEL)/mach/vm_*.h $(KERNEL)/mach/amd64/vm_*.h) $(ROOT)/tests/modern/amd64-probe.mk | $(PROBE_HEADERS)
	mkdir -p $(@D)
	$(HOST_CC) $(HOST_CFLAGS) $(MACHINE_CFLAGS) -I$(TARGET_INC) -idirafter $(KERNEL) -DKERNEL $(filter %.c,$^) -o $@
.PHONY: check-mach-pmap
check-mach-pmap: $(MACH_PMAP_TEST)
	$(MACH_PMAP_TEST)

.PHONY: check-mach-pmap-sanitized
check-mach-pmap-sanitized: | $(PROBE_HEADERS)
	mkdir -p $(OBJ)
	$(HOST_CC) $(HOST_TEST_FLAGS) $(MACHINE_CFLAGS) -I$(TARGET_INC) -idirafter $(KERNEL) -DKERNEL \
	    $(ROOT)/tests/modern/amd64-mach-pmap.c $(KERNEL)/amd64/mach_pmap.c \
	    $(KERNEL)/amd64/pmap.c $(KERNEL)/amd64/physmem.c -o $(OBJ)/amd64-mach-pmap-sanitized
	$(OBJ)/amd64-mach-pmap-sanitized

$(OBJ)/probe/linux-start.o: $(ROOT)/tests/modern/amd64-linux-start.S
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) -c $< -o $@
$(OBJ)/amd64-primitives-test: $(addprefix $(OBJ)/probe/,linux-start.o primitives.o _setjmp.o strings.o queue.o descriptor.o context.o cswitch.o pmap.o physmem.o pmap-test.o $(MACHINE_TEST_OBJS))
	$(TARGET_LD) -m elf_x86_64 -static -nostdlib --build-id=none -e _start $^ -o $@

.PHONY: check-amd64-primitives
check-amd64-primitives: $(OBJ)/amd64-primitives-test
	$(OBJ)/amd64-primitives-test
	@echo 'amd64 original strings / queue and setjmp/longjmp: native execution PASS'
	@echo 'amd64 descriptor encodings / cooperative context switch (129 round trips): native execution PASS'
	@echo 'amd64 physmem / pmap model, rollback, isolation, protection, reclamation: native execution PASS'

$(PROBE_ELF): $(PROBE_OBJS) $(KERNEL)/amd64/probe.ld
	$(TARGET_LD) -m elf_x86_64 -nostdlib --build-id=none -z max-page-size=0x1000 -T $(KERNEL)/amd64/probe.ld $(PROBE_OBJS) -o $@
$(PROBE_MB): $(PROBE_ELF)
	$(TARGET_OBJCOPY) -O binary $< $@

.PHONY: amd64-probe check-amd64 run run-debug
amd64-probe kernel-smoke: $(PROBE_MB)
check-amd64: amd64-probe check-amd64-primitives check-mach-pmap
	$(PYTHON) $(ROOT)/tests/modern/amd64-image.py $(PROBE_ELF) $(PROBE_MB)
run: check-amd64
	$(QEMU) $(QEMU_FLAGS) $(QEMU_EXTRA) -kernel $(PROBE_MB); rc=$$?; test $$rc -eq 33
run-debug: check-amd64
	$(QEMU) $(QEMU_FLAGS) $(QEMU_EXTRA) -S -s -kernel $(PROBE_MB); rc=$$?; test $$rc -eq 33

-include $(PROBE_OBJS:.o=.d) $(OBJ)/probe/pmap-test.d
