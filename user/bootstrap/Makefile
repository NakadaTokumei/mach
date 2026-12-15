# Architecture-specific bootstrap services.
ifeq ($(origin BUILD_DIR),undefined)
.DEFAULT_GOAL := all
.PHONY: all
all:
	$(MAKE) -C ../.. user-bootstrap
else
DIR := $(ROOT)/user/bootstrap
SUBDIRS := $(ARCH)
include $(DIR_RULES_MK)
endif
