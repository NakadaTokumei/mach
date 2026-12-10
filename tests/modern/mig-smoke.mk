# Small end-to-end test of the original MIG; not needed to build the kernel.
MIG_SMOKE_DIR := $(OBJ)/mig-smoke

.PHONY: mig-smoke
mig-smoke: configure $(HOST_BIN)/mig $(HOST_BIN)/migcom | $(TARGET_HEADERS)
	mkdir -p $(MIG_SMOKE_DIR)
	cd $(MIG_SMOKE_DIR) && $(HOST_BIN)/mig \
	    -cc '$(TARGET_CC) -E -x c --target=$(TARGET_TRIPLE)' \
	    -I$(CONFIG_DIR) -I$(TARGET_INC) -I$(KERNEL) \
	    -header notify.h -user notifyUser.c -server notifyServer.c \
	    $(KERNEL)/mach/notify.defs
	test -s $(MIG_SMOKE_DIR)/notify.h && \
	    test -s $(MIG_SMOKE_DIR)/notifyUser.c && \
	    test -s $(MIG_SMOKE_DIR)/notifyServer.c
