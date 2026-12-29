# File: ./user/Makefile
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

JLIBC_DIR  := $(abspath $(USER_SRC)/../jLibC)
JLIBC_OUT  := $(abspath $(OUT_DIR)/..)/jLibC
JLIBC_DEPS := $(wildcard $(JLIBC_DIR)/Makefile \
                         $(JLIBC_DIR)/include/*.h \
                         $(JLIBC_DIR)/include/*/*.h \
                         $(JLIBC_DIR)/src/*/*.h \
                         $(JLIBC_DIR)/src/*/*.c) \
              $(USER_SRC)/arch.mk \
              $(USER_SRC)/jos_user.h \
              $(USER_SRC)/../src/include/syscall_abi.h \
              $(USER_SRC)/../src/include/bootinfo.h

USER_JLIBC_FLAGS    := -I$(JLIBC_DIR)/include -ffunction-sections -fdata-sections
USER_LDFLAGS_COMMON := --gc-sections

PROGS := hello echo ls cat sleep sh
SH_MODULES := editor parser builtins pipeline

USER_ARCHES := x86_64 aarch64 riscv64
USER_LDFLAGS_riscv64 = --no-relax
user_elfs = $(OUT_DIR)/$(1)/abi_probe.elf $(call native_elfs,$(1))
native_elfs = $(addprefix $(OUT_DIR)/$(1)/,$(addsuffix .elf,$(PROGS)))

.PHONY: user-programs
user-programs: $(foreach arch,$(USER_ARCHES),$(call user_elfs,$(arch)))

define user_rules
$(JLIBC_OUT)/$(1)/libc.a: $(JLIBC_DEPS)
	@$$(MAKE) -C $(JLIBC_DIR) BUILD_DIR=$(JLIBC_OUT) $(1)

$(OUT_DIR)/$(1)/crt0.o: $(USER_SRC)/crt0.S
	@mkdir -p $$(dir $$@)
	$$(USER_CC) $$(USER_CFLAGS_$(1)) -MMD -MP -c $$< -o $$@

$(OUT_DIR)/$(1)/%.o: $(USER_SRC)/%.c
	@mkdir -p $$(dir $$@)
	$$(USER_CC) $$(USER_CFLAGS_$(1)) $$(USER_JLIBC_FLAGS) -MMD -MP -c $$< -o $$@

$(OUT_DIR)/$(1)/hello.elf: $(OUT_DIR)/$(1)/alpha_v.o

$(OUT_DIR)/$(1)/sh.elf: $(addprefix $(OUT_DIR)/$(1)/shell/,$(addsuffix .o,$(SH_MODULES)))

$(OUT_DIR)/$(1)/abi_probe.o: $(USER_SRC)/abi_probe.S
	@mkdir -p $$(dir $$@)
	$$(USER_CC) $$(USER_CFLAGS_$(1)) -c $$< -o $$@

$(OUT_DIR)/$(1)/abi_probe.elf: $(OUT_DIR)/$(1)/abi_probe.o $(USER_SRC)/user.ld
	$$(USER_LD) -T $(USER_SRC)/user.ld -nostdlib $$(USER_LDFLAGS_$(1)) $$< -o $$@

$(call native_elfs,$(1)): $(OUT_DIR)/$(1)/%.elf: $(OUT_DIR)/$(1)/crt0.o $(OUT_DIR)/$(1)/%.o $(USER_SRC)/user.ld $(JLIBC_OUT)/$(1)/libc.a
	$$(USER_LD) -T $(USER_SRC)/user.ld -nostdlib $$(USER_LDFLAGS_COMMON) $$(USER_LDFLAGS_$(1)) $$(filter %.o,$$^) $(JLIBC_OUT)/$(1)/libc.a -o $$@
endef

$(foreach arch,$(USER_ARCHES),$(eval $(call user_rules,$(arch))))
-include $(foreach arch,$(USER_ARCHES),$(wildcard $(OUT_DIR)/$(arch)/*.d $(OUT_DIR)/$(arch)/shell/*.d))
