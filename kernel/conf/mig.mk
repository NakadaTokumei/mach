# Original MIG generation rules, shared by kernel and interface checks.
MIG_DEFS := $(wildcard $(KERNEL)/mach/*.defs $(KERNEL)/device/*.defs $(KERNEL)/mach/amd64/*.defs)
MIG_KERNEL_FLAGS := -I$(CONFIG_DIR) -I$(TARGET_INC) -I$(KERNEL) -DKERNEL
MIG_DRIVER = $(HOST_BIN)/mig -cc '$(TARGET_CC) -E -x c --target=$(TARGET_TRIPLE)' $(MIG_KERNEL_FLAGS)
MIG_SERVERS := mach/mach mach/mach_port mach/mach_host mach/mach4 device/device
MIG_CLIENTS := mach/memory_object mach/memory_object_default device/device_reply
MIG_SERVER_FILES := $(addprefix $(MIG_GEN)/,$(addsuffix _server.c,$(MIG_SERVERS)))
MIG_CLIENT_FILES := $(addprefix $(MIG_GEN)/,$(addsuffix _user.c,$(MIG_CLIENTS)))

$(MIG_GEN)/%_server.c: $(KERNEL)/%.defs $(MIG_DEFS) $(HOST_BIN)/mig $(HOST_BIN)/migcom $(CONFIG_MANIFEST) $(CONF)/mig.mk | $(TARGET_INC)/mach/machine
	mkdir -p $(@D)
	cd $(MIG_GEN) && $(MIG_DRIVER) -DKERNEL_SERVER -header /dev/null -user /dev/null -server $@ $<

# Each interface owns its complete set of generated outputs. The names
# follow the original kernel/conf/template.mk (including memory_object_user.h).
MIG_INPUTS := $(MIG_DEFS) $(HOST_BIN)/mig $(HOST_BIN)/migcom $(CONFIG_MANIFEST) \
    $(CONF)/mig.mk
MIG_MACHINE_HEADER := $(TARGET_INC)/mach/machine

$(MIG_GEN)/mach/memory_object_user.c $(MIG_GEN)/mach/memory_object_user.h &: \
    $(KERNEL)/mach/memory_object.defs $(MIG_INPUTS) | $(MIG_MACHINE_HEADER)
	mkdir -p $(@D)
	cd $(MIG_GEN) && $(MIG_DRIVER) -DKERNEL_USER -DSEQNOS \
	    -header $(MIG_GEN)/mach/memory_object_user.h \
	    -user $(MIG_GEN)/mach/memory_object_user.c -server /dev/null $<

$(MIG_GEN)/mach/memory_object_default_user.c $(MIG_GEN)/mach/memory_object_default.h &: \
    $(KERNEL)/mach/memory_object_default.defs $(MIG_INPUTS) | $(MIG_MACHINE_HEADER)
	mkdir -p $(@D)
	cd $(MIG_GEN) && $(MIG_DRIVER) -DKERNEL_USER -DSEQNOS \
	    -header $(MIG_GEN)/mach/memory_object_default.h \
	    -user $(MIG_GEN)/mach/memory_object_default_user.c -server /dev/null $<

$(MIG_GEN)/device/device_reply_user.c $(MIG_GEN)/device/device_reply.h &: \
    $(KERNEL)/device/device_reply.defs $(MIG_INPUTS) | $(MIG_MACHINE_HEADER)
	mkdir -p $(@D)
	cd $(MIG_GEN) && $(MIG_DRIVER) -DKERNEL_USER \
	    -header $(MIG_GEN)/device/device_reply.h \
	    -user $(MIG_GEN)/device/device_reply_user.c -server /dev/null $<

MIG_PAGER_HEADERS := $(addprefix $(MIG_GEN)/,mach/memory_object_user.h mach/memory_object_default.h)
MIG_CLIENT_HEADERS := $(MIG_PAGER_HEADERS) $(MIG_GEN)/device/device_reply.h

