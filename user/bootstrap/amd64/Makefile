ifeq ($(origin BUILD_DIR),undefined)
.DEFAULT_GOAL := all
.PHONY: all
all:
	$(MAKE) -C ../../.. user-bootstrap
else
BOOT_SRC := $(ROOT)/user/bootstrap/amd64
BOOT_RULES := $(USER_RULES) $(BOOT_SRC)/Makefile $(ROOT)/user/bootstrap/Makefile
# Bootstrap supervisor, pager and exception server share libmach.
BOOT_C := namespace.o launcher.o service_startup.o pager_launch.o \
    default_pager.o exception_server.o
$(addprefix $(USER_OBJ)/,$(BOOT_C)): $(USER_OBJ)/%.o: $(BOOT_SRC)/%.c $(BOOT_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(USER_CFLAGS) $(USER_STRICT_CFLAGS) -MMD -MP -c $< -o $@
$(USER_OBJ)/namespace.o: $(USER_INC)/mach/bootstrap.h $(USER_INC)/mach/service_registry.h $(MACH_USER_HEADERS)
$(USER_OBJ)/launcher.o: $(MACH_USER_HEADERS)
$(addprefix $(USER_OBJ)/,service_startup.o pager_launch.o default_pager.o exception_server.o): \
    $(MACH_USER_HEADERS) $(USER_INC)/mach/exc.h $(USER_INC)/mach/pager_callbacks.h \
    $(USER_INC)/mach/default_pager_callbacks.h

$(USER_OBJ)/service_start.o: $(BOOT_SRC)/service_start.S $(BOOT_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(USER_CFLAGS) -MMD -MP -c $< -o $@
bootstrap_OFILES := abi_math.o abi_rpc.o abi_probe.o service_startup.o pager_launch.o \
    launcher.o namespace_rpc.o namespace.o bootstrap_server.o service_registry_server.o \
    bootstrap_start.o bootstrap_service.o exception_rpc.o exception_probe.o pager_rpc.o \
    device_rpc.o loader_rpc.o loader_embed.o
$(USER_OBJ)/bootstrap.elf: $(addprefix $(USER_OBJ)/,$(bootstrap_OFILES)) \
    $(LOADER_LIB) $(USER_OBJ)/libmach.a $(ROOT)/user/tests/amd64/bootstrap.ld $(BOOT_RULES)
	$(USER_LINK) -T $(ROOT)/user/tests/amd64/bootstrap.ld $(filter %.o %.a,$^) -o $@
$(USER_OBJ)/default_pager.elf $(USER_OBJ)/exception_server.elf: $(USER_OBJ)/%.elf: $(USER_OBJ)/%.o \
    $(USER_OBJ)/service_start.o $(USER_OBJ)/service_startup.o $(USER_OBJ)/libmach.a $(BOOT_SRC)/%.ld $(BOOT_RULES)
	$(USER_LINK) -T $(BOOT_SRC)/$*.ld $(filter %.o %.a,$^) -o $@
BOOT_IMAGES := bootstrap.elf boot_server.elf default_pager.elf exception_server.elf
$(USER_OBJ)/bootstrap.bundle: $(addprefix $(USER_OBJ)/,$(BOOT_IMAGES)) \
    $(ROOT)/tests/modern/bootstrap-bundle.py
	$(PYTHON) $(ROOT)/tests/modern/bootstrap-bundle.py $(filter %.elf,$^) $@

.PHONY: user-bootstrap
user-bootstrap: $(call dir-target,$(BOOT_SRC))
.PHONY: $(call dir-target,$(BOOT_SRC))
$(call dir-target,$(BOOT_SRC)): $(USER_OBJ)/bootstrap.bundle
-include $(addprefix $(USER_OBJ)/,$(BOOT_C:.o=.d) service_start.d)
endif
