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
LIBMACH_MD_OFILES := mach_traps.o memory.o tcb.o
LIBMACH_SA_MD_OFILES := sa_memory.o sa_malloc.o _setjmp.o
C_OFILES := memory.o tcb.o sa_memory.o sa_malloc.o
S_OFILES := mach_traps.o _setjmp.o
MODULE_CFLAGS := $(USER_CFLAGS) $(USER_STRICT_CFLAGS)
MODULE_ASFLAGS := $(USER_CFLAGS)
RULE_DEPS := $(LIBMACH_MD_RULES)

include $(RULES_MK)
include $(LIBMACH_MD_DIR)/mig.mk
$(USER_OBJ)/sa_malloc.o: $(MACH_USER_HEADERS)
endif
