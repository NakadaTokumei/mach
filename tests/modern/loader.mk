# Run the actual target loader with mock VM/task/thread RPCs on Linux.
LOADER_TEST := $(BUILD_DIR)/loader-test
CCTYPE := target
SRCDIR := $(ROOT)/tests/modern
OBJDIR := $(LOADER_TEST)
C_OFILES := loader-host.o
MODULE_CFLAGS := $(USER_CFLAGS) $(USER_STRICT_CFLAGS)
RULE_DEPS := $(USER_RULES) $(ROOT)/tests/modern/loader.mk
include $(RULES_MK)

$(LOADER_TEST)/loader-host.o: $(MACH_USER_HEADERS)
$(LOADER_TEST)/loader-host: $(LOADER_TEST)/loader-host.o $(LOADER_LIB)
	$(HOST_CC) -no-pie -Wl,--gc-sections $^ -o $@

.PHONY: check-mach-loader
check-mach-loader: $(LOADER_TEST)/loader-host
	$<
	@echo 'Mach loader: ELF validation / remote layout / argv / envp / TLS / RPC rollback PASS (mock RPC)'
