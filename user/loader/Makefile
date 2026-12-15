ifeq ($(origin BUILD_DIR),undefined)
.DEFAULT_GOAL := all
.PHONY: all
all:
	$(MAKE) -C ../.. user-loader
else
DIR := $(ROOT)/user/loader
SUBDIRS := $(ARCH)
include $(DIR_RULES_MK)
endif
