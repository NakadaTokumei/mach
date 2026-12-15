ifeq ($(origin BUILD_DIR),undefined)
.DEFAULT_GOAL := all
.PHONY: all
all:
	$(MAKE) -C ../../.. user-loader
else
LOADER_SRC := $(ROOT)/user/loader/amd64
LOADER_OBJ := $(BUILD_DIR)/loader
LOADER_LIB := $(LOADER_OBJ)/libloader.a
LOADER_RULES := $(USER_RULES) $(LOADER_SRC)/Makefile

CCTYPE := target
SRCDIR := $(LOADER_SRC)
OBJDIR := $(LOADER_OBJ)
C_OFILES := elf.o
MODULE_CFLAGS := $(USER_CFLAGS) $(USER_STRICT_CFLAGS) -Oz
RULE_DEPS := $(LOADER_RULES)
LIBRARIES := libloader.a
libloader.a_OFILES := elf.o
include $(RULES_MK)

$(LOADER_OBJ)/elf.o: $(MACH_USER_HEADERS)
.PHONY: user-loader
user-loader: $(LOADER_LIB)
include $(ROOT)/tests/modern/loader.mk
endif
