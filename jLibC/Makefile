# File: ./jLibC/Makefile
# ==============================================================================
# jLibC Static Library Build System (Unified: x86_64, AArch64 & RISC-V 64)
# ==============================================================================

# ==============================================================================
# DIRECTORY DEFINITIONS
# ==============================================================================
SOURCE_DIR       = src
INCLUDE_DIR      = include
TEST_DIR         = tests
USER_SRC         = ../user
BUILD_DIR        = ../build/jLibC
HOST_TEST_DIR    = $(BUILD_DIR)/host-tests/$(HOST_ARCH)

# ==============================================================================
# TOOLCHAINS & COMPILATION FLAGS (LLVM / Clang)
# ==============================================================================
# Shared architecture flags live in ../user/arch.mk.
include $(USER_SRC)/arch.mk

ifeq ($(strip $(USER_CFLAGS_x86_64)),)
$(error Missing USER_CFLAGS_x86_64 from $(USER_SRC)/arch.mk)
endif
ifeq ($(strip $(USER_CFLAGS_aarch64)),)
$(error Missing USER_CFLAGS_aarch64 from $(USER_SRC)/arch.mk)
endif
ifeq ($(strip $(USER_CFLAGS_riscv64)),)
$(error Missing USER_CFLAGS_riscv64 from $(USER_SRC)/arch.mk)
endif

COMPILER         = clang
# GNU Make predefines AR=ar (origin "default"), so AR ?= llvm-ar is ignored.
ifneq ($(filter default undefined,$(origin AR)),)
    ARCHIVER     = $(if $(shell command -v llvm-ar),llvm-ar,ar)
else
    ARCHIVER     = $(AR)
endif

COMMON_CPPFLAGS  = -I$(SOURCE_DIR) -I$(USER_SRC)
COMMON_CFLAGS    = -ffunction-sections -fdata-sections

# --- x86_64 Toolchain Flags ---
COMPILER_FLAGS_X86_64  = $(USER_CFLAGS_x86_64) $(COMMON_CPPFLAGS) $(COMMON_CFLAGS) $(CPPFLAGS) $(CFLAGS)

# --- AArch64 (ARM64) Toolchain Flags ---
COMPILER_FLAGS_AA64    = $(USER_CFLAGS_aarch64) $(COMMON_CPPFLAGS) $(COMMON_CFLAGS) $(CPPFLAGS) $(CFLAGS)

# --- RISC-V 64 Toolchain Flags ---
COMPILER_FLAGS_RISCV64 = $(USER_CFLAGS_riscv64) $(COMMON_CPPFLAGS) $(COMMON_CFLAGS) $(CPPFLAGS) $(CFLAGS)

# --- Host Unit-Test Toolchain Flags (ASan + UBSan) ---
HOST_SAN_FLAGS         = -fsanitize=address,undefined -fno-omit-frame-pointer -g
HOST_LIB_FLAGS         = -DJOS_HARD_FLOAT=1 -frounding-math -ffp-contract=off -std=c11 -fno-builtin -O1 -Wall -Wextra -Werror \
                         -I$(INCLUDE_DIR) -I$(SOURCE_DIR) \
                         -I$(USER_SRC) -I$(USER_SRC)/../src/include \
                         -include $(TEST_DIR)/host_prefix.h $(HOST_SAN_FLAGS)
HOST_ASM_FLAGS         = -g -Wall -Wextra -Werror -Wno-unused-command-line-argument \
                         -DJLIBC_SETJMP_SYM=j_setjmp \
                         -DJLIBC_LONGJMP_SYM=j_longjmp
HOST_RUNNER_FLAGS      = -std=c11 -O1 -Wall -Wextra -Werror $(HOST_SAN_FLAGS)

# Preserve backward compatibility with `make ARCH=<arch>` invocations.
ifneq ($(filter command line environment override,$(origin ARCH)),)
ifeq ($(words $(ARCH)),1)
ifneq ($(filter-out x86_64 aarch64 riscv64,$(ARCH)),)
    $(error Unsupported ARCH=$(ARCH). Choose x86_64, aarch64 or riscv64)
endif
else
    $(error Unsupported ARCH='$(ARCH)'. Choose x86_64, aarch64 or riscv64)
endif
    DEFAULT_TARGETS = $(ARCH)
else
    DEFAULT_TARGETS = x86_64 aarch64 riscv64
endif

# ==============================================================================
# MAIN USER COMMANDS (PHONY TARGETS)
# ==============================================================================
.PHONY: all x86_64 aarch64 riscv64 test clean help \
        archive-x86_64 archive-aarch64 archive-riscv64

# Keep `all` first so `make -C jLibC` and `make -C jLibC ARCH=<arch>` build.
all: $(DEFAULT_TARGETS)

help:
	@echo "======================================================================"
	@echo "                    jLibC Build System Help                           "
	@echo "======================================================================"
	@echo "Build Targets:"
	@echo "  make all          - Build libc.a for x86_64, AArch64 and RISC-V 64"
	@echo "  make x86_64       - Build libc.a for x86_64"
	@echo "  make aarch64      - Build libc.a for AArch64 (ARM64)"
	@echo "  make riscv64      - Build libc.a for RISC-V 64"
	@echo "  make ARCH=<arch>  - Build a single arch (x86_64, aarch64, riscv64)"
	@echo ""
	@echo "Test Targets:"
	@echo "  make test         - Host unit tests (ASan + UBSan) and math-bench"
	@echo "  make math-bench   - Compare math results and timings with host libm"
	@echo ""
	@echo "Utility Targets:"
	@echo "  make clean        - Remove the build directory ($(BUILD_DIR))"
	@echo "  make help         - Display this help menu"
	@echo "======================================================================"

# ==============================================================================
# LIBRARY BUILD RULES (UNIFIED PER ARCHITECTURE)
# ==============================================================================

# --- Library Source Lists ---
JLIBC_SRCS = \
	$(SOURCE_DIR)/assert/assert.c \
	$(SOURCE_DIR)/ctype/ctype.c \
	$(SOURCE_DIR)/dirent/dirent.c \
	$(SOURCE_DIR)/errno/errno.c \
	$(SOURCE_DIR)/fcntl/fcntl.c \
	$(SOURCE_DIR)/getopt/getopt.c \
	$(SOURCE_DIR)/libgen/libgen.c \
	$(SOURCE_DIR)/stdio/file.c \
	$(SOURCE_DIR)/stdio/io.c \
	$(SOURCE_DIR)/stdio/printf.c \
	$(SOURCE_DIR)/stdio/scanf.c \
	$(SOURCE_DIR)/stdlib/algo.c \
	$(SOURCE_DIR)/stdlib/alloc.c \
	$(SOURCE_DIR)/stdlib/process.c \
	$(SOURCE_DIR)/stdlib/strto.c \
	$(SOURCE_DIR)/string/mem.c \
	$(SOURCE_DIR)/string/str_core.c \
	$(SOURCE_DIR)/string/str_dup.c \
	$(SOURCE_DIR)/string/str_ext.c \
	$(SOURCE_DIR)/string/str_scan.c \
	$(SOURCE_DIR)/unistd/stat.c \
	$(SOURCE_DIR)/unistd/unistd.c \
	$(SOURCE_DIR)/err/err.c \
	$(SOURCE_DIR)/locale/locale.c \
	$(SOURCE_DIR)/strings/strings.c \
	$(SOURCE_DIR)/utsname/utsname.c \
	$(SOURCE_DIR)/fenv/fenv.c \
	$(SOURCE_DIR)/fenv/soft_float.c \
	$(SOURCE_DIR)/fenv/hard_float.c \
	$(SOURCE_DIR)/spawn/spawn.c \
	$(SOURCE_DIR)/uio/uio.c \
	$(SOURCE_DIR)/wait/wait.c \
	$(SOURCE_DIR)/fnmatch/fnmatch.c \
	$(SOURCE_DIR)/glob/glob.c \
	$(SOURCE_DIR)/ftw/ftw.c \
	$(SOURCE_DIR)/search/search.c

JLIBC_ASM_X86_64  = $(SOURCE_DIR)/setjmp/setjmp_x86_64.S
JLIBC_ASM_AA64    = $(SOURCE_DIR)/setjmp/setjmp_aarch64.S
JLIBC_ASM_RISCV64 = $(SOURCE_DIR)/setjmp/setjmp_riscv64.S

LIB_X86_64      = $(BUILD_DIR)/x86_64/libc.a
LIB_AA64        = $(BUILD_DIR)/aarch64/libc.a
LIB_RISCV64     = $(BUILD_DIR)/riscv64/libc.a

# x86_64 and AArch64 soft profiles prohibit floating-point registers.
# RV64 without D also needs compiler helpers for binary64 operations.
MATH_SRC_DIR = $(SOURCE_DIR)/math
MATH_SRCS = $(wildcard $(MATH_SRC_DIR)/*.c)
NATIVE_MATH = $(if $(filter hard single,$(USER_FP)),$(MATH_SRCS))
# fenv/soft_float.c supplies missing FP operations on RV64.
RV_MATH = $(MATH_SRCS)

LIB_OBJS_X86_64  = $(patsubst $(SOURCE_DIR)/%.c,$(BUILD_DIR)/x86_64/%.o,$(JLIBC_SRCS) $(NATIVE_MATH)) \
                   $(patsubst $(SOURCE_DIR)/%.S,$(BUILD_DIR)/x86_64/%.o,$(JLIBC_ASM_X86_64))
LIB_OBJS_AA64    = $(patsubst $(SOURCE_DIR)/%.c,$(BUILD_DIR)/aarch64/%.o,$(JLIBC_SRCS) $(NATIVE_MATH)) \
                   $(patsubst $(SOURCE_DIR)/%.S,$(BUILD_DIR)/aarch64/%.o,$(JLIBC_ASM_AA64))
LIB_OBJS_RISCV64 = $(patsubst $(SOURCE_DIR)/%.c,$(BUILD_DIR)/riscv64/%.o,$(JLIBC_SRCS) $(RV_MATH)) \
                   $(patsubst $(SOURCE_DIR)/%.S,$(BUILD_DIR)/riscv64/%.o,$(JLIBC_ASM_RISCV64))

# Changes to shared compiler settings must also rebuild existing objects.
$(LIB_OBJS_X86_64) $(LIB_OBJS_AA64) $(LIB_OBJS_RISCV64): Makefile $(USER_SRC)/arch.mk
$(LIB_OBJS_X86_64): $(BUILD_DIR)/x86_64/$(FP_STAMP)
$(LIB_OBJS_AA64): $(BUILD_DIR)/aarch64/$(FP_STAMP)
$(LIB_OBJS_RISCV64): $(BUILD_DIR)/riscv64/$(FP_STAMP)

# --- x86_64 ---
x86_64: $(LIB_X86_64)
	@echo "> jLibC (x86_64) Build Complete!"

$(BUILD_DIR)/x86_64/%.o: $(SOURCE_DIR)/%.c
	@mkdir -p $(dir $@)
	@$(COMPILER) $(COMPILER_FLAGS_X86_64) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/x86_64/%.o: $(SOURCE_DIR)/%.S
	@mkdir -p $(dir $@)
	@$(COMPILER) $(COMPILER_FLAGS_X86_64) -Wno-unused-command-line-argument -MMD -MP -MF $(basename $@).d -c $< -o $@

# Recreate the archive so removing a source also drops its stale member.
$(LIB_X86_64): $(LIB_OBJS_X86_64) archive-x86_64
	@mkdir -p $(dir $@)
	@rm -f $@.tmp
	@$(ARCHIVER) rcs $@.tmp $(filter %.o,$^)
	@mv $@.tmp $@

# --- AArch64 ---
aarch64: $(LIB_AA64)
	@echo "> jLibC (AArch64) Build Complete!"

$(BUILD_DIR)/aarch64/%.o: $(SOURCE_DIR)/%.c
	@mkdir -p $(dir $@)
	@$(COMPILER) $(COMPILER_FLAGS_AA64) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/aarch64/%.o: $(SOURCE_DIR)/%.S
	@mkdir -p $(dir $@)
	@$(COMPILER) $(COMPILER_FLAGS_AA64) -Wno-unused-command-line-argument -MMD -MP -MF $(basename $@).d -c $< -o $@

$(LIB_AA64): $(LIB_OBJS_AA64) archive-aarch64
	@mkdir -p $(dir $@)
	@rm -f $@.tmp
	@$(ARCHIVER) rcs $@.tmp $(filter %.o,$^)
	@mv $@.tmp $@

# --- RISC-V 64 ---
riscv64: $(LIB_RISCV64)
	@echo "> jLibC (RISC-V 64) Build Complete!"

$(BUILD_DIR)/riscv64/%.o: $(SOURCE_DIR)/%.c
	@mkdir -p $(dir $@)
	@$(COMPILER) $(COMPILER_FLAGS_RISCV64) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/riscv64/%.o: $(SOURCE_DIR)/%.S
	@mkdir -p $(dir $@)
	@$(COMPILER) $(COMPILER_FLAGS_RISCV64) -Wno-unused-command-line-argument -MMD -MP -MF $(basename $@).d -c $< -o $@

$(LIB_RISCV64): $(LIB_OBJS_RISCV64) archive-riscv64
	@mkdir -p $(dir $@)
	@rm -f $@.tmp
	@$(ARCHIVER) rcs $@.tmp $(filter %.o,$^)
	@mv $@.tmp $@

# ==============================================================================
# HOST UNIT TEST RULES (ASan + UBSan)
# ==============================================================================
HOST_TEST_SRCS = $(JLIBC_SRCS)
HOST_ARCH ?= $(firstword $(subst -, ,$(shell $(COMPILER) -dumpmachine 2>/dev/null)))
HOST_TEST_ASM  = $(SOURCE_DIR)/setjmp/setjmp_$(HOST_ARCH).S
HOST_TEST_OBJS = $(patsubst $(SOURCE_DIR)/%.c,$(HOST_TEST_DIR)/%.o,$(HOST_TEST_SRCS)) \
                 $(patsubst $(SOURCE_DIR)/%.S,$(HOST_TEST_DIR)/%.o,$(HOST_TEST_ASM)) \
                 $(HOST_TEST_DIR)/test_runtime.o
HOST_TEST_RUNNER_OBJ = $(HOST_TEST_DIR)/test_jlibc.o
HOST_TEST_BIN        = $(HOST_TEST_DIR)/run_tests

$(HOST_TEST_OBJS) $(HOST_TEST_RUNNER_OBJ): Makefile

# Use the host ABI for setjmp even when ARCH selects a cross target.
test: $(HOST_TEST_BIN) math-bench
	@$(HOST_TEST_BIN)

$(HOST_TEST_DIR)/%.o: $(SOURCE_DIR)/%.c
	@mkdir -p $(dir $@)
	@$(COMPILER) $(HOST_LIB_FLAGS) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(HOST_TEST_DIR)/%.o: $(SOURCE_DIR)/%.S
	@mkdir -p $(dir $@)
	@$(COMPILER) $(HOST_ASM_FLAGS) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(HOST_TEST_DIR)/test_runtime.o: $(TEST_DIR)/test_runtime.c
	@mkdir -p $(dir $@)
	@$(COMPILER) $(HOST_LIB_FLAGS) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(HOST_TEST_RUNNER_OBJ): $(TEST_DIR)/test_jlibc.c
	@mkdir -p $(dir $@)
	@$(COMPILER) $(HOST_RUNNER_FLAGS) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(HOST_TEST_BIN): $(HOST_TEST_OBJS) $(HOST_TEST_RUNNER_OBJ)
	@mkdir -p $(dir $@)
	@$(COMPILER) $(HOST_SAN_FLAGS) -no-pie -o $@ $(filter %.o,$^)

# ==============================================================================
# DEPENDENCY FILES
# ==============================================================================
-include $(LIB_OBJS_X86_64:.o=.d) $(LIB_OBJS_AA64:.o=.d) $(LIB_OBJS_RISCV64:.o=.d)
-include $(HOST_TEST_OBJS:.o=.d) $(HOST_TEST_RUNNER_OBJ:.o=.d)

# ==============================================================================
# UTILITY DIRECTIVES
# ==============================================================================
clean:
	@rm -rf $(BUILD_DIR)
	@echo "> Removed Build Directory"

MATH_BENCH_DIR   = $(BUILD_DIR)/math-bench/$(HOST_ARCH)
MATH_BENCH_OBJS  = $(patsubst $(MATH_SRC_DIR)/%.c,$(MATH_BENCH_DIR)/%.o,$(MATH_SRCS))
MATH_BENCH_BIN   = $(MATH_BENCH_DIR)/math_bench

MATH_RENAME_DEFS = \
	-Dsigngam=jlibc_signgam -Droundf=jlibc_roundf -Dsin=jlibc_sin -Dcos=jlibc_cos -Dtan=jlibc_tan \
	-Dasin=jlibc_asin -Dacos=jlibc_acos -Datan=jlibc_atan -Datan2=jlibc_atan2 \
	-Dsinh=jlibc_sinh -Dcosh=jlibc_cosh -Dtanh=jlibc_tanh \
	-Dasinh=jlibc_asinh -Dacosh=jlibc_acosh -Datanh=jlibc_atanh \
	-Dexp=jlibc_exp -Dexp2=jlibc_exp2 -Dexpm1=jlibc_expm1 \
	-Dlog=jlibc_log -Dlog10=jlibc_log10 -Dlog1p=jlibc_log1p -Dlog2=jlibc_log2 \
	-Dfrexp=jlibc_frexp -Dldexp=jlibc_ldexp -Dilogb=jlibc_ilogb -Dlogb=jlibc_logb \
	-Dmodf=jlibc_modf -Dscalbn=jlibc_scalbn -Dscalbln=jlibc_scalbln \
	-Dfabs=jlibc_fabs -Dsqrt=jlibc_sqrt -Dcbrt=jlibc_cbrt -Dhypot=jlibc_hypot -Dpow=jlibc_pow \
	-Derf=jlibc_erf -Derfc=jlibc_erfc -Dlgamma=jlibc_lgamma -Dtgamma=jlibc_tgamma \
	-Dceil=jlibc_ceil -Dfloor=jlibc_floor -Dtrunc=jlibc_trunc -Dround=jlibc_round -Drint=jlibc_rint \
	-Dfmod=jlibc_fmod -Dremainder=jlibc_remainder -Dremquo=jlibc_remquo \
	-Dcopysign=jlibc_copysign -Dnan=jlibc_nan -Dnextafter=jlibc_nextafter \
	-Dfdim=jlibc_fdim -Dfmax=jlibc_fmax -Dfmin=jlibc_fmin -Dfma=jlibc_fma \
	-Dj0=jlibc_j0 -Dj1=jlibc_j1 -Djn=jlibc_jn -Dy0=jlibc_y0 -Dy1=jlibc_y1 -Dyn=jlibc_yn

MATH_BENCH_LIB_FLAGS  = -O2 -ffreestanding -fno-builtin -ffp-contract=off -frounding-math -Wall -Wextra -Werror -fvisibility=hidden \
                        -I$(MATH_SRC_DIR) -I$(INCLUDE_DIR) -I$(SOURCE_DIR) $(MATH_RENAME_DEFS)
MATH_BENCH_LINK_FLAGS = -O2 -Wall -Wextra -Werror -fno-builtin

.PHONY: math-bench

math-bench: $(MATH_BENCH_BIN)
	@$(MATH_BENCH_BIN)

$(MATH_BENCH_DIR)/%.o: $(MATH_SRC_DIR)/%.c Makefile
	@mkdir -p $(dir $@)
	@$(COMPILER) $(MATH_BENCH_LIB_FLAGS) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(MATH_BENCH_BIN): $(TEST_DIR)/math_bench.c $(MATH_BENCH_OBJS)
	@mkdir -p $(dir $@)
	@$(COMPILER) $(MATH_BENCH_LINK_FLAGS) $< $(MATH_BENCH_OBJS) -lm -o $@

-include $(MATH_BENCH_OBJS:.o=.d)
