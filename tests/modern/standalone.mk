# Host-only tests link the real target objects with renamed C runtime symbols
# so that the Linux host's libc and process startup are not interposed on.
SA_TEST := $(BUILD_DIR)/sa-test
SA_TEST_SRC := $(ROOT)/tests/modern
SA_TEST_RULES := $(SA_TEST_SRC)/standalone.mk $(SA_TEST_SRC)/standalone.symbols
$(SA_TEST)/libmach_sa.a: $(USER_OBJ)/libmach_sa.a $(SA_TEST_RULES)
	mkdir -p $(@D)
	$(TARGET_OBJCOPY) --redefine-syms=$(SA_TEST_SRC)/standalone.symbols $< $@
$(SA_TEST)/standalone_check.o: $(USER_OBJ)/standalone_check.o $(SA_TEST_RULES)
	mkdir -p $(@D)
	$(TARGET_OBJCOPY) --redefine-syms=$(SA_TEST_SRC)/standalone.symbols $< $@
$(SA_TEST)/standalone-host: $(SA_TEST_SRC)/standalone-host.c $(SA_TEST)/standalone_check.o \
    $(SA_TEST)/libmach_sa.a $(MACH_USER_HEADERS) $(USER_INC)/device/device.h $(SA_TEST_RULES)
	$(HOST_CC) -std=gnu11 -Wall -Wextra -Werror -pthread -no-pie \
	    -DAMD64_USER_LIBMACH -idirafter $(USER_INC) -idirafter $(TARGET_INC) \
	    -idirafter $(KERNEL) -idirafter $(LIBMACH_SRC) \
	    -Wl,--gc-sections $(filter %.c %.o %.a,$^) -o $@

.PHONY: check-mach-sa
check-mach-sa: $(SA_TEST)/standalone-host
	$<
	$(PYTHON) $(SA_TEST_SRC)/archive-rules.py $(ROOT)/makedefs/MakeInc.target '$(TARGET_CC)' '$(TARGET_AR)'
	@echo 'Mach standalone: LP64 formatting / memory / nonlocal jump / allocator / exit / device output PASS (mock RPC + host)'
