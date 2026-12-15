# Test the target TLS runtime with mock VM/thread RPCs, never changing Linux FS.
CRT_TEST := $(BUILD_DIR)/crt-test
CCTYPE := target
SRCDIR := $(ROOT)/tests/modern
OBJDIR := $(CRT_TEST)
C_OFILES := crt-tls.o
MODULE_CFLAGS := $(USER_CFLAGS) $(USER_STRICT_CFLAGS)
RULE_DEPS := $(USER_RULES) $(ROOT)/tests/modern/crt.mk
include $(RULES_MK)

$(CRT_TEST)/crt-tls.o: $(MACH_USER_HEADERS)
$(CRT_TEST)/crt-tls: $(CRT_TEST)/crt-tls.o $(CRT_LIB)
	$(HOST_CC) -no-pie -Wl,--gc-sections $^ -o $@

.PHONY: check-mach-crt
check-mach-crt: $(CRT_TEST)/crt-tls
	$<
	@echo 'Mach CRT: static TLS layout / initialized data / zero fill / self TCB / rollback PASS (mock RPC)'
