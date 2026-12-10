# Original doconf/config and target include aliases.
ifeq ($(origin ROOT),undefined)
.DEFAULT_GOAL := configure
.DELETE_ON_ERROR:
include $(abspath ../../Makeconf.gnu)
include $(KERNEL)/src/GNUmakefile
endif

MASTER_FILES := $(CONF)/MASTER $(CONF)/MASTER.local $(CONF)/$(ARCH)/MASTER
MASTER_FILES += $(wildcard $(CONF)/$(ARCH)/MASTER.local)
CONFIG_FILES := $(CONF)/files $(CONF)/$(ARCH)/files
ifeq ($(ARCH),amd64)
CONFIG_PROFILE := $(CONF)/files.bootstrap
CONFIG_TEMPLATE := $(CONF)/template.gnu.mk
CONFIG_MD_TEMPLATE := $(CONF)/amd64/template.gnu.mk
CONFIG_FILES += $(CONFIG_PROFILE) $(CONFIG_MD_TEMPLATE)
else
CONFIG_TEMPLATE := $(CONF)/template.manifest.mk
endif

.PHONY: target-config
# doconf alone does not require the parser/lexer toolchain.
target-config: $(CONFIG_INPUT)
configure: $(CONFIG_MANIFEST)

$(CONFIG_INPUT): $(MASTER_FILES) $(HOST_BIN)/doconf
	mkdir -p $(@D)
	sh $(HOST_BIN)/doconf '$(CONFIG)' $(MASTER_FILES) > $@.tmp
	mv $@.tmp $@

# Keep the original config program and its option/header generation.
$(CONFIG_MANIFEST): $(CONFIG_INPUT) $(HOST_BIN)/config $(CONFIG_FILES) \
    $(CONFIG_TEMPLATE) $(CONF)/GNUmakefile $(ROOT)/Makeconf.gnu
	mkdir -p $(CONFIG_DIR)/conf/$(ARCH)
ifeq ($(ARCH),amd64)
	{ awk '/^OPTIONS\// { print }' $(CONF)/files; cat $(CONFIG_PROFILE); } > $(CONFIG_DIR)/conf/files.tmp
	mv $(CONFIG_DIR)/conf/files.tmp $(CONFIG_DIR)/conf/files
	ln -sfn $(CONFIG_MD_TEMPLATE) $(CONFIG_DIR)/conf/$(ARCH)/template.mk
	ln -sfn $(ROOT)/Makeconf.gnu $(CONFIG_DIR)/conf/Makeconf
else
	ln -sfn $(CONF)/files $(CONFIG_DIR)/conf/files
endif
	ln -sfn $(CONF)/$(ARCH)/files $(CONFIG_DIR)/conf/$(ARCH)/files
	ln -sfn $(CONFIG_TEMPLATE) $(CONFIG_DIR)/conf/template.mk
	cd $(CONFIG_DIR) && $(HOST_BIN)/config -o .. -c conf '$(CONFIG)'
	ln -sfn Makefile.internal $(CONFIG_DIR)/Makefile

# The private machine/ and public mach/machine/ namespaces are distinct.
$(TARGET_INC)/machine:
	mkdir -p $(@D)
	ln -sfn $(KERNEL)/$(ARCH) $@
$(TARGET_INC)/mach/machine:
	mkdir -p $(@D)
	ln -sfn $(KERNEL)/mach/$(ARCH) $@
