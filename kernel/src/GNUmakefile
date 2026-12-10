# Original host tools: config, doconf, MIG and makeboot.
ifeq ($(origin ROOT),undefined)
.DEFAULT_GOAL := host-tools
.DELETE_ON_ERROR:
include $(abspath ../../Makeconf.gnu)
endif

HOST_INC := $(HOST)/include
MIG_SRC := $(KERNEL)/src/mig
CONFIG_SRC := $(KERNEL)/src/config
BOOT_SRC := $(KERNEL)/src/makeboot
# Native host tools use explicit prototypes and strict C11 diagnostics.
HOST_TOOL_CFLAGS := -std=gnu11 -fcommon -Wno-extra-tokens \
    -Werror=implicit-int -Werror=implicit-function-declaration \
    -Werror=return-type -Werror=deprecated-non-prototype \
    -Werror=incompatible-function-pointer-types -Werror=incompatible-pointer-types \
    -Werror=int-conversion -Werror=format
HOST_MACH_INC := -I$(HOST_INC)
HOST_COMPILE := $(HOST_CC) $(HOST_CFLAGS) $(HOST_TOOL_CFLAGS)
MIG_ABI := MIG_TARGET_$(shell printf %s $(ARCH) | tr a-z A-Z)
MIG_INC := $(HOST)/mig-include
MIG_MACHINE := $(MIG_INC)/mach/machine
MIG_CPPFLAGS := -I$(MIG_INC) $(HOST_MACH_INC) -I$(MIG_SRC) -I$(HOST)/mig -D$(MIG_ABI)
CONFIG_CPPFLAGS := -I$(CONFIG_SRC) -I$(HOST)/config
MAKEBOOT_CPPFLAGS := $(HOST_MACH_INC) -I$(BOOT_SRC) -I$(ROOT)/bootstrap
$(MIG_MACHINE): $(KERNEL)/mach/$(ARCH)/vm_types.h
	mkdir -p $(@D)
	ln -sfn $(KERNEL)/mach/$(ARCH) $@

MIG_NAMES := migcom error string type routine statement global \
    header user server utils parser lexxer
CONFIG_NAMES := main gram parse mkioconf mkmakefile mkheaders mkglue
MIG_OBJS := $(addprefix $(HOST)/mig/,$(addsuffix .o,$(MIG_NAMES)))
CONFIG_OBJS := $(addprefix $(HOST)/config/,$(addsuffix .o,$(CONFIG_NAMES)))
BOOT_OBJS := $(addprefix $(HOST)/makeboot/,build_boot.o exec.o cross_32_to_64.o)

host-tools: $(addprefix $(HOST_BIN)/,mig migcom config doconf makeboot)

# Stage only Mach public headers; never put kernel/sys ahead of host libc.
$(HOST_INC)/mach/machine: $(KERNEL)/mach/i386/vm_types.h
	mkdir -p $(HOST_INC)/mach
	ln -sfn $(KERNEL)/mach/i386 $@
$(HOST_INC)/mach/%.h: $(KERNEL)/mach/%.h
	mkdir -p $(@D)
	ln -sfn $< $@
HOST_HEADERS := $(HOST_INC)/mach/machine $(patsubst $(KERNEL)/mach/%.h,$(HOST_INC)/mach/%.h,$(wildcard $(KERNEL)/mach/*.h))

$(HOST)/mig/parser.c $(HOST)/mig/parser.h &: $(MIG_SRC)/parser.y
	mkdir -p $(@D)
	$(BISON) -d -o $(HOST)/mig/parser.c $<
$(HOST)/mig/lexxer.c: $(MIG_SRC)/lexxer.l $(HOST)/mig/parser.h
	$(FLEX) -o $@ $<
$(HOST)/config/gram.c $(HOST)/config/gram.h &: $(CONFIG_SRC)/gram.y
	mkdir -p $(@D)
	$(BISON) -d -o $(HOST)/config/gram.c $<
$(HOST)/config/parse.c: $(CONFIG_SRC)/parse.l $(HOST)/config/gram.h
	$(FLEX) -o $@ $<

$(HOST)/mig/%.o: $(MIG_SRC)/%.c | $(HOST_HEADERS) $(MIG_MACHINE)
	mkdir -p $(@D)
	$(HOST_COMPILE) $(MIG_CPPFLAGS) -MMD -MP -c $< -o $@
$(HOST)/mig/%.o: $(HOST)/mig/%.c | $(HOST_HEADERS) $(MIG_MACHINE)
	$(HOST_COMPILE) $(MIG_CPPFLAGS) -MMD -MP -c $< -o $@
$(HOST)/config/%.o: $(CONFIG_SRC)/%.c $(HOST)/config/gram.h
	mkdir -p $(@D)
	$(HOST_COMPILE) $(CONFIG_CPPFLAGS) -MMD -MP -c $< -o $@
$(HOST)/config/%.o: $(HOST)/config/%.c
	$(HOST_COMPILE) $(CONFIG_CPPFLAGS) -MMD -MP -c $< -o $@
$(HOST)/makeboot/%.o: $(BOOT_SRC)/%.c | $(HOST_HEADERS)
	mkdir -p $(@D)
	$(HOST_COMPILE) $(MAKEBOOT_CPPFLAGS) -MMD -MP -c $< -o $@
$(HOST)/makeboot/exec.o: $(BOOT_SRC)/i386/exec.c | $(HOST_HEADERS)
	mkdir -p $(@D)
	$(HOST_COMPILE) $(MAKEBOOT_CPPFLAGS) -MMD -MP -c $< -o $@

$(HOST_BIN)/migcom: $(MIG_OBJS)
	mkdir -p $(@D)
	$(HOST_CC) $(HOST_CFLAGS) $^ -o $@
$(HOST_BIN)/config: $(CONFIG_OBJS)
	mkdir -p $(@D)
	$(HOST_CC) $(HOST_CFLAGS) $^ -o $@
$(HOST_BIN)/makeboot: $(BOOT_OBJS)
	mkdir -p $(@D)
	$(HOST_CC) $(HOST_CFLAGS) $^ -o $@
$(HOST_BIN)/mig: $(MIG_SRC)/mig.sh
	mkdir -p $(@D)
	cp $< $@
	chmod +x $@
$(HOST_BIN)/doconf: $(KERNEL)/src/doconf/doconf.sh
	mkdir -p $(@D)
	cp $< $@
	chmod +x $@

-include $(MIG_OBJS:.o=.d) $(CONFIG_OBJS:.o=.d) $(BOOT_OBJS:.o=.d)

# Focused native regressions for the Phase 5.1 runtime hotfixes.
# Override HOST_TEST_FLAGS if sanitizers are not installed on the host.
HOST_TEST_FLAGS ?= -O1 -g -fsanitize=address,undefined
HOST_TEST_SECTIONS := -ffunction-sections -fdata-sections
HOST_TEST_DIR := $(HOST)/tests

.PHONY: check-host-hotfix check-mig-format check-config-headers
check-host-hotfix: check-mig-format check-config-headers

check-mig-format: | $(HOST_HEADERS) $(MIG_MACHINE)
	mkdir -p $(HOST_TEST_DIR)
	$(HOST_CC) $(HOST_TOOL_CFLAGS) $(HOST_TEST_FLAGS) $(HOST_TEST_SECTIONS) \
	    -I$(MIG_INC) $(HOST_MACH_INC) -I$(MIG_SRC) -D$(MIG_ABI) \
	    $(ROOT)/tests/modern/mig-format.c $(MIG_SRC)/utils.c \
	    -Wl,--gc-sections -o $(HOST_TEST_DIR)/mig-format
	$(HOST_TEST_DIR)/mig-format

check-config-headers: $(HOST)/config/gram.c $(HOST)/config/gram.h
	mkdir -p $(HOST_TEST_DIR)/config/AMD64
	$(HOST_CC) $(HOST_TOOL_CFLAGS) $(HOST_TEST_FLAGS) $(HOST_TEST_SECTIONS) \
	    -I$(CONFIG_SRC) -I$(HOST)/config -Dmain=config_main \
	    -c $(CONFIG_SRC)/main.c -o $(HOST_TEST_DIR)/config/main.o
	$(HOST_CC) $(HOST_TOOL_CFLAGS) $(HOST_TEST_FLAGS) $(HOST_TEST_SECTIONS) \
	    -I$(CONFIG_SRC) -I$(HOST)/config \
	    $(ROOT)/tests/modern/config-headers.c $(CONFIG_SRC)/mkheaders.c \
	    $(HOST)/config/gram.c $(HOST_TEST_DIR)/config/main.o \
	    -Wl,--gc-sections -o $(HOST_TEST_DIR)/config/config-headers
	cd $(HOST_TEST_DIR)/config && ./config-headers
