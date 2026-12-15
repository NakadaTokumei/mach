#
# Mach Operating System
# Copyright (c) 1993,1992 Carnegie Mellon University
# All Rights Reserved.
#
# Permission to use, copy, modify and distribute this software and its
# documentation is hereby granted, provided that both the copyright
# notice and this permission notice appear in all copies of the
# software, derivative works or modified versions, and any portions
# thereof, and that both notices appear in supporting documentation.
#
# CARNEGIE MELLON ALLOWS FREE USE OF THIS SOFTWARE IN ITS "AS IS"
# CONDITION.  CARNEGIE MELLON DISCLAIMS ANY LIABILITY OF ANY KIND FOR
# ANY DAMAGES WHATSOEVER RESULTING FROM THE USE OF THIS SOFTWARE.
#
# Carnegie Mellon requests users of this software to return to
#
#  Software Distribution Coordinator  or  Software.Distribution@CS.CMU.EDU
#  School of Computer Science
#  Carnegie Mellon University
#  Pittsburgh PA 15213-3890
#
# any improvements or extensions that they make and grant Carnegie Mellon
# the rights to redistribute these changes.
#
#
# Original ODE declarations and history: Makefile.ode.

# The same module rules serve direct builds and the parent directory graph.
ifeq ($(origin ROOT),undefined)
.DEFAULT_GOAL := all
include ../../../Makeconf
.PHONY: all
all: host-mig
endif

include $(HEADER_RULES_MK)

MIG_SRC := $(KERNEL)/src/mig
MIG_ABI := MIG_TARGET_$(shell printf %s $(ARCH) | tr a-z A-Z)
MIG_INC := $(HOST)/mig-include
MIG_MACHINE := $(MIG_INC)/mach/machine
MIG_CPPFLAGS := -I$(MIG_INC) $(HOST_MACH_INC) -I$(MIG_SRC) \
    -I$(HOST)/mig -D$(MIG_ABI)

$(MIG_MACHINE): | $(KERNEL)/mach/$(ARCH)/vm_types.h
	mkdir -p $(@D)
	ln -sfn $(KERNEL)/mach/$(ARCH) $@

PROGRAMS := migcom
SCRIPTS := mig
CCTYPE := host
OFILES := migcom.o error.o string.o type.o routine.o statement.o global.o \
    header.o user.o server.o utils.o parser.o lexxer.o
GEN_OFILES := parser.o lexxer.o
C_OFILES := $(filter-out $(GEN_OFILES),$(OFILES))
SRCDIR := $(MIG_SRC)
OBJDIR := $(HOST)/mig
INCFLAGS := $(MIG_CPPFLAGS)
HFILES := $(HOST_HEADERS) $(MIG_MACHINE)
MIG_OBJS := $(addprefix $(OBJDIR)/,$(OFILES))

$(OBJDIR)/parser.c $(OBJDIR)/parser.h &: $(SRCDIR)/parser.y
	mkdir -p $(@D)
	$(BISON) -d -o $(HOST)/mig/parser.c $<
$(OBJDIR)/lexxer.c: $(SRCDIR)/lexxer.l $(OBJDIR)/parser.h
	$(FLEX) -o $@ $<

.PHONY: host-mig
host-mig: $(call dir-target,$(SRCDIR))

# Compile-only diagnostics intentionally exclude generated parser objects.
.PHONY: host-mig-core
host-mig-core: $(HOST_BIN)/mig $(addprefix $(OBJDIR)/,$(C_OFILES))
include $(RULES_MK)
$(MIG_OBJS): $(HEADER_RULES_MK)
$(HOST)/mig/lexxer.o: $(HOST)/mig/parser.h
