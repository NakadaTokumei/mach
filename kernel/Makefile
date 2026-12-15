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

# Kernel build orchestration; configuration owns the linked source list.
.DEFAULT_GOAL := all
.DELETE_ON_ERROR:
include $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../Makeconf)

# The architecture makefile supplies the machine-specific build targets.
.PHONY: all clean
all: $(call dir-target,$(KERNEL))

DIR := $(KERNEL)
SUBDIRS := src conf
include $(DIR_RULES_MK)

include $(CONF)/$(ARCH)/targets.gnu.mk
include $(ROOT)/tests/modern/Makefile

clean:
	rm -rf -- '$(HOST)' '$(OBJ)'
