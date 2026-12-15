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

.PHONY: host-tools-core check-makeboot
host-tools-core: host-mig-core host-makeboot host-doconf
check-makeboot: $(HOST_BIN)/makeboot
	$(PYTHON) $(ROOT)/tests/modern/makeboot.py $(HOST_BIN)/makeboot
