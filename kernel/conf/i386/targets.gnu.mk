# i386 remains a compile-only bring-up; no bootable kernel is implied.
$(call dir-target,$(KERNEL)): kernel-smoke mig-smoke
.PHONY: kernel-smoke
TARGET_FLAGS := --target=$(TARGET_TRIPLE) -ffreestanding -fno-builtin \
    -fno-stack-protector -fno-pic -fno-pie -fno-omit-frame-pointer \
    -fno-asynchronous-unwind-tables -fno-unwind-tables -mno-sse -mno-mmx -msoft-float
KERNEL_CPPFLAGS := -DKERNEL -DMACH -Di386 -I$(TARGET_INC) -I$(KERNEL)

# Independently build a pair of real kernel translation units to validate
# the freestanding target, before the full configuration/MIG integration.
kernel-smoke: $(OBJ)/smoke/strings.o $(OBJ)/smoke/_setjmp.o
$(OBJ)/smoke/strings.o: $(KERNEL)/kern/strings.c | $(TARGET_HEADERS)
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) $(TARGET_CFLAGS) $(TARGET_LEGACY_CFLAGS) $(KERNEL_CPPFLAGS) -MMD -MP -c $< -o $@
$(OBJ)/smoke/_setjmp.o: $(KERNEL)/i386/_setjmp.s | $(TARGET_HEADERS)
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) $(KERNEL_CPPFLAGS) -DASSEMBLER -x assembler-with-cpp -MMD -MP -c $< -o $@
-include $(OBJ)/smoke/strings.d $(OBJ)/smoke/_setjmp.d

kernel-smoke: $(OBJ)/smoke/abi.o
$(OBJ)/smoke/abi.o: $(ROOT)/tests/modern/abi.c | $(TARGET_INC)/mach/machine
	mkdir -p $(@D)
	$(TARGET_CC) $(TARGET_FLAGS) -std=gnu11 -DMIG_TARGET_I386 -I$(TARGET_INC) -I$(KERNEL) -I$(ROOT)/bootstrap -I$(MIG_SRC) -MMD -MP -c $< -o $@
-include $(OBJ)/smoke/abi.d

# Validate the historical i386 configuration without Bison/Flex.
.PHONY: check-i386-config
check-i386-config: target-config
	grep -q 'conftype[[:space:]]*"i386"' $(CONFIG_INPUT)
	grep -q 'platform[[:space:]]*"AT386"' $(CONFIG_INPUT)
check-core: check-i386-config
