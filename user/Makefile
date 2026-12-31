# File: ./user/Makefile
# Included by the kernel build, also usable via make -C user.
ifeq ($(origin USER_SRC),undefined)
USER_SRC := .
OUT_DIR  := ../build/$(if $(filter 1,$(DEBUG)),debug/)user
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
                         $(JLIBC_DIR)/src/*/*.S \
                         $(JLIBC_DIR)/src/*/*.inc \
                         $(JLIBC_DIR)/src/*/*.c) \
              $(USER_SRC)/arch.mk \
              $(USER_SRC)/jos_user.h \
              $(USER_SRC)/../src/include/syscall_abi.h \
              $(USER_SRC)/../src/include/bootinfo.h

USER_JLIBC_FLAGS    := -ffunction-sections -fdata-sections
USER_LDFLAGS_COMMON := --gc-sections

PROGS := init echo ls cat sleep sh
ifeq ($(DEBUG),1)
PROGS += hello
endif
SH_MODULES := editor parser builtins pipeline

USER_ARCHES := x86_64 aarch64 riscv64
USER_LDFLAGS_riscv64 = --no-relax
user_elfs = $(if $(filter 1,$(DEBUG)),$(OUT_DIR)/$(1)/abi_probe.elf) $(call native_elfs,$(1))
native_elfs = $(addprefix $(OUT_DIR)/$(1)/,$(addsuffix .elf,$(PROGS)))

.PHONY: user-programs
user-programs: $(foreach arch,$(USER_ARCHES),$(call user_elfs,$(arch)))

define user_rules
.PHONY: user-$(1)
user-$(1): $(call user_elfs,$(1))

$(JLIBC_OUT)/$(1)/libc.a: $(JLIBC_DEPS) $(JLIBC_OUT)/$(1)/$(FP_STAMP)
	@$$(MAKE) -C $(JLIBC_DIR) BUILD_DIR=$(JLIBC_OUT) USER_FP=$(USER_FP) $(1)

$(OUT_DIR)/$(1)/crt0.o: $(USER_SRC)/crt0.S $(USER_SRC)/arch.mk $(OUT_DIR)/$(1)/$(FP_STAMP)
	@mkdir -p $$(dir $$@)
	$$(USER_CC) $$(USER_CFLAGS_$(1)) -MMD -MP -c $$< -o $$@

$(OUT_DIR)/$(1)/%.o: $(USER_SRC)/%.c $(USER_SRC)/arch.mk $(OUT_DIR)/$(1)/$(FP_STAMP)
	@mkdir -p $$(dir $$@)
	$$(USER_CC) $$(USER_CFLAGS_$(1)) $$(USER_JLIBC_FLAGS) -MMD -MP -c $$< -o $$@

$(OUT_DIR)/$(1)/hello.elf: $(OUT_DIR)/$(1)/alpha_v.o $(OUT_DIR)/$(1)/hard_float.o

$(OUT_DIR)/$(1)/sh.elf: $(addprefix $(OUT_DIR)/$(1)/shell/,$(addsuffix .o,$(SH_MODULES)))

$(OUT_DIR)/$(1)/abi_probe.o: $(USER_SRC)/abi_probe.S $(USER_SRC)/arch.mk $(OUT_DIR)/$(1)/$(FP_STAMP)
	@mkdir -p $$(dir $$@)
	$$(USER_CC) $$(USER_CFLAGS_$(1)) -c $$< -o $$@

$(OUT_DIR)/$(1)/abi_probe.elf: $(OUT_DIR)/$(1)/abi_probe.o $(USER_SRC)/user.ld
	$$(USER_LD) -T $(USER_SRC)/user.ld -nostdlib $$(USER_LDFLAGS_$(1)) $$< -o $$@

$(call native_elfs,$(1)): $(OUT_DIR)/$(1)/%.elf: $(OUT_DIR)/$(1)/crt0.o $(OUT_DIR)/$(1)/%.o $(USER_SRC)/user.ld $(JLIBC_OUT)/$(1)/libc.a
	$$(USER_LD) -T $(USER_SRC)/user.ld -nostdlib $$(USER_LDFLAGS_COMMON) $$(USER_LDFLAGS_$(1)) $$(filter %.o,$$^) $(JLIBC_OUT)/$(1)/libc.a -o $$@
endef

$(foreach arch,$(USER_ARCHES),$(eval $(call user_rules,$(arch))))
-include $(foreach arch,$(USER_ARCHES),$(wildcard $(OUT_DIR)/$(arch)/*.d $(OUT_DIR)/$(arch)/shell/*.d))

# Build the Windows probe from C with a generated import library. No SDK,
# Microsoft DLLs or Windows CRT are needed. RV64 uses x64 for rejection tests.
WIN_CC ?= clang
WIN_LD ?= lld-link
win_target_x86_64 = x86_64-unknown-windows-msvc
win_target_aarch64 = aarch64-unknown-windows-msvc
win_machine_x86_64 = x64
win_machine_aarch64 = arm64
win_flags_x86_64 = -mno-sse -mno-mmx
win_flags_aarch64 = -mgeneral-regs-only -ffixed-x18
win_inputs = $(if $(filter 1,$(DEBUG)),$(OUT_DIR)/$(if $(filter riscv64,$(1)),x86_64,$(1))/probe.exe) \
             $(if $(filter-out riscv64,$(1)),$(OUT_DIR)/$(1)/winrt.elf)

# One Windows runtime is shared by all profiles, including CPUs without FP.
$(OUT_DIR)/aarch64/windows/runtime.o $(OUT_DIR)/x86_64/windows/runtime.o: $(USER_SRC)/Makefile
$(OUT_DIR)/aarch64/windows/runtime.o: USER_CFLAGS_aarch64 += $(win_flags_aarch64)
$(OUT_DIR)/x86_64/windows/runtime.o: USER_CFLAGS_x86_64 += $(win_flags_x86_64)

define win_rules
$(OUT_DIR)/$(1)/kernel32.lib: $(USER_SRC)/windows/kernel32.def
	@mkdir -p $$(dir $$@)
	$$(WIN_LD) /lib /machine:$$(win_machine_$(1)) /def:$$< /out:$$@

$(OUT_DIR)/$(1)/probe.obj: $(USER_SRC)/windows/probe.c
	@mkdir -p $$(dir $$@)
	$$(WIN_CC) --target=$$(win_target_$(1)) $$(win_flags_$(1)) -O2 -ffreestanding -fno-stack-protector -c $$< -o $$@

$(OUT_DIR)/$(1)/probe.exe: $(OUT_DIR)/$(1)/probe.obj $(OUT_DIR)/$(1)/kernel32.lib
	$$(WIN_LD) /entry:start /nodefaultlib /subsystem:console /machine:$$(win_machine_$(1)) /timestamp:0 /out:$$@ $$^

$(OUT_DIR)/$(1)/windows/start.o: $(USER_SRC)/windows/start.S $(USER_SRC)/arch.mk $(OUT_DIR)/$(1)/$(FP_STAMP)
	@mkdir -p $$(dir $$@)
	$$(USER_CC) $$(USER_CFLAGS_$(1)) -c $$< -o $$@

$(OUT_DIR)/$(1)/winrt.elf: $(OUT_DIR)/$(1)/windows/start.o $(OUT_DIR)/$(1)/windows/runtime.o $(USER_SRC)/windows/runtime.ld
	$$(USER_LD) -T $(USER_SRC)/windows/runtime.ld -nostdlib $$(filter %.o,$$^) -o $$@
endef
$(foreach arch,x86_64 aarch64,$(eval $(call win_rules,$(arch))))
user-programs: $(foreach arch,x86_64 aarch64,$(call win_inputs,$(arch)))
-include $(foreach arch,x86_64 aarch64,$(wildcard $(OUT_DIR)/$(arch)/windows/*.d))
