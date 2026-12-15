ifeq ($(origin BUILD_DIR),undefined)
.DEFAULT_GOAL := all
.PHONY: all
all:
	$(MAKE) -C ../../.. user-threads
else
THREADS_SRC := $(ROOT)/user/threads/amd64
THREADS_OBJ := $(BUILD_DIR)/threads
THREADS_LIB := $(THREADS_OBJ)/libthreads.a
THREADS_RULES := $(USER_RULES) $(ROOT)/user/threads/Makefile $(THREADS_SRC)/Makefile

CCTYPE := target
SRCDIR := $(THREADS_SRC)
OBJDIR := $(THREADS_OBJ)
C_OFILES := cthreads.o sync.o
S_OFILES := yield.o
MODULE_CFLAGS := $(USER_CFLAGS) $(USER_STRICT_CFLAGS) -Oz
MODULE_ASFLAGS := $(USER_CFLAGS)
RULE_DEPS := $(THREADS_RULES)
LIBRARIES := libthreads.a
libthreads.a_OFILES := $(C_OFILES) $(S_OFILES)
include $(RULES_MK)

$(THREADS_OBJ)/cthreads.o: $(MACH_USER_HEADERS)
.PHONY: user-threads
user-threads: $(THREADS_LIB)
include $(ROOT)/tests/modern/threads.mk
endif
