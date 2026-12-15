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
# then rights to redistribute these changes.
#
#
# Original ODE declarations and history: Makefile.ode.

# The same module rules serve direct builds and the parent directory graph.
ifeq ($(origin ROOT),undefined)
.DEFAULT_GOAL := all
include ../../../Makeconf
.PHONY: all
all: host-makeboot
endif

include $(HEADER_RULES_MK)

MAKEBOOT_SRC := $(KERNEL)/src/makeboot
MAKEBOOT_CPPFLAGS := $(HOST_MACH_INC) -I$(MAKEBOOT_SRC) -I$(ROOT)/bootstrap

PROGRAMS := makeboot
CCTYPE := host
OFILES := build_boot.o exec.o cross_32_to_64.o
C_OFILES := build_boot.o cross_32_to_64.o
SRCDIR := $(MAKEBOOT_SRC)
OBJDIR := $(HOST)/makeboot
INCFLAGS := $(MAKEBOOT_CPPFLAGS)
HFILES := $(HOST_HEADERS)
BOOT_OBJS := $(addprefix $(OBJDIR)/,$(OFILES))

$(OBJDIR)/exec.o: $(SRCDIR)/i386/exec.c
	mkdir -p $(@D)
	$(HOST_COMPILE) $(LOCAL_CFLAGS) -MMD -MP -c $< -o $@

.PHONY: host-makeboot
host-makeboot: $(call dir-target,$(SRCDIR))
include $(RULES_MK)
$(BOOT_OBJS): $(HEADER_RULES_MK)
