# Original MIG generation rules, shared by kernel and interface checks.
MIG_DEFS := $(wildcard $(KERNEL)/mach/*.defs $(KERNEL)/device/*.defs $(KERNEL)/mach/amd64/*.defs)
MIG_KERNEL_FLAGS := -I$(CONFIG_DIR) -I$(TARGET_INC) -I$(KERNEL) -DKERNEL
MIG_DRIVER = $(HOST_BIN)/mig -cc '$(TARGET_CC) -E -x c --target=$(TARGET_TRIPLE)' $(MIG_KERNEL_FLAGS)
MIG_SERVERS := mach/mach mach/mach_port mach/mach_host mach/mach4 device/device
MIG_CLIENTS := mach/memory_object mach/memory_object_default device/device_reply
MIG_SERVER_FILES := $(addprefix $(MIG_GEN)/,$(addsuffix _server.c,$(MIG_SERVERS)))
MIG_CLIENT_FILES := $(addprefix $(MIG_GEN)/,$(addsuffix _user.c,$(MIG_CLIENTS)))

$(MIG_GEN)/%_server.c: $(KERNEL)/%.defs $(MIG_DEFS) $(HOST_BIN)/mig $(HOST_BIN)/migcom $(CONFIG_MANIFEST) | $(TARGET_INC)/mach/machine
	mkdir -p $(@D)
	cd $(MIG_GEN) && $(MIG_DRIVER) -DKERNEL_SERVER -header /dev/null -user /dev/null -server $@ $<

# Client names follow the original kernel/conf/template.mk, including
# memory_object_user.h (distinct from the existing memory_object.h).
define mig-client
$(MIG_GEN)/$(1)_user.c $(MIG_GEN)/$(2).h &: $(KERNEL)/$(1).defs $(MIG_DEFS) $(HOST_BIN)/mig $(HOST_BIN)/migcom $(CONFIG_MANIFEST) | $(TARGET_INC)/mach/machine
	mkdir -p $$(@D)
	cd $(MIG_GEN) && $(MIG_DRIVER) -DKERNEL_USER $(3) -header $(MIG_GEN)/$(2).h -user $(MIG_GEN)/$(1)_user.c -server /dev/null $$<
endef
$(eval $(call mig-client,mach/memory_object,mach/memory_object_user,-DSEQNOS))
$(eval $(call mig-client,mach/memory_object_default,mach/memory_object_default,-DSEQNOS))
$(eval $(call mig-client,device/device_reply,device/device_reply,))
MIG_PAGER_HEADERS := $(addprefix $(MIG_GEN)/,mach/memory_object_user.h mach/memory_object_default.h)
MIG_CLIENT_HEADERS := $(MIG_PAGER_HEADERS) $(MIG_GEN)/device/device_reply.h

