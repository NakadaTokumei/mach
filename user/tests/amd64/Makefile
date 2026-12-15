ifeq ($(origin BUILD_DIR),undefined)
.DEFAULT_GOAL := all
.PHONY: all
all:
	$(MAKE) -C ../../.. user-rpc
else
TEST_SRC := $(ROOT)/user/tests/amd64
TEST_RULES := $(USER_RULES) $(TEST_SRC)/Makefile $(ROOT)/user/tests/Makefile
# Regression binaries are standalone Mach ELFs, not kernel objects.
TEST_C := port_rpc.o device_rpc.o bootstrap_service.o exception_rpc.o \
    pager_rpc.o boot_server.o namespace_rpc.o abi_rpc.o libmach_rpc.o
TEST_ASM := start.o bootstrap_start.o exception_probe.o abi_probe.o
$(addprefix $(USER_OBJ)/,$(TEST_C)): $(USER_OBJ)/%.o: $(TEST_SRC)/%.c $(TEST_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(USER_CFLAGS) $(USER_STRICT_CFLAGS) -MMD -MP -c $< -o $@
$(addprefix $(USER_OBJ)/,$(TEST_ASM)): $(USER_OBJ)/%.o: $(TEST_SRC)/%.S $(TEST_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(USER_CFLAGS) -MMD -MP -c $< -o $@
$(addprefix $(USER_OBJ)/,port_rpc.o device_rpc.o libmach_rpc.o): private USER_CFLAGS += -Oz
$(USER_OBJ)/port_rpc.o $(USER_OBJ)/libmach_rpc.o: $(MACH_USER_HEADERS)
$(USER_OBJ)/device_rpc.o: $(USER_INC)/device/device.h $(MACH_USER_HEADERS)
$(USER_OBJ)/bootstrap_service.o: $(USER_INC)/mach/service_registry_types.h $(MACH_USER_HEADERS)
$(USER_OBJ)/exception_rpc.o: $(MACH_USER_HEADERS) $(USER_INC)/mach/exc.h
$(USER_OBJ)/pager_rpc.o: $(USER_INC)/mach/service_registry_types.h $(MACH_USER_HEADERS) \
    $(USER_INC)/mach/pager_callbacks.h $(USER_INC)/mach/default_pager_callbacks.h
$(USER_OBJ)/boot_server.o: $(USER_INC)/mach/bootstrap.h $(USER_INC)/mach/service_registry.h $(MACH_USER_HEADERS)
$(USER_OBJ)/namespace_rpc.o: $(USER_INC)/mach/bootstrap.h $(USER_INC)/mach/service_registry.h $(MACH_USER_HEADERS)
$(USER_OBJ)/abi_rpc.o: $(MACH_USER_HEADERS)

$(USER_OBJ)/boot_server_start.o: $(TEST_SRC)/boot_server.S $(TEST_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(USER_CFLAGS) -MMD -MP -c $< -o $@
$(USER_OBJ)/abi_math.o: $(TEST_SRC)/abi_math.c $(TEST_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(filter-out -mno-sse -msoft-float,$(USER_CFLAGS)) -msse2 -mno-avx $(USER_STRICT_CFLAGS) -MMD \
	    -MP -c $< -o $@

port_rpc_OFILES := start.o port_rpc.o device_rpc.o libmach_rpc.o
$(USER_OBJ)/port_rpc.elf: $(addprefix $(USER_OBJ)/,$(port_rpc_OFILES)) \
    $(USER_OBJ)/libmach.a $(TEST_SRC)/port_rpc.ld $(TEST_RULES)
	$(USER_LINK) -T $(TEST_SRC)/port_rpc.ld $(filter %.o %.a,$^) -o $@
boot_server_OFILES := boot_server_start.o boot_server.o
$(USER_OBJ)/boot_server.elf: $(addprefix $(USER_OBJ)/,$(boot_server_OFILES)) \
    $(USER_OBJ)/libmach.a $(TEST_SRC)/boot_server.ld $(TEST_RULES)
	$(USER_LINK) -T $(TEST_SRC)/boot_server.ld $(filter %.o %.a,$^) -o $@
$(USER_OBJ)/text.bin: $(USER_OBJ)/port_rpc.elf
	$(TARGET_OBJCOPY) -O binary -j .text $< $@
$(USER_OBJ)/data.bin: $(USER_OBJ)/port_rpc.elf
	$(TARGET_OBJCOPY) -O binary -j .data $< $@

.PHONY: user-rpc
user-rpc: $(call dir-target,$(TEST_SRC))
.PHONY: $(call dir-target,$(TEST_SRC))
$(call dir-target,$(TEST_SRC)): $(USER_OBJ)/port_rpc.elf $(USER_OBJ)/text.bin $(USER_OBJ)/data.bin
ifeq ($(BUILD_MODE),native)
KERNEL_AS_CPPFLAGS += -DAMD64_RPC_ELF=\"$(USER_OBJ)/port_rpc.elf\"
$(KERNEL_OBJ)/user_rpc_embed.o: $(USER_OBJ)/port_rpc.elf
endif
include $(ROOT)/tests/modern/libmach.mk
-include $(addprefix $(USER_OBJ)/,$(TEST_C:.o=.d) $(TEST_ASM:.o=.d) boot_server_start.d abi_math.d)
endif
