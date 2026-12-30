# Shared freestanding ABI flags for user programs and jLibC.
# Override with `make USER_FP=soft` (default: hard).
USER_FP ?= hard

# Prefer the public C headers (notably elf.h) over kernel-only names.
INC    := -I$(USER_SRC)/../jLibC/include -I$(USER_SRC)/../src/include
COMMON := -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -O2 -Wall -Wextra -Werror $(INC)

# Objects built with different calling conventions must never be reused.
# Each output directory has exactly one stamp, even across hard -> soft -> hard.
FP_STAMP := .user-fp-$(USER_FP)
%/$(FP_STAMP):
	@mkdir -p $(@D)
	@rm -f $(@D)/.user-fp-hard $(@D)/.user-fp-soft
	@touch $@

ifeq ($(USER_FP),hard)
    COMMON += -frounding-math -ffp-contract=off
    X64_FP_FLAGS  := -msse2 -mno-mmx -mno-avx -mno-avx512f -DJOS_HARD_FLOAT=1
    AA64_FP_FLAGS := -march=armv8-a+fp+simd -DJOS_HARD_FLOAT=1
    RV64_FP_FLAGS := -march=rv64gc -mabi=lp64d -DJOS_HARD_FLOAT=1
else ifeq ($(USER_FP),soft)
    X64_FP_FLAGS  := -msoft-float -mno-sse -mno-mmx -DJOS_HARD_FLOAT=0
    AA64_FP_FLAGS := -mgeneral-regs-only -DJOS_HARD_FLOAT=0
    RV64_FP_FLAGS := -march=rv64imac -mabi=lp64 -DJOS_HARD_FLOAT=0
else
    $(error Invalid USER_FP='$(USER_FP)'. Choose 'hard' or 'soft')
endif

X64_CFLAGS  := --target=x86_64-unknown-none-elf  -mno-red-zone $(X64_FP_FLAGS) $(COMMON)
AA64_CFLAGS := --target=aarch64-unknown-none-elf $(AA64_FP_FLAGS) $(COMMON)
RV64_CFLAGS := --target=riscv64-unknown-none-elf $(RV64_FP_FLAGS) -mcmodel=medany -mno-relax $(COMMON)

USER_CFLAGS_x86_64  = $(X64_CFLAGS)
USER_CFLAGS_aarch64 = $(AA64_CFLAGS)
USER_CFLAGS_riscv64 = $(RV64_CFLAGS)
