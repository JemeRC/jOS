# Shared freestanding ABI flags for user programs and jLibC.
INC     := -I$(USER_SRC)/../src/include
COMMON  := -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -O2 -Wall -Wextra -Werror $(INC)

X64_CFLAGS  := --target=x86_64-unknown-none-elf  -mno-red-zone -mno-sse -mno-mmx $(COMMON)
AA64_CFLAGS := --target=aarch64-unknown-none-elf -mgeneral-regs-only $(COMMON)
RV64_CFLAGS := --target=riscv64-unknown-none-elf -march=rv64imac -mabi=lp64 -mcmodel=medany -mno-relax $(COMMON)

USER_CFLAGS_x86_64 = $(X64_CFLAGS)
USER_CFLAGS_aarch64 = $(AA64_CFLAGS)
USER_CFLAGS_riscv64 = $(RV64_CFLAGS)
