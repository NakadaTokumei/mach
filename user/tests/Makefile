# Architecture-specific regression programs.
ifeq ($(origin BUILD_DIR),undefined)
.DEFAULT_GOAL := all
.PHONY: all
all:
	$(MAKE) -C ../.. user-rpc
else
DIR := $(ROOT)/user/tests
SUBDIRS := $(ARCH)
include $(DIR_RULES_MK)
endif
