# Freestanding public Mach SDK; the configured graph owns its outputs.
ifeq ($(origin BUILD_DIR),undefined)
.DEFAULT_GOAL := user-sdk
.PHONY: user-sdk
user-sdk:
	$(MAKE) -C ../.. user-sdk
else
ifeq ($(BUILD_MODE),kernel)
SDK_DIR := $(BUILD_DIR)/sdk
SDK_INC := $(SDK_DIR)/include
SDK_LIB := $(SDK_DIR)/lib/libmach.a
SDK_RULES := $(USER_RULES) $(ROOT)/user/sdk/Makefile

# Only public interfaces supported by this port, not kernel-private headers.
SDK_MI_HEADERS := boolean.h error.h exception.h host_info.h kern_return.h \
    mach_traps.h mach_types.h machine.h memory_object.h message.h mig_errors.h \
    mig_support.h msg_type.h notify.h pc_sample.h policy.h port.h processor_info.h \
    std_types.h task_info.h task_special_ports.h thread_info.h \
    thread_special_ports.h thread_status.h thread_switch.h time_value.h \
    vm_attributes.h vm_inherit.h vm_param.h vm_prot.h vm_statistics.h
SDK_MD_HEADERS := boolean.h exception.h kern_return.h thread_status.h vm_param.h vm_types.h
SDK_DEVICE_HEADERS := device_types.h net_status.h bpf.h
SDK_LIBMACH_HEADERS := mach.h mach_init.h mach_error.h
SDK_MIG_HEADERS := mach/mach_port.h mach/mach_interface.h mach/exc.h \
    mach/pager_callbacks.h mach/default_pager_callbacks.h mach/bootstrap.h \
    mach/service_registry.h mach/service_registry_types.h device/device.h

SDK_MI := $(addprefix $(SDK_INC)/mach/,$(SDK_MI_HEADERS))
SDK_MD := $(addprefix $(SDK_INC)/mach/machine/,$(SDK_MD_HEADERS))
SDK_DEVICE := $(addprefix $(SDK_INC)/device/,$(SDK_DEVICE_HEADERS))
SDK_LIBMACH := $(addprefix $(SDK_INC)/,$(SDK_LIBMACH_HEADERS))
SDK_MIG := $(addprefix $(SDK_INC)/,$(SDK_MIG_HEADERS))
SDK_HEADERS := $(SDK_MI) $(SDK_MD) $(SDK_DEVICE) $(SDK_LIBMACH) $(SDK_MIG)

$(SDK_MI): $(SDK_INC)/mach/%: $(KERNEL)/mach/% $(SDK_RULES)
$(SDK_MD): $(SDK_INC)/mach/machine/%: $(KERNEL)/mach/$(ARCH)/% $(SDK_RULES)
$(SDK_DEVICE): $(SDK_INC)/device/%: $(KERNEL)/device/% $(SDK_RULES)
$(SDK_LIBMACH): $(SDK_INC)/%: $(LIBMACH_SRC)/% $(SDK_RULES)
$(SDK_MIG): $(SDK_INC)/%: $(USER_INC)/% $(SDK_RULES)
$(SDK_LIB): $(USER_OBJ)/libmach.a $(SDK_RULES)

# Copy real files so the resulting SDK is independent of the source tree.
$(SDK_HEADERS) $(SDK_LIB):
	mkdir -p $(@D)
	cp $< $@.tmp
	mv $@.tmp $@

.PHONY: user-sdk
user-sdk: $(SDK_HEADERS) $(SDK_LIB)

include $(ROOT)/tests/modern/sdk.mk
endif
endif
