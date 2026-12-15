ifeq ($(origin BUILD_DIR),undefined)
.DEFAULT_GOAL := all
.PHONY: all
all:
	$(MAKE) -C ../../.. user-crt
else
# Static entry and runtime share the target compilation rules.
CRT_SRC := $(ROOT)/user/crt/amd64
CRT_OBJ := $(BUILD_DIR)/crt
CRT_RULES := $(USER_RULES) $(CRT_SRC)/Makefile
CRT_START := $(CRT_OBJ)/crt0.o
CRT_LIB := $(CRT_OBJ)/libcrt.a

CCTYPE := target
SRCDIR := $(CRT_SRC)
OBJDIR := $(CRT_OBJ)
C_OFILES := start.o tls.o
S_OFILES := crt0.o
MODULE_CFLAGS := $(USER_CFLAGS) $(USER_STRICT_CFLAGS) -Oz
MODULE_ASFLAGS := $(USER_CFLAGS)
RULE_DEPS := $(CRT_RULES)
LIBRARIES := libcrt.a
libcrt.a_OFILES := start.o tls.o
include $(RULES_MK)

$(CRT_OBJ)/start.o $(CRT_OBJ)/tls.o: $(MACH_USER_HEADERS)
.PHONY: user-crt
user-crt: $(CRT_START) $(CRT_LIB)
$(call dir-target,$(CRT_SRC)): $(CRT_START)

include $(ROOT)/tests/modern/crt.mk
endif
