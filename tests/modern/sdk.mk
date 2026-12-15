# Build a standalone Mach ELF against the exported SDK only, not kernel or
# libmach source directories. Clang's builtin headers are the sole exception.
SDK_TEST := $(BUILD_DIR)/sdk-smoke
SDK_TEST_RULES := $(SDK_RULES) $(ROOT)/tests/modern/sdk.mk
SDK_TEST_FLAGS := $(TARGET_FLAGS) $(TARGET_CFLAGS) -DAMD64_USER_LIBMACH \
    -nostdinc -isystem $(shell $(TARGET_CC) -print-resource-dir)/include \
    -I$(SDK_INC) $(USER_STRICT_CFLAGS) -ffunction-sections -fdata-sections

$(SDK_TEST)/client.o: $(ROOT)/tests/modern/sdk-client.c $(SDK_HEADERS) $(SDK_TEST_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(SDK_TEST_FLAGS) -MMD -MP -c $< -o $@

$(SDK_TEST)/client.elf: $(SDK_TEST)/client.o $(SDK_LIB) $(SDK_TEST_RULES)
	$(USER_LINK) -e _start $(filter %.o %.a,$^) -o $@

.PHONY: check-mach-sdk
check-mach-sdk: user-sdk $(SDK_TEST)/client.elf
	$(PYTHON) $(ROOT)/tests/modern/sdk-check.py $(SDK_DIR) $(SDK_TEST)/client.elf

-include $(SDK_TEST)/client.d
