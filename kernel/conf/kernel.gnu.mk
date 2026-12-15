# Common GNU Make recipes. Source selection belongs exclusively to config:
# OBJS/ORDERED identify link inputs; COBJS/SOBJS and *_SOURCE describe recipes.

BUILD_DIR ?= $(CONFIG_DIR)
KERNEL_OBJ ?= $(BUILD_DIR)/obj
MIG_GEN := $(BUILD_DIR)/mach-generated
include $(CONF)/mig.mk
ifneq ($(strip $(KERNEL_EXTRA_RULES)),)
include $(KERNEL_EXTRA_RULES)
endif

KERNEL_CPPFLAGS := -DKERNEL $(IDENT) $(KERNEL_ARCH_CPPFLAGS) \
    -I$(MIG_GEN) -I$(CONFIG_DIR) -I$(TARGET_INC) -I$(KERNEL)
KERNEL_CFLAGS := $(TARGET_FLAGS) $(TARGET_CFLAGS) -ffunction-sections -fdata-sections \
    $(KERNEL_EXTRA_CFLAGS)
# Keep the original config's object basenames, but reject ambiguous manifests.
SELECTED_OBJS := $(ORDERED) $(OBJS)
ifeq ($(strip $(SELECTED_OBJS)),)
$(error No kernel objects selected by config)
endif
ifneq ($(words $(SELECTED_OBJS)),$(words $(sort $(SELECTED_OBJS))))
$(error Duplicate object basename in config-generated OBJS/ORDERED)
endif
ifneq ($(strip $(filter-out $(COBJS) $(SOBJS),$(SELECTED_OBJS))),)
$(error Unsupported objects in config: $(filter-out $(COBJS) $(SOBJS),$(SELECTED_OBJS)))
endif
SELECTED_OBJS := $(filter-out $(KERNEL_EXCLUDED),$(SELECTED_OBJS))
KERNEL_OBJECTS := $(addprefix $(KERNEL_OBJ)/,$(SELECTED_OBJS))
KERNEL_RULES := $(CONFIG_MANIFEST) $(MAKE_DEFS) $(CONF)/kernel.gnu.mk \
    $(CONF)/mig.mk $(CONF)/$(ARCH)/flags.gnu.mk $(KERNEL_TEST_RULES)
KERNEL_HEADERS := $(MIG_CLIENT_HEADERS)

# The AMD64 config generator preserves './' on generated sources; other
# sources live under the kernel source directory. No independent source list.
source-name = $($(1)_SOURCE)
source-path = $(strip $(if $(filter ./%,$(call source-name,$(1))), \
    $(MIG_GEN)/$(patsubst ./%,%,$(call source-name,$(1))), \
    $(KERNEL)/$(call source-name,$(1))))
source-flags = $(strip $(if $(filter $(ARCH)/%,$(call source-name,$(1))), \
    $(KERNEL_MACHINE_CFLAGS),$(TARGET_LEGACY_CFLAGS)))

$(foreach obj,$(SELECTED_OBJS),$(if $(call source-name,$(obj)),, \
    $(error Missing $(obj)_SOURCE in config output)))

# Static target groups. Secondary expansion resolves the original config's
# per-object source declaration; no dynamically generated makefile rules.
KERNEL_C_OBJS := $(addprefix $(KERNEL_OBJ)/,$(filter $(COBJS),$(SELECTED_OBJS)))
KERNEL_S_OBJS := $(addprefix $(KERNEL_OBJ)/,$(filter $(SOBJS),$(SELECTED_OBJS)))
.SECONDEXPANSION:
$(KERNEL_C_OBJS): $$(call source-path,$$(@F)) $(KERNEL_HEADERS) $(KERNEL_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(KERNEL_CFLAGS) $(KERNEL_CPPFLAGS) $(call source-flags,$(@F)) -MMD -MP -c $< -o $@
$(KERNEL_S_OBJS): $$(call source-path,$$(@F)) $(KERNEL_HEADERS) $(KERNEL_RULES)
	mkdir -p $(@D)
	$(TARGET_CC) $(KERNEL_CFLAGS) $(KERNEL_CPPFLAGS) $(KERNEL_AS_CPPFLAGS) -x assembler-with-cpp -MMD -MP -c $< -o $@

ifeq ($(strip $(KERNEL_TEST_RULES)),)
KERNEL_ELF := $(BUILD_DIR)/mach_kernel.elf
KERNEL_MB := $(BUILD_DIR)/mach_kernel.mb
.PHONY: all
all: $(KERNEL_ELF) $(KERNEL_MB)

$(KERNEL_ELF): $(KERNEL_OBJECTS) $(KERNEL_LINKER_SCRIPT) $(KERNEL_RULES)
	$(TARGET_LD) $(KERNEL_LDFLAGS) -T $(KERNEL_LINKER_SCRIPT) $(KERNEL_OBJECTS) -o $@
$(KERNEL_MB): $(KERNEL_ELF)
	$(TARGET_OBJCOPY) -O binary $< $@
else
include $(KERNEL_TEST_RULES)
endif

.PHONY: print-kernel-sources
print-kernel-sources:
	@$(foreach obj,$(SELECTED_OBJS),printf '%s\n' '$($(obj)_SOURCE)';)

-include $(KERNEL_OBJECTS:.o=.d)

