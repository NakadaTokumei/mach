# The actual freestanding archives are linked against mock Mach RPCs.
# Host libc headers must precede the historical kernel sys/ headers.
THREADS_TEST := $(BUILD_DIR)/threads-test
$(THREADS_TEST)/threads-host: $(ROOT)/tests/modern/threads-host.c $(THREADS_LIB) \
    $(CRT_LIB) $(USER_OBJ)/libmach.a $(MACH_USER_HEADERS) $(ROOT)/tests/modern/threads.mk
	mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -Wall -Wextra -Werror -pthread -no-pie \
	    -DAMD64_USER_LIBMACH -idirafter $(USER_INC) -idirafter $(TARGET_INC) \
	    -idirafter $(KERNEL) -idirafter $(ROOT)/user/libmach \
	    -Wl,--gc-sections $(filter %.c %.a,$^) -o $@

.PHONY: check-mach-threads
check-mach-threads: $(THREADS_TEST)/threads-host
	$<
	@echo 'Mach C Threads: launch rollback / TLS clone / mutex and condition / join / per-thread MIG slots PASS (mock RPC + pthreads)'
