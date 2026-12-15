#
# Mach Operating System
# Copyright (c) 1993-1989 Carnegie Mellon University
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
all: host-config
endif

CONFIG_SRC := $(KERNEL)/src/config
CONFIG_CPPFLAGS := -I$(CONFIG_SRC) -I$(HOST)/config

PROGRAMS := config
CCTYPE := host
OFILES := main.o gram.o parse.o mkioconf.o mkmakefile.o mkheaders.o mkglue.o
GEN_OFILES := gram.o parse.o
C_OFILES := $(filter-out $(GEN_OFILES),$(OFILES))
SRCDIR := $(CONFIG_SRC)
OBJDIR := $(HOST)/config
INCFLAGS := $(CONFIG_CPPFLAGS)
HFILES := $(OBJDIR)/gram.h
CONFIG_OBJS := $(addprefix $(OBJDIR)/,$(OFILES))

$(OBJDIR)/gram.c $(OBJDIR)/gram.h &: $(SRCDIR)/gram.y
	mkdir -p $(@D)
	$(BISON) -d -o $(HOST)/config/gram.c $<
$(OBJDIR)/parse.c: $(SRCDIR)/parse.l $(OBJDIR)/gram.h
	$(FLEX) -o $@ $<

.PHONY: host-config
host-config: $(call dir-target,$(SRCDIR))
include $(RULES_MK)
$(CONFIG_OBJS): $(HOST)/config/gram.h
