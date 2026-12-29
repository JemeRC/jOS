# Included by the kernel build, also usable via make -C user.
ifeq ($(origin USER_SRC),undefined)
USER_SRC := .
OUT_DIR  := ../build/user
CC       := clang
LD       := ld.lld
USER_CC  := $(CC)
USER_LD  := $(LD)
.PHONY: all clean
all: user-programs
clean:
	rm -rf $(OUT_DIR)
endif

USER_CC ?= clang
USER_LD ?= ld.lld
INC     := -I$(USER_SRC)/../src/include
COMMON  := -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -O2 -Wall -Wextra -Werror $(INC)

X64_CFLAGS  := --target=x86_64-unknown-none-elf  -mno-red-zone -mno-sse -mno-mmx $(COMMON)
AA64_CFLAGS := --target=aarch64-unknown-none-elf -mgeneral-regs-only $(COMMON)
RV64_CFLAGS := --target=riscv64-unknown-none-elf -march=rv64imac -mabi=lp64 -mcmodel=medany -mno-relax $(COMMON)

PROGS := hello echo ls cat sh

USER_ARCHES := x86_64 aarch64 riscv64
USER_CFLAGS_x86_64 = $(X64_CFLAGS)
USER_CFLAGS_aarch64 = $(AA64_CFLAGS)
USER_CFLAGS_riscv64 = $(RV64_CFLAGS)
USER_LDFLAGS_riscv64 = --no-relax
user_elfs = $(addprefix $(OUT_DIR)/$(1)/,$(addsuffix .elf,$(PROGS)))

.PHONY: user-programs
user-programs: $(foreach arch,$(USER_ARCHES),$(call user_elfs,$(arch)))

define user_rules
$(OUT_DIR)/$(1)/crt0.o: $(USER_SRC)/crt0.S
	@mkdir -p $$(dir $$@)
	$$(USER_CC) $$(USER_CFLAGS_$(1)) -MMD -MP -c $$< -o $$@

$(OUT_DIR)/$(1)/%.o: $(USER_SRC)/%.c
	@mkdir -p $$(dir $$@)
	$$(USER_CC) $$(USER_CFLAGS_$(1)) -MMD -MP -c $$< -o $$@

$(call user_elfs,$(1)): $(OUT_DIR)/$(1)/%.elf: $(OUT_DIR)/$(1)/crt0.o $(OUT_DIR)/$(1)/%.o $(USER_SRC)/user.ld
	$$(USER_LD) -T $(USER_SRC)/user.ld -nostdlib $$(USER_LDFLAGS_$(1)) $$(filter %.o,$$^) -o $$@
endef

$(foreach arch,$(USER_ARCHES),$(eval $(call user_rules,$(arch))))
-include $(foreach arch,$(USER_ARCHES),$(wildcard $(OUT_DIR)/$(arch)/*.d))
