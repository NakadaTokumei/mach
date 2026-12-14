# Independent userspace library and fixed-address test program; no kernel
# objects or KERNEL defines may enter this archive.
USER_RPC_DIR := $(BUILD_DIR)/user-rpc
USER_RPC_GEN := $(USER_RPC_DIR)/include
USER_RPC_LIB := $(ROOT)/user/libmach
USER_RPC_TEST := $(ROOT)/user/tests/amd64
USER_RPC_CFLAGS := $(TARGET_FLAGS) $(TARGET_CFLAGS) -ffunction-sections -fdata-sections \
    -DAMD64_USER_LIBMACH -I$(USER_RPC_GEN) -I$(USER_RPC_GEN)/mach -I$(USER_RPC_GEN)/device -I$(TARGET_INC) -I$(KERNEL) -I$(USER_RPC_LIB)
ifeq ($(BUILD_MODE),native)
USER_RPC_CFLAGS += -DAMD64_RPC_NATIVE
endif
USER_RPC_OBJS := $(addprefix $(USER_RPC_DIR)/,mach_msg.o mig_support.o mach_port_user.o mach_user.o mach_traps.o memory.o exc_user.o exc_server.o memory_object_server.o memory_object_default_server.o device_user.o mig_strncpy.o)
USER_RPC_RULES := $(ROOT)/user/libmach/amd64/build.gnu.mk $(ROOT)/Makeconf.gnu
USER_MIG_SUBSET := $(ROOT)/user/libmach/amd64/mig_subset.py
$(USER_RPC_DIR)/%.defs: $(KERNEL)/mach/%.defs $(USER_MIG_SUBSET)
	$(PYTHON) $(USER_MIG_SUBSET) $< $@
# Use identical original declarations and message IDs for client and server.
$(USER_RPC_GEN)/mach/mach_port.h $(USER_RPC_DIR)/mach_port_user.c &: $(USER_RPC_DIR)/mach_port.defs $(MIG_DEFS) $(HOST_BIN)/mig $(HOST_BIN)/migcom | $(TARGET_INC)/mach/machine
	mkdir -p $(USER_RPC_GEN)/mach
	cd $(USER_RPC_DIR) && $(HOST_BIN)/mig -cc '$(TARGET_CC) -E -x c --target=$(TARGET_TRIPLE)' -I$(TARGET_INC) -I$(KERNEL) -header $(USER_RPC_GEN)/mach/mach_port.h -user $(USER_RPC_DIR)/mach_port_user.c -server /dev/null $<
$(USER_RPC_GEN)/mach/mach_interface.h $(USER_RPC_DIR)/mach_user.c &: $(USER_RPC_DIR)/mach.defs $(MIG_DEFS) $(HOST_BIN)/mig $(HOST_BIN)/migcom | $(TARGET_INC)/mach/machine
	mkdir -p $(USER_RPC_GEN)/mach
	cd $(USER_RPC_DIR) && $(HOST_BIN)/mig -cc '$(TARGET_CC) -E -x c --target=$(TARGET_TRIPLE)' -I$(TARGET_INC) -I$(KERNEL) -header $(USER_RPC_GEN)/mach/mach_interface.h -user $(USER_RPC_DIR)/mach_user.c -server /dev/null $<
$(MIG_GEN)/mach/mach_boot_server.c: $(USER_RPC_DIR)/mach.defs $(MIG_DEFS) $(HOST_BIN)/mig $(HOST_BIN)/migcom $(CONFIG_MANIFEST) | $(TARGET_INC)/mach/machine
	mkdir -p $(@D)
	cd $(MIG_GEN) && $(MIG_DRIVER) -DKERNEL_SERVER -header /dev/null -user /dev/null -server $@ $<
# Original exception interface: the kernel synthesizes the original request;
# userspace gets both the standard client and the generated server dispatcher.
$(USER_RPC_GEN)/mach/exc.h $(USER_RPC_DIR)/exc_user.c $(USER_RPC_DIR)/exc_server.c &: $(KERNEL)/mach/exc.defs $(MIG_DEFS) $(HOST_BIN)/mig $(HOST_BIN)/migcom | $(TARGET_INC)/mach/machine
	mkdir -p $(USER_RPC_GEN)/mach
	cd $(USER_RPC_DIR) && $(HOST_BIN)/mig -cc '$(TARGET_CC) -E -x c --target=$(TARGET_TRIPLE)' -I$(TARGET_INC) -I$(KERNEL) -header $(USER_RPC_GEN)/mach/exc.h -user $(USER_RPC_DIR)/exc_user.c -server $(USER_RPC_DIR)/exc_server.c $<
$(USER_RPC_DIR)/exc_user.o: $(USER_RPC_DIR)/exc_user.c $(USER_RPC_GEN)/mach/exc.h $(USER_RPC_RULES)
	$(TARGET_CC) $(USER_RPC_CFLAGS) $(TARGET_LEGACY_CFLAGS) -MMD -MP -c $< -o $@
$(USER_RPC_DIR)/exc_server.o: $(USER_RPC_DIR)/exc_server.c $(USER_RPC_GEN)/mach/exc.h $(USER_RPC_RULES)
	$(TARGET_CC) $(USER_RPC_CFLAGS) $(TARGET_LEGACY_CFLAGS) -MMD -MP -c $< -o $@
# Original external-pager callbacks, with all unused routine IDs preserved.
$(USER_RPC_GEN)/mach/pager_callbacks.h $(USER_RPC_DIR)/memory_object_server.c &: $(USER_RPC_DIR)/memory_object.defs $(MIG_DEFS) $(HOST_BIN)/mig $(HOST_BIN)/migcom | $(TARGET_INC)/mach/machine
	mkdir -p $(USER_RPC_GEN)/mach
	cd $(USER_RPC_DIR) && $(HOST_BIN)/mig -cc '$(TARGET_CC) -E -x c --target=$(TARGET_TRIPLE)' -I$(TARGET_INC) -I$(KERNEL) -header $(USER_RPC_GEN)/mach/pager_callbacks.h -user /dev/null -server $(USER_RPC_DIR)/memory_object_server.c $<
$(USER_RPC_DIR)/memory_object_server.o: $(USER_RPC_DIR)/memory_object_server.c $(USER_RPC_GEN)/mach/pager_callbacks.h $(USER_RPC_RULES)
	$(TARGET_CC) $(USER_RPC_CFLAGS) $(TARGET_LEGACY_CFLAGS) -MMD -MP -c $< -o $@
# Original default-manager callbacks.
$(USER_RPC_GEN)/mach/default_pager_callbacks.h $(USER_RPC_DIR)/memory_object_default_server.c &: $(USER_RPC_DIR)/memory_object_default.defs $(MIG_DEFS) $(HOST_BIN)/mig $(HOST_BIN)/migcom | $(TARGET_INC)/mach/machine
	mkdir -p $(USER_RPC_GEN)/mach
	cd $(USER_RPC_DIR) && $(HOST_BIN)/mig -cc '$(TARGET_CC) -E -x c --target=$(TARGET_TRIPLE)' -I$(TARGET_INC) -I$(KERNEL) -header $(USER_RPC_GEN)/mach/default_pager_callbacks.h -user /dev/null -server $(USER_RPC_DIR)/memory_object_default_server.c $<
$(USER_RPC_DIR)/memory_object_default_server.o: $(USER_RPC_DIR)/memory_object_default_server.c $(USER_RPC_GEN)/mach/default_pager_callbacks.h $(USER_RPC_RULES)
	$(TARGET_CC) $(USER_RPC_CFLAGS) $(TARGET_LEGACY_CFLAGS) -MMD -MP -c $< -o $@
$(USER_RPC_DIR)/mach_msg.o: $(USER_RPC_LIB)/mach_msg.c $(USER_RPC_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(USER_RPC_CFLAGS) $(TARGET_LEGACY_CFLAGS) -MMD -MP -c $< -o $@
$(USER_RPC_DIR)/mig_support.o: $(USER_RPC_LIB)/mig_support.c $(USER_RPC_GEN)/mach/mach_port.h $(USER_RPC_RULES)
	$(TARGET_CC) $(USER_RPC_CFLAGS) $(TARGET_LEGACY_CFLAGS) -MMD -MP -c $< -o $@
$(USER_RPC_DIR)/mach_port_user.o: $(USER_RPC_DIR)/mach_port_user.c $(USER_RPC_GEN)/mach/mach_port.h $(USER_RPC_RULES)
	$(TARGET_CC) $(USER_RPC_CFLAGS) $(TARGET_LEGACY_CFLAGS) -MMD -MP -c $< -o $@
$(USER_RPC_DIR)/mach_user.o: $(USER_RPC_DIR)/mach_user.c $(USER_RPC_GEN)/mach/mach_interface.h $(USER_RPC_RULES)
	$(TARGET_CC) $(USER_RPC_CFLAGS) $(TARGET_LEGACY_CFLAGS) -MMD -MP -c $< -o $@
$(USER_RPC_DIR)/mach_traps.o: $(USER_RPC_LIB)/amd64/mach_traps.S $(USER_RPC_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(USER_RPC_CFLAGS) -c $< -o $@
$(USER_RPC_DIR)/memory.o: $(USER_RPC_LIB)/amd64/memory.c $(USER_RPC_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(USER_RPC_CFLAGS) -std=gnu11 -Wall -Wextra -Werror -MMD -MP -c $< -o $@
TARGET_AR ?= llvm-ar
$(USER_RPC_DIR)/libmach.a: $(USER_RPC_OBJS)
	$(TARGET_AR) rcs $@ $^
$(USER_RPC_DIR)/port_rpc.o: $(USER_RPC_TEST)/port_rpc.c $(USER_RPC_GEN)/mach/mach_port.h $(USER_RPC_GEN)/mach/mach_interface.h $(USER_RPC_RULES)
	$(TARGET_CC) $(USER_RPC_CFLAGS) -std=gnu11 -Wall -Wextra -Werror -MMD -MP -c $< -o $@
$(USER_RPC_DIR)/start.o: $(USER_RPC_TEST)/start.S $(USER_RPC_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(USER_RPC_CFLAGS) -c $< -o $@
$(USER_RPC_DIR)/port_rpc.elf: $(USER_RPC_DIR)/start.o $(USER_RPC_DIR)/port_rpc.o $(USER_RPC_DIR)/device_rpc.o $(USER_RPC_DIR)/libmach.a $(USER_RPC_TEST)/port_rpc.ld
	$(TARGET_LD) -m elf_x86_64 -nostdlib --gc-sections --build-id=none -T $(USER_RPC_TEST)/port_rpc.ld $(filter %.o %.a,$^) -o $@
$(USER_RPC_DIR)/text.bin: $(USER_RPC_DIR)/port_rpc.elf
	$(TARGET_OBJCOPY) -O binary -j .text $< $@
$(USER_RPC_DIR)/data.bin: $(USER_RPC_DIR)/port_rpc.elf
	$(TARGET_OBJCOPY) -O binary -j .data $< $@
ifeq ($(BUILD_MODE),native)
KERNEL_AS_CPPFLAGS += -DAMD64_RPC_ELF=\"$(USER_RPC_DIR)/port_rpc.elf\"
$(KERNEL_OBJ)/user_rpc_embed.o: $(USER_RPC_DIR)/port_rpc.elf
endif
-include $(USER_RPC_OBJS:.o=.d) $(USER_RPC_DIR)/port_rpc.d


.PHONY: user-libmach user-rpc
user-libmach: $(USER_RPC_DIR)/libmach.a
user-rpc: $(USER_RPC_DIR)/port_rpc.elf $(USER_RPC_DIR)/text.bin $(USER_RPC_DIR)/data.bin

# The persistent bootstrap server is a separate static ELF. It uses the same
# generated client archive; the normal regression module remains port_rpc.elf.
$(USER_RPC_DIR)/bootstrap_start.o: $(USER_RPC_TEST)/bootstrap_start.S $(USER_RPC_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(USER_RPC_CFLAGS) -c $< -o $@
$(USER_RPC_DIR)/bootstrap_service.o: $(USER_RPC_TEST)/bootstrap_service.c $(USER_RPC_GEN)/mach/mach_port.h $(USER_RPC_GEN)/mach/mach_interface.h $(USER_RPC_RULES)
	$(TARGET_CC) $(USER_RPC_CFLAGS) -std=gnu11 -Wall -Wextra -Werror -MMD -MP -c $< -o $@
$(USER_RPC_DIR)/exception_rpc.o: $(USER_RPC_TEST)/exception_rpc.c $(USER_RPC_GEN)/mach/mach_port.h $(USER_RPC_GEN)/mach/mach_interface.h $(USER_RPC_GEN)/mach/exc.h $(USER_RPC_RULES)
	$(TARGET_CC) $(USER_RPC_CFLAGS) -std=gnu11 -Wall -Wextra -Werror -MMD -MP -c $< -o $@
$(USER_RPC_DIR)/exception_probe.o: $(USER_RPC_TEST)/exception_probe.S $(USER_RPC_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(USER_RPC_CFLAGS) -c $< -o $@
$(USER_RPC_DIR)/pager_rpc.o: $(USER_RPC_TEST)/pager_rpc.c $(USER_RPC_GEN)/mach/mach_port.h $(USER_RPC_GEN)/mach/mach_interface.h $(USER_RPC_GEN)/mach/pager_callbacks.h $(USER_RPC_GEN)/mach/default_pager_callbacks.h $(USER_RPC_RULES)
	$(TARGET_CC) $(USER_RPC_CFLAGS) -std=gnu11 -Wall -Wextra -Werror -MMD -MP -c $< -o $@
$(USER_RPC_DIR)/bootstrap.elf: $(USER_RPC_DIR)/bootstrap_start.o $(USER_RPC_DIR)/bootstrap_service.o $(USER_RPC_DIR)/exception_rpc.o $(USER_RPC_DIR)/exception_probe.o $(USER_RPC_DIR)/pager_rpc.o $(USER_RPC_DIR)/device_rpc.o $(USER_RPC_DIR)/libmach.a $(USER_RPC_TEST)/bootstrap.ld
	$(TARGET_LD) -m elf_x86_64 -nostdlib --gc-sections --build-id=none -T $(USER_RPC_TEST)/bootstrap.ld $(filter %.o %.a,$^) -o $@
-include $(USER_RPC_DIR)/bootstrap_service.d $(USER_RPC_DIR)/exception_rpc.d $(USER_RPC_DIR)/pager_rpc.d
.PHONY: user-bootstrap
user-bootstrap: $(USER_RPC_DIR)/bootstrap.elf

# Original device ABI; unported operations retain their IDs as skips.
$(USER_RPC_DIR)/device.defs: $(KERNEL)/device/device.defs $(USER_MIG_SUBSET)
	$(PYTHON) $(USER_MIG_SUBSET) $< $@
$(USER_RPC_GEN)/device/device.h $(USER_RPC_DIR)/device_user.c &: $(USER_RPC_DIR)/device.defs $(MIG_DEFS) $(HOST_BIN)/mig $(HOST_BIN)/migcom | $(TARGET_INC)/mach/machine
	mkdir -p $(USER_RPC_GEN)/device
	cd $(USER_RPC_DIR) && $(HOST_BIN)/mig -cc '$(TARGET_CC) -E -x c --target=$(TARGET_TRIPLE)' -I$(TARGET_INC) -I$(KERNEL) -header $(USER_RPC_GEN)/device/device.h -user $(USER_RPC_DIR)/device_user.c -server /dev/null $<
$(MIG_GEN)/device/device_server.c: $(USER_RPC_DIR)/device.defs $(MIG_DEFS) $(HOST_BIN)/mig $(HOST_BIN)/migcom $(CONFIG_MANIFEST) | $(TARGET_INC)/mach/machine
	mkdir -p $(@D)
	cd $(MIG_GEN) && $(MIG_DRIVER) -DKERNEL_SERVER -header /dev/null -user /dev/null -server $@ $<
$(USER_RPC_DIR)/device_user.o: $(USER_RPC_DIR)/device_user.c $(USER_RPC_GEN)/device/device.h $(USER_RPC_RULES)
	$(TARGET_CC) $(USER_RPC_CFLAGS) $(TARGET_LEGACY_CFLAGS) -MMD -MP -c $< -o $@

$(USER_RPC_DIR)/mig_strncpy.o: $(USER_RPC_LIB)/mig_strncpy.c $(USER_RPC_RULES)
	$(TARGET_CC) $(USER_RPC_CFLAGS) $(TARGET_LEGACY_CFLAGS) -MMD -MP -c $< -o $@
$(USER_RPC_DIR)/device_rpc.o: $(USER_RPC_TEST)/device_rpc.c $(USER_RPC_GEN)/device/device.h $(USER_RPC_GEN)/mach/mach_port.h $(USER_RPC_GEN)/mach/mach_interface.h $(USER_RPC_RULES)
	$(TARGET_CC) $(USER_RPC_CFLAGS) -std=gnu11 -Wall -Wextra -Werror -MMD -MP -c $< -o $@
-include $(USER_RPC_DIR)/device_rpc.d
