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

# Config-generated graph owns libmach, bootstrap and regression outputs.
ifeq ($(origin BUILD_DIR),undefined)
.DEFAULT_GOAL := all
.PHONY: all
all:
	$(MAKE) -C .. user-libmach user-libmach-sa user-crt user-threads user-loader user-rpc user-bootstrap
else
# Independent userspace library and fixed-address test program; no kernel
# objects or KERNEL defines may enter this archive.
USER_OBJ := $(BUILD_DIR)/user-rpc
USER_INC := $(USER_OBJ)/include
USER_CFLAGS := $(TARGET_FLAGS) $(TARGET_CFLAGS) -ffunction-sections -fdata-sections \
    -DAMD64_USER_LIBMACH -I$(USER_INC) -I$(USER_INC)/mach -I$(USER_INC)/device \
    -I$(TARGET_INC) -I$(KERNEL) -I$(ROOT)/user/libmach
ifeq ($(BUILD_MODE),native)
USER_CFLAGS += -DAMD64_RPC_NATIVE
endif
USER_RULES := $(MAKE_DEFS) $(ROOT)/user/Makefile $(DIR_RULES_MK)
USER_STRICT_CFLAGS := -std=gnu11 -Wall -Wextra -Werror
USER_LINK := $(TARGET_LD) -m elf_x86_64 -nostdlib --gc-sections --build-id=none

DIR := $(ROOT)/user
SUBDIRS := libmach crt threads loader bootstrap tests
include $(DIR_RULES_MK)
include $(ROOT)/user/sdk/Makefile
endif
