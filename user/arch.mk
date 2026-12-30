# File: ./user/arch.mk
# ==============================================================================
# jOS Shared User-Space & jLibC ABI Flags (x86_64, AArch64 & RISC-V 64)
# ==============================================================================

# ==============================================================================
# FLOATING-POINT ABI PROFILE
# ==============================================================================
# USER_FP=single selects LP64F on RV64 only; other targets keep their hard ABI.
USER_FP ?= hard

# ==============================================================================
# INCLUDE PATHS & COMMON COMPILATION FLAGS
# ==============================================================================
# Prefer the public C headers (notably elf.h) over kernel-only names.
INC    := -I$(USER_SRC)/../jLibC/include -I$(USER_SRC)/../src/include
COMMON := -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie \
          -O2 -Wall -Wextra -Werror $(INC)

# ==============================================================================
# FLOATING-POINT PROFILE FLAGS (HARD / SINGLE / SOFT)
# ==============================================================================
ifneq ($(filter hard single,$(USER_FP)),)
# --- Hardware Floating-Point ABI (hard / single) ---
COMMON        += -frounding-math -ffp-contract=off
X64_FP_FLAGS  := -msse2 -mno-mmx -mno-avx -mno-avx512f -DJOS_HARD_FLOAT=1
AA64_FP_FLAGS := -march=armv8-a+fp+simd -DJOS_HARD_FLOAT=1
ifeq ($(USER_FP),single)
RV64_FP_FLAGS := -march=rv64imafc_zicsr -mabi=lp64f -DJOS_HARD_FLOAT=1
else
RV64_FP_FLAGS := -march=rv64gc -mabi=lp64d -DJOS_HARD_FLOAT=1
endif
else ifeq ($(USER_FP),soft)
# --- Software Floating-Point ABI (soft) ---
X64_FP_FLAGS  := -msoft-float -mno-sse -mno-mmx -DJOS_HARD_FLOAT=0
AA64_FP_FLAGS := -mgeneral-regs-only -DJOS_HARD_FLOAT=0
RV64_FP_FLAGS := -march=rv64imac -mabi=lp64 -DJOS_HARD_FLOAT=0
else
$(error Invalid USER_FP='$(USER_FP)'. Choose 'hard', 'single' or 'soft')
endif

# ==============================================================================
# ARCHITECTURE-SPECIFIC CFLAGS (x86_64, AArch64 & RISC-V 64)
# ==============================================================================

# --- x86_64 / AMD64 ---
X64_CFLAGS          := --target=x86_64-unknown-none-elf -mno-red-zone \
                       $(X64_FP_FLAGS) $(COMMON)

# --- AArch64 / ARM64 ---
AA64_CFLAGS         := --target=aarch64-unknown-none-elf \
                       $(AA64_FP_FLAGS) $(COMMON)

# --- RISC-V 64 ---
RV64_CFLAGS         := --target=riscv64-unknown-none-elf $(RV64_FP_FLAGS) \
                       -mcmodel=medany -mno-relax $(COMMON)

# --- Exported Per-Architecture Flags ---
USER_CFLAGS_x86_64   = $(X64_CFLAGS)
USER_CFLAGS_aarch64  = $(AA64_CFLAGS)
USER_CFLAGS_riscv64  = $(RV64_CFLAGS)

# ==============================================================================
# ABI STAMP TRACKING
# ==============================================================================
# Objects built with different calling conventions must never be reused.
# Each output directory keeps exactly one stamp across hard -> soft -> hard.
FP_STAMP := .user-fp-$(USER_FP)

%/$(FP_STAMP):
	@mkdir -p $(@D)
	@rm -f $(@D)/.user-fp-hard $(@D)/.user-fp-soft $(@D)/.user-fp-single
	@touch $@