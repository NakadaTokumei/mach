# Pure libmach helpers run under the host ABI without invoking Mach traps.
CCTYPE := target
SRCDIR := $(ROOT)/tests/modern
OBJDIR := $(USER_OBJ)
C_OFILES := libmach-helpers.o libmach-server.o libmach-destroy.o
MODULE_CFLAGS := $(USER_CFLAGS) $(USER_STRICT_CFLAGS)
RULE_DEPS := $(USER_RULES) $(ROOT)/tests/modern/libmach.mk
include $(RULES_MK)

$(addprefix $(USER_OBJ)/,libmach-helpers.o libmach-server.o libmach-destroy.o): $(MACH_USER_HEADERS)
$(addprefix $(USER_OBJ)/,libmach-helpers libmach-server libmach-destroy): $(USER_OBJ)/%: $(USER_OBJ)/%.o $(USER_OBJ)/libmach.a
	$(HOST_CC) -no-pie -Wl,--gc-sections $^ -o $@

.PHONY: check-libmach-helpers
check-libmach-helpers: $(USER_OBJ)/libmach-helpers
	$<
	@echo 'Mach libmach: original error tables / received-request MIG reply layout PASS (host)'

.PHONY: check-libmach-server
check-libmach-server: $(USER_OBJ)/libmach-server $(USER_OBJ)/libmach-destroy
	$(USER_OBJ)/libmach-server
	$(USER_OBJ)/libmach-destroy
	@echo 'Mach libmach: server dispatch / reply ownership / failure cleanup PASS (mock transport)'
