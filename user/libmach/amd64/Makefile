# AMD64-specific objects are part of the configured libmach archive.
ifeq ($(origin BUILD_DIR),undefined)
.DEFAULT_GOAL := all
.PHONY: all
all:
	$(MAKE) -C ..
else
LIBMACH_MD_RULES := $(USER_RULES) $(LIBMACH_MD_DIR)/Makefile

CCTYPE := target
SRCDIR := $(LIBMACH_MD_DIR)
OBJDIR := $(USER_OBJ)
C_OFILES := memory.o
S_OFILES := mach_traps.o
LIBMACH_MD_OFILES := $(S_OFILES) $(C_OFILES)
MODULE_CFLAGS := $(USER_CFLAGS) $(USER_STRICT_CFLAGS)
MODULE_ASFLAGS := $(USER_CFLAGS)
RULE_DEPS := $(LIBMACH_MD_RULES)

include $(RULES_MK)
include $(LIBMACH_MD_DIR)/mig.mk
endif
