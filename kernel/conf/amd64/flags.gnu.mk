# Common AMD64 compiler policy for the kernel and independent tests.
TARGET_FLAGS := --target=$(TARGET_TRIPLE) -ffreestanding -fno-builtin \
    -fno-stack-protector -fno-pic -fno-pie -fno-omit-frame-pointer \
    -fno-asynchronous-unwind-tables -fno-unwind-tables -mno-red-zone \
    -mno-sse -mno-mmx -msoft-float -mcmodel=small

MACHINE_CFLAGS := -std=gnu11 -Wall -Wextra -Werror
