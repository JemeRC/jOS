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
include $(USER_SRC)/arch.mk

PROGS := hello echo ls cat sleep sh
SH_MODULES := editor parser builtins

USER_ARCHES := x86_64 aarch64 riscv64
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

$(OUT_DIR)/$(1)/sh.elf: $(addprefix $(OUT_DIR)/$(1)/shell/,$(addsuffix .o,$(SH_MODULES)))

$(call user_elfs,$(1)): $(OUT_DIR)/$(1)/%.elf: $(OUT_DIR)/$(1)/crt0.o $(OUT_DIR)/$(1)/%.o $(USER_SRC)/user.ld
	$$(USER_LD) -T $(USER_SRC)/user.ld -nostdlib $$(USER_LDFLAGS_$(1)) $$(filter %.o,$$^) -o $$@
endef

$(foreach arch,$(USER_ARCHES),$(eval $(call user_rules,$(arch))))
-include $(foreach arch,$(USER_ARCHES),$(wildcard $(OUT_DIR)/$(arch)/*.d $(OUT_DIR)/$(arch)/shell/*.d))
