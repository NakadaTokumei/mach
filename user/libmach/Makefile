#
# Mach Operating System
# Copyright (c) 1993,1992,1991,1990,1989 Carnegie Mellon University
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

ifeq ($(origin BUILD_DIR),undefined)
.DEFAULT_GOAL := all
.PHONY: all user-libmach user-libmach-sa
all:
	$(MAKE) -C ../.. user-libmach user-libmach-sa
user-libmach user-libmach-sa:
	$(MAKE) -C ../.. $@
else
# The configured graph owns the archive and all generated interfaces.
LIBMACH_SRC := $(ROOT)/user/libmach
LIBMACH_MD_DIR := $(LIBMACH_SRC)/$(ARCH)
LIBMACH_RULES := $(USER_RULES) $(LIBMACH_SRC)/Makefile

LIBMACH_MI_OFILES := mach_msg.o mig_support.o mig_strncpy.o mach_msg_destroy.o \
    mach_init.o mach_msg_send.o mach_msg_receive.o mig_allocate.o \
    mig_deallocate.o mig_reply_setup.o mach_error_string.o error_codes.o \
    mach_msg_server.o

LIBMACH_SA_MI_OFILES := strlen.o strcmp.o strcpy.o strncpy.o strcat.o \
    doprnt.o sprintf.o printf.o exit.o panic.o mach_error.o get_privileged_ports.o mach_init_sa.o

include $(LIBMACH_MD_DIR)/Makefile

CCTYPE := target
SRCDIR := $(LIBMACH_SRC)
OBJDIR := $(USER_OBJ)
C_OFILES := $(LIBMACH_MI_OFILES)
MODULE_CFLAGS := $(USER_CFLAGS) $(TARGET_LEGACY_CFLAGS)
RULE_DEPS := $(LIBMACH_RULES)

include $(RULES_MK)

CCTYPE := target
SRCDIR := $(LIBMACH_SRC)
OBJDIR := $(USER_OBJ)
C_OFILES := $(LIBMACH_SA_MI_OFILES)
MODULE_CFLAGS := $(USER_CFLAGS) $(USER_STRICT_CFLAGS) -Oz
RULE_DEPS := $(LIBMACH_RULES)
LIBRARIES := libmach.a libmach_sa.a
libmach.a_OFILES := $(LIBMACH_MI_OFILES) $(LIBMACH_MD_OFILES) $(LIBMACH_MIG_OFILES)
libmach_sa.a_OFILES := $(libmach.a_OFILES) $(LIBMACH_SA_MI_OFILES) $(LIBMACH_SA_MD_OFILES)
ARCHIVE_DEPS := $(LIBMACH_MD_RULES) $(LIBMACH_MIG_RULES)

include $(RULES_MK)

# Generated headers needed on the first build, before .d files exist.
$(USER_OBJ)/mig_support.o: $(USER_INC)/mach/mach_port.h
$(USER_OBJ)/mach_msg_destroy.o: $(MACH_USER_HEADERS)
$(addprefix $(USER_OBJ)/,mach_init.o mig_allocate.o mig_deallocate.o \
    mig_reply_setup.o mach_msg_server.o): $(MACH_USER_HEADERS)

$(USER_OBJ)/printf.o: $(USER_INC)/device/device.h
$(USER_OBJ)/get_privileged_ports.o: $(MACH_USER_HEADERS) $(USER_INC)/mach/bootstrap.h
$(USER_OBJ)/exit.o: $(MACH_USER_HEADERS)

.PHONY: user-libmach user-libmach-sa
user-libmach: $(USER_OBJ)/libmach.a
user-libmach-sa: $(USER_OBJ)/libmach_sa.a
include $(ROOT)/tests/modern/standalone.mk
endif
