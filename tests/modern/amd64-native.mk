# Linux VM/IPC model; included only by the AMD64 native test profile.
NATIVE_TEST_OBJECTS := $(KERNEL_OBJ)/native-model.o $(KERNEL_OBJ)/native-start.o
NATIVE_EXE := $(BUILD_DIR)/amd64-mach-vm-native-test$(if $(filter 0,$(VM_BOOT_PORT_MIG)),-no-port-mig)
$(KERNEL_OBJ)/native-model.o: $(ROOT)/tests/modern/amd64-vm-native.c $(KERNEL_HEADERS) $(KERNEL_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(KERNEL_CFLAGS) $(KERNEL_CPPFLAGS) $(MACHINE_CFLAGS) -MMD -MP -c $< -o $@
$(KERNEL_OBJ)/native-start.o: $(ROOT)/tests/modern/amd64-vm-native-start.S $(KERNEL_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(KERNEL_CFLAGS) -c $< -o $@
$(NATIVE_EXE): $(KERNEL_OBJECTS) $(NATIVE_TEST_OBJECTS) $(KERNEL_RULES)
	$(TARGET_LD) -m elf_x86_64 -static -nostdlib --gc-sections --build-id=none -e _start $(KERNEL_OBJECTS) $(NATIVE_TEST_OBJECTS) -o $@
.PHONY: check-native
check-native: $(NATIVE_EXE)
	$(NATIVE_EXE)
-include $(NATIVE_TEST_OBJECTS:.o=.d)
