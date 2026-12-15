# Original MIG interfaces; grouped targets explicitly describe generated files.
LIBMACH_MIG_RULES := $(USER_RULES) $(LIBMACH_MD_DIR)/mig.mk

# Stubs in the archive, followed by service-only objects linked by bootstrap.
LIBMACH_MIG_OFILES := mach_port_user.o mach_user.o exc_user.o exc_server.o \
    memory_object_server.o memory_object_default_server.o device_user.o \
    bootstrap_user.o service_registry_user.o
LIBMACH_EXTRA_MIG_OFILES := bootstrap_server.o service_registry_server.o

MACH_USER_HEADERS := $(USER_INC)/mach/mach_port.h $(USER_INC)/mach/mach_interface.h
USER_MIG := $(HOST_BIN)/mig -cc '$(TARGET_CC) -E -x c --target=$(TARGET_TRIPLE)' \
    -I$(TARGET_INC) -I$(KERNEL)
USER_MIG_DEPS := $(MIG_DEFS) $(HOST_BIN)/mig $(HOST_BIN)/migcom $(LIBMACH_MIG_RULES)

USER_MIG_SUBSET := $(LIBMACH_MD_DIR)/mig_subset.py

# Apply the same audited interface subset to both sides of the wire.
$(USER_OBJ)/%.defs: $(KERNEL)/mach/%.defs $(USER_MIG_SUBSET)
	mkdir -p $(@D)
	$(PYTHON) $(USER_MIG_SUBSET) $< $@

$(USER_INC)/mach/mach_port.h $(USER_OBJ)/mach_port_user.c &: $(USER_OBJ)/mach_port.defs $(USER_MIG_DEPS) | \
    $(TARGET_INC)/mach/machine
	mkdir -p $(USER_INC)/mach
	cd $(USER_OBJ) && $(USER_MIG) -header $(USER_INC)/mach/mach_port.h -user $(USER_OBJ)/mach_port_user.c \
	    -server /dev/null $<

$(USER_INC)/mach/mach_interface.h $(USER_OBJ)/mach_user.c &: $(USER_OBJ)/mach.defs $(USER_MIG_DEPS) | \
    $(TARGET_INC)/mach/machine
	mkdir -p $(USER_INC)/mach
	cd $(USER_OBJ) && $(USER_MIG) -header $(USER_INC)/mach/mach_interface.h -user $(USER_OBJ)/mach_user.c \
	    -server /dev/null $<

$(MIG_GEN)/mach/mach_boot_server.c: $(USER_OBJ)/mach.defs $(USER_MIG_DEPS) $(CONFIG_MANIFEST) | \
    $(TARGET_INC)/mach/machine
	mkdir -p $(@D)
	cd $(MIG_GEN) && $(MIG_DRIVER) -DKERNEL_SERVER -header /dev/null -user /dev/null -server $@ $<

$(USER_INC)/mach/exc.h $(USER_OBJ)/exc_user.c $(USER_OBJ)/exc_server.c &: $(KERNEL)/mach/exc.defs \
    $(USER_MIG_DEPS) | $(TARGET_INC)/mach/machine
	mkdir -p $(USER_INC)/mach
	cd $(USER_OBJ) && $(USER_MIG) -header $(USER_INC)/mach/exc.h -user $(USER_OBJ)/exc_user.c \
	    -server $(USER_OBJ)/exc_server.c $<

$(USER_INC)/mach/pager_callbacks.h $(USER_OBJ)/memory_object_server.c &: $(USER_OBJ)/memory_object.defs \
    $(USER_MIG_DEPS) | $(TARGET_INC)/mach/machine
	mkdir -p $(USER_INC)/mach
	cd $(USER_OBJ) && $(USER_MIG) -header $(USER_INC)/mach/pager_callbacks.h -user /dev/null \
	    -server $(USER_OBJ)/memory_object_server.c $<

$(USER_INC)/mach/default_pager_callbacks.h $(USER_OBJ)/memory_object_default_server.c &: \
    $(USER_OBJ)/memory_object_default.defs $(USER_MIG_DEPS) | $(TARGET_INC)/mach/machine
	mkdir -p $(USER_INC)/mach
	cd $(USER_OBJ) && $(USER_MIG) -header $(USER_INC)/mach/default_pager_callbacks.h -user /dev/null \
	    -server $(USER_OBJ)/memory_object_default_server.c $<

$(USER_OBJ)/device.defs: $(KERNEL)/device/device.defs $(USER_MIG_SUBSET)
	mkdir -p $(@D)
	$(PYTHON) $(USER_MIG_SUBSET) $< $@

$(USER_INC)/device/device.h $(USER_OBJ)/device_user.c &: $(USER_OBJ)/device.defs $(USER_MIG_DEPS) | \
    $(TARGET_INC)/mach/machine
	mkdir -p $(USER_INC)/device
	cd $(USER_OBJ) && $(USER_MIG) -header $(USER_INC)/device/device.h -user $(USER_OBJ)/device_user.c \
	    -server /dev/null $<

$(MIG_GEN)/device/device_server.c: $(USER_OBJ)/device.defs $(USER_MIG_DEPS) $(CONFIG_MANIFEST) | \
    $(TARGET_INC)/mach/machine
	mkdir -p $(@D)
	cd $(MIG_GEN) && $(MIG_DRIVER) -DKERNEL_SERVER -header /dev/null -user /dev/null -server $@ $<

$(USER_INC)/mach/service_registry_types.h: $(ROOT)/user/bootstrap/amd64/service_registry_types.h
	mkdir -p $(@D)
	cp $< $@

$(USER_INC)/mach/bootstrap.h $(USER_OBJ)/bootstrap_user.c $(USER_OBJ)/bootstrap_server.c &: \
    $(ROOT)/bootstrap/mach/bootstrap.defs $(USER_MIG_DEPS) | $(TARGET_INC)/mach/machine
	mkdir -p $(USER_INC)/mach
	cd $(USER_OBJ) && $(USER_MIG) -header $(USER_INC)/mach/bootstrap.h -user $(USER_OBJ)/bootstrap_user.c \
	    -server $(USER_OBJ)/bootstrap_server.c $<

$(USER_INC)/mach/service_registry.h $(USER_OBJ)/service_registry_user.c $(USER_OBJ)/service_registry_server.c \
    &: $(ROOT)/user/bootstrap/amd64/service_registry.defs $(USER_INC)/mach/service_registry_types.h $(USER_MIG_DEPS) | \
    $(TARGET_INC)/mach/machine
	mkdir -p $(USER_INC)/mach
	cd $(USER_OBJ) && $(USER_MIG) -header $(USER_INC)/mach/service_registry.h -user \
	    $(USER_OBJ)/service_registry_user.c -server $(USER_OBJ)/service_registry_server.c $<

# Generated C uses the same target rules as ordinary C sources.
CCTYPE := target
SRCDIR := $(USER_OBJ)
OBJDIR := $(USER_OBJ)
C_OFILES := $(LIBMACH_MIG_OFILES) $(LIBMACH_EXTRA_MIG_OFILES)
MODULE_CFLAGS := $(USER_CFLAGS) $(TARGET_LEGACY_CFLAGS)
RULE_DEPS := $(LIBMACH_MIG_RULES)

include $(RULES_MK)

# The first build must not depend on compiler-generated dependency files.
$(USER_OBJ)/mach_port_user.o: $(USER_INC)/mach/mach_port.h
$(USER_OBJ)/mach_user.o: $(USER_INC)/mach/mach_interface.h
$(USER_OBJ)/exc_user.o $(USER_OBJ)/exc_server.o: $(USER_INC)/mach/exc.h
$(USER_OBJ)/memory_object_server.o: $(USER_INC)/mach/pager_callbacks.h
$(USER_OBJ)/memory_object_default_server.o: $(USER_INC)/mach/default_pager_callbacks.h
$(USER_OBJ)/device_user.o: $(USER_INC)/device/device.h
$(USER_OBJ)/bootstrap_user.o $(USER_OBJ)/bootstrap_server.o: $(USER_INC)/mach/bootstrap.h
$(USER_OBJ)/service_registry_user.o $(USER_OBJ)/service_registry_server.o: $(USER_INC)/mach/service_registry.h
