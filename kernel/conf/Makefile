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

# Kernel configuration declarations.
ifeq ($(origin ROOT),undefined)
.DEFAULT_GOAL := configure
include $(abspath ../../Makeconf)
# Direct configuration needs only these two host tools.
include $(KERNEL)/src/config/Makefile
include $(KERNEL)/src/doconf/Makefile
endif

# Inputs to the original doconf and config programs.
MASTER_FILES := $(CONF)/MASTER $(CONF)/MASTER.local $(CONF)/$(ARCH)/MASTER
MASTER_FILES += $(wildcard $(CONF)/$(ARCH)/MASTER.local)

CONFIG_MI_FILES := $(CONF)/files
CONFIG_MD_FILES := $(CONF)/$(ARCH)/files

ifeq ($(ARCH),amd64)
CONFIG_PROFILE := $(CONF)/files.bootstrap
CONFIG_TEMPLATE := $(CONF)/template.gnu.mk
CONFIG_MD_TEMPLATE := $(CONF)/amd64/template.gnu.mk
else
CONFIG_TEMPLATE := $(CONF)/template.manifest.mk
endif

include $(HEADER_RULES_MK)
include $(CONFIG_RULES_MK)

.PHONY: $(call dir-target,$(CONF))
$(call dir-target,$(CONF)): configure
