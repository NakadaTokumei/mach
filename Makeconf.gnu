# Shared GNU Make build configuration; historical ODE Makeconf is unchanged.
# Build directories and tools -------------------------------------------------
ROOT := $(abspath $(dir $(realpath $(lastword $(MAKEFILE_LIST)))))
OUT ?= $(ROOT)/out
override OUT := $(abspath $(OUT))
ARCH ?= amd64
HOST := $(OUT)/host/$(ARCH)
OBJ := $(OUT)/$(ARCH)
KERNEL := $(ROOT)/kernel
TARGET_INC := $(OBJ)/include

HOST_CC ?= clang
TARGET_CC ?= clang
TARGET_LD ?= ld.lld
TARGET_OBJCOPY ?= llvm-objcopy
BISON ?= bison
FLEX ?= flex
PYTHON ?= python3
HOST_CFLAGS ?= -O2 -g
TARGET_CFLAGS ?= -O1 -g

ifeq ($(ARCH),amd64)
TARGET_TRIPLE ?= x86_64-unknown-none-elf
CONFIG ?= AMD64
else ifeq ($(ARCH),i386)
TARGET_TRIPLE ?= i386-unknown-none-elf
CONFIG ?= STD+at+com+hd+fd+ipc_compat
else
$(error Unsupported ARCH=$(ARCH))
endif

# Target-only compatibility policy for the original Mach C sources.
# Host tools and new machine code retain their stricter C11 policies.
TARGET_LEGACY_CFLAGS := -std=gnu89 -fcommon \
    -Wno-deprecated-non-prototype -Wno-implicit-int \
    -Wno-implicit-function-declaration -Wno-int-conversion \
    -Wno-incompatible-pointer-types -Wno-extra-tokens

HOST_BIN := $(HOST)/bin
CONF := $(KERNEL)/conf
CONFIG_DIR := $(OBJ)/config/$(CONFIG)
CONFIG_INPUT := $(CONFIG_DIR)/$(CONFIG)
CONFIG_MANIFEST := $(CONFIG_DIR)/Makefile.internal
TARGET_HEADERS := $(TARGET_INC)/machine $(TARGET_INC)/mach/machine
