# CRT is a separate SDK artifact, not part of libmach.a.
ifeq ($(origin BUILD_DIR),undefined)
.DEFAULT_GOAL := all
.PHONY: all
all:
	$(MAKE) -C ../.. user-crt
else
DIR := $(ROOT)/user/crt
SUBDIRS := $(ARCH)
include $(DIR_RULES_MK)
endif
