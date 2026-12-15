# Host and target toolchain policy.
HOST_CC ?= clang
TARGET_CC ?= clang
TARGET_LD ?= ld.lld
TARGET_OBJCOPY ?= llvm-objcopy
BISON ?= bison
FLEX ?= flex
PYTHON ?= python3
HOST_CFLAGS ?= -O2 -g
TARGET_CFLAGS ?= -O1 -g

TARGET_AR ?= llvm-ar

# Target-only compatibility policy for the original Mach C sources.
# Host tools and new machine code retain their stricter C11 policies.
TARGET_LEGACY_CFLAGS := -std=gnu89 -fcommon \
    -Wno-deprecated-non-prototype -Wno-implicit-int \
    -Wno-implicit-function-declaration -Wno-int-conversion \
    -Wno-incompatible-pointer-types -Wno-extra-tokens

# Native host tools use explicit prototypes and strict C11 diagnostics.
HOST_TOOL_CFLAGS := -std=gnu11 -fcommon -Wno-extra-tokens \
    -Werror=implicit-int -Werror=implicit-function-declaration \
    -Werror=return-type -Werror=deprecated-non-prototype \
    -Werror=incompatible-function-pointer-types -Werror=incompatible-pointer-types \
    -Werror=int-conversion -Werror=format
HOST_COMPILE := $(HOST_CC) $(HOST_CFLAGS) $(HOST_TOOL_CFLAGS)

export HOST_CC TARGET_CC TARGET_LD TARGET_AR TARGET_OBJCOPY BISON FLEX PYTHON
export HOST_CFLAGS TARGET_CFLAGS TARGET_TRIPLE
