# Original Mach compile-only coverage and MIG generation.
# Compile-only coverage is independent of the config-selected kernel.
MI_CONF := $(OBJ)/mi-compile-config/$(CONFIG)
MI_HEADERS := $(MI_CONF)/.stamp
MI_OBJ := $(OBJ)/mach-objects
CONFIGURED_OBJ := $(OBJ)/configured-objects
MIG_GEN := $(OBJ)/mach-generated

.PHONY: test-config mach-mi-objects mach-mig mach-mig-objects mig-preprocess check-mi-core
test-config: target-config
	grep -Eq '^conftype[[:space:]]+amd64$$' $(CONFIG_INPUT)
	grep -Eq '^platform[[:space:]]+AMD64_PC$$' $(CONFIG_INPUT)
	grep -Eq '^pseudo-device[[:space:]]+cpus[[:space:]]+1$$' $(CONFIG_INPUT)

# Compile-only option headers derived from the original doconf output.
# This is not a substitute for config: only boolean options and UP are
# supported here. It allows checking source compatibility without Bison/Flex.
$(MI_HEADERS): $(ROOT)/tests/modern/amd64-coverage.mk $(CONF)/files $(CONFIG_INPUT)
	mkdir -p $(MI_CONF)
	@set -e; for name in $(sort $(notdir $(shell awk '/^OPTIONS\// {print $$1}' $(CONF)/files | sed 's/\.h$$//'))); do \
	    upper=$$(printf '%s' "$$name" | tr '[:lower:]' '[:upper:]'); \
	    if grep -Eq "^options[[:space:]]+$$upper$$" $(CONFIG_INPUT); then value=1; else value=0; fi; \
	    printf '#define %s %s\n' "$$upper" "$$value" > $(MI_CONF)/$$name.h; \
	done
	grep -Eq '^pseudo-device[[:space:]]+cpus[[:space:]]+1$$' $(CONFIG_INPUT)
	printf '#define NCPUS 1\n' > $(MI_CONF)/cpus.h
	touch $@

# Only list translation units that have passed a real freestanding compile.
MI_SOURCES := \
    kern/strings.c kern/queue.c kern/counters.c kern/lock.c \
    kern/time_stamp.c kern/kalloc.c kern/zalloc.c kern/task.c \
    kern/thread.c kern/sched_prim.c kern/startup.c kern/ast.c \
    kern/priority.c kern/processor.c kern/mach_clock.c kern/timer.c \
    kern/ipc_kobject.c kern/ipc_mig.c kern/ipc_tt.c kern/ipc_host.c \
    kern/ipc_sched.c kern/host.c kern/machine.c kern/exception.c \
    kern/syscall_emulation.c kern/syscall_sw.c kern/syscall_subr.c \
    kern/thread_swap.c kern/mach_factor.c \
    ipc/ipc_splay.c ipc/ipc_table.c ipc/ipc_entry.c ipc/ipc_hash.c \
    ipc/ipc_init.c ipc/ipc_space.c ipc/ipc_port.c ipc/ipc_object.c \
    ipc/ipc_marequest.c ipc/ipc_pset.c ipc/ipc_right.c ipc/ipc_thread.c \
    ipc/ipc_mqueue.c ipc/ipc_kmsg.c ipc/ipc_notify.c ipc/mach_msg.c \
    ipc/mach_port.c \
    vm/vm_external.c vm/vm_map.c vm/vm_kern.c vm/vm_init.c \
    vm/vm_user.c vm/vm_resident.c
MI_OBJECTS := $(addprefix $(MI_OBJ)/,$(MI_SOURCES:.c=.o))
CONFIGURED_OBJECTS := $(addprefix $(CONFIGURED_OBJ)/,$(MI_SOURCES:.c=.o))
MI_CPPFLAGS := -DKERNEL -DMACH_KERNEL -I$(TARGET_INC) -I$(KERNEL)
MI_COMPILE := $(TARGET_CC) $(TARGET_FLAGS) $(TARGET_CFLAGS) $(TARGET_LEGACY_CFLAGS)

$(MI_OBJ)/%.o: $(KERNEL)/%.c $(MI_HEADERS) | $(TARGET_HEADERS)
	mkdir -p $(@D)
	$(MI_COMPILE) -I$(MI_CONF) $(MI_CPPFLAGS) -MMD -MP -c $< -o $@

mach-mi-objects: $(MI_OBJECTS)

# Opt-in compile of the same source set with the original config headers.
# This exercises the config output rather than the compile-only option view.
.PHONY: mach-config-objects
mach-config-objects: $(CONFIGURED_OBJECTS)

$(CONFIGURED_OBJ)/%.o: $(KERNEL)/%.c $(CONFIG_MANIFEST) | $(TARGET_HEADERS)
	mkdir -p $(@D)
	$(MI_COMPILE) -I$(CONFIG_DIR) $(MI_CPPFLAGS) -MMD -MP -c $< -o $@
check-mi-core: test-config mach-mi-objects mig-preprocess
	@echo 'amd64 original Mach compile-only objects: PASS'
check-core: check-mi-core

# Use the original MIG for kernel server/client stubs. Keep generated headers
# in their original Mach include namespaces; do not link into the probe.
include $(CONF)/mig.mk

mach-mig: $(MIG_SERVER_FILES) $(MIG_CLIENT_FILES) $(MIG_CLIENT_HEADERS)

# Compile generated stubs separately for interface validation.
MIG_OBJECTS := $(patsubst $(MIG_GEN)/%.c,$(OBJ)/mig-objects/%.o,$(MIG_SERVER_FILES) $(MIG_CLIENT_FILES))
$(OBJ)/mig-objects/%.o: $(MIG_GEN)/%.c $(MIG_CLIENT_HEADERS) | $(TARGET_HEADERS)
	mkdir -p $(@D)
	$(MI_COMPILE) -DKERNEL -I$(MIG_GEN) -I$(CONFIG_DIR) -I$(TARGET_INC) -I$(KERNEL) -MMD -MP -c $< -o $@
mach-mig-objects: $(MIG_OBJECTS)

# Verify real .defs preprocessing independently of the unavailable parser.
MIG_PREPROCESS := $(addprefix $(OBJ)/mig-preprocess/,$(addsuffix .i,$(MIG_SERVERS) $(MIG_CLIENTS)))
$(OBJ)/mig-preprocess/%.i: $(KERNEL)/%.defs $(MIG_DEFS) $(MI_HEADERS) | $(TARGET_INC)/mach/machine
	mkdir -p $(@D)
	$(TARGET_CC) -E -x c --target=$(TARGET_TRIPLE) -DKERNEL $(if $(filter $*,$(MIG_SERVERS)),-DKERNEL_SERVER,-DKERNEL_USER $(if $(filter mach/%,$*),-DSEQNOS)) -I$(MI_CONF) -I$(TARGET_INC) -I$(KERNEL) -o $@ $<
mig-preprocess: $(MIG_PREPROCESS)
	@echo 'amd64 original MIG definitions: preprocessing PASS (not stub generation)'

-include $(MIG_OBJECTS:.o=.d)

-include $(MI_OBJECTS:.o=.d) $(CONFIGURED_OBJECTS:.o=.d)
