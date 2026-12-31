# ==============================================================================
# KERNEL BUILD RULES (UNIFIED PER ARCHITECTURE)
# ==============================================================================

# --- Kernel Source Lists ---
KERNEL_COMMON_SRCS = \
	$(SOURCE_DIR)/kernel/arch/capabilities.c \
	$(SOURCE_DIR)/kernel/arch/irq.c \
	$(SOURCE_DIR)/kernel/arch/time.c \
	$(SOURCE_DIR)/kernel/compat/registry.c \
	$(SOURCE_DIR)/kernel/compat/linux/syscalls.c \
	$(SOURCE_DIR)/kernel/compat/windows/pe64.c \
	$(SOURCE_DIR)/kernel/compat/windows/pe_plan.c \
	$(SOURCE_DIR)/kernel/drivers/block/block.c \
	$(SOURCE_DIR)/kernel/drivers/block/partition.c \
	$(SOURCE_DIR)/kernel/drivers/block/ramdisk.c \
	$(SOURCE_DIR)/kernel/drivers/bus/firmware.c \
	$(SOURCE_DIR)/kernel/drivers/core/device.c \
	$(SOURCE_DIR)/kernel/drivers/core/init.c \
	$(SOURCE_DIR)/kernel/drivers/fb.c \
	$(SOURCE_DIR)/kernel/drivers/input.c \
	$(SOURCE_DIR)/kernel/drivers/serial.c \
	$(SOURCE_DIR)/kernel/drivers/virtio/blk.c \
	$(SOURCE_DIR)/kernel/drivers/virtio/identify.c \
	$(SOURCE_DIR)/kernel/drivers/virtio/queue.c \
	$(SOURCE_DIR)/kernel/exec/elf64.c \
	$(SOURCE_DIR)/kernel/exec/embedded_user.S \
	$(SOURCE_DIR)/kernel/exec/exec.c \
	$(SOURCE_DIR)/kernel/fs/block_nodes.c \
	$(SOURCE_DIR)/kernel/fs/devfs.c \
	$(SOURCE_DIR)/kernel/fs/fat32/disk.c \
	$(SOURCE_DIR)/kernel/fs/fat32/nodes.c \
	$(SOURCE_DIR)/kernel/fs/pipe.c \
	$(SOURCE_DIR)/kernel/fs/snapshot.c \
	$(SOURCE_DIR)/kernel/fs/procfs.c \
	$(SOURCE_DIR)/kernel/fs/system.c \
	$(SOURCE_DIR)/kernel/fs/tmpfs.c \
	$(SOURCE_DIR)/kernel/fs/vfs.c \
	$(SOURCE_DIR)/kernel/fs/volume.c \
	$(SOURCE_DIR)/kernel/fs/ext2/disk.c \
	$(SOURCE_DIR)/kernel/fs/ext2/nodes.c \
	$(SOURCE_DIR)/kernel/kernel.c \
	$(SOURCE_DIR)/kernel/lib/console.c \
	$(SOURCE_DIR)/kernel/lib/klog.c \
	$(SOURCE_DIR)/kernel/lib/kprintf.c \
	$(SOURCE_DIR)/kernel/lib/panic.c \
	$(SOURCE_DIR)/kernel/lib/string.c \
	$(SOURCE_DIR)/kernel/mm/kheap.c \
	$(SOURCE_DIR)/kernel/mm/pmm.c \
	$(SOURCE_DIR)/kernel/mm/vmm.c \
	$(SOURCE_DIR)/kernel/sched/task.c \
	$(SOURCE_DIR)/kernel/shell/jShell.c \
	$(SOURCE_DIR)/kernel/sync/sync.c \
	$(SOURCE_DIR)/kernel/syscall/syscall.c

ifeq ($(DEBUG),1)
KERNEL_COMMON_SRCS += $(SOURCE_DIR)/kernel/debug/boot_tests.c
endif

KERNEL_ARCH_SRCS_X86_64 = \
	$(SOURCE_DIR)/kernel/arch/x86_64/virtio_pci.c \
	$(SOURCE_DIR)/kernel/arch/x86_64/pci.c \
	$(SOURCE_DIR)/kernel/drivers/bus/pci.c \
	$(SOURCE_DIR)/kernel/arch/x86_64/gdt.c \
	$(SOURCE_DIR)/kernel/arch/x86_64/idt.c \
	$(SOURCE_DIR)/kernel/arch/x86_64/isr.S \
	$(SOURCE_DIR)/kernel/arch/x86_64/timer_x86_64.c \
	$(SOURCE_DIR)/kernel/arch/x86_64/input_x86_64.c \
	$(SOURCE_DIR)/kernel/arch/x86_64/vmm_x86_64.c \
	$(SOURCE_DIR)/kernel/arch/x86_64/cpu.c \
	$(SOURCE_DIR)/kernel/arch/x86_64/switch.S

KERNEL_ARCH_SRCS_AA64 = \
	$(SOURCE_DIR)/kernel/drivers/bus/virt_board.c \
	$(SOURCE_DIR)/kernel/arch/aarch64/vectors.S \
	$(SOURCE_DIR)/kernel/arch/aarch64/exceptions.c \
	$(SOURCE_DIR)/kernel/arch/aarch64/gicv2.c \
	$(SOURCE_DIR)/kernel/arch/aarch64/timer_aarch64.c \
	$(SOURCE_DIR)/kernel/arch/aarch64/input_aarch64.c \
	$(SOURCE_DIR)/kernel/arch/aarch64/vmm_aarch64.c \
	$(SOURCE_DIR)/kernel/arch/aarch64/cpu.c \
	$(SOURCE_DIR)/kernel/arch/aarch64/switch.S

KERNEL_ARCH_SRCS_RISCV64 = \
	$(SOURCE_DIR)/kernel/drivers/bus/virt_board.c \
	$(SOURCE_DIR)/kernel/arch/riscv64/trap_entry.S \
	$(SOURCE_DIR)/kernel/arch/riscv64/trap.c \
	$(SOURCE_DIR)/kernel/arch/riscv64/timer_riscv64.c \
	$(SOURCE_DIR)/kernel/arch/riscv64/input_riscv64.c \
	$(SOURCE_DIR)/kernel/arch/riscv64/vmm_riscv64.c \
	$(SOURCE_DIR)/kernel/arch/riscv64/cpu.c \
	$(SOURCE_DIR)/kernel/arch/riscv64/switch.S

ASM_FLAGS_KERNEL_X86_64  = --target=x86_64-none-elf -g -I$(INCLUDE_DIR) -I$(SOURCE_DIR)/kernel
ASM_FLAGS_KERNEL_AA64    = --target=aarch64-none-elf -g -I$(INCLUDE_DIR) -I$(SOURCE_DIR)/kernel
ASM_FLAGS_KERNEL_RISCV64 = --target=riscv64-none-elf $(RV_KERNEL_ABI) -mcmodel=medany -g -I$(INCLUDE_DIR) -I$(SOURCE_DIR)/kernel

KERNEL_OBJS_X86_64  = $(patsubst $(SOURCE_DIR)/kernel/%.S,$(BUILD_DIR)/kobj_x86_64/%.o,$(patsubst $(SOURCE_DIR)/kernel/%.c,$(BUILD_DIR)/kobj_x86_64/%.o,$(KERNEL_COMMON_SRCS) $(KERNEL_ARCH_SRCS_X86_64)))
KERNEL_OBJS_AA64    = $(patsubst $(SOURCE_DIR)/kernel/%.S,$(BUILD_DIR)/kobj_aa64/%.o,$(patsubst $(SOURCE_DIR)/kernel/%.c,$(BUILD_DIR)/kobj_aa64/%.o,$(KERNEL_COMMON_SRCS) $(KERNEL_ARCH_SRCS_AA64)))
KERNEL_OBJS_RISCV64 = $(patsubst $(SOURCE_DIR)/kernel/%.S,$(BUILD_DIR)/kobj_riscv64/%.o,$(patsubst $(SOURCE_DIR)/kernel/%.c,$(BUILD_DIR)/kobj_riscv64/%.o,$(KERNEL_COMMON_SRCS) $(KERNEL_ARCH_SRCS_RISCV64)))

KERNEL_CONFIG     := -DJOS_DEBUG=$(DEBUG)
KERNEL_ASM_CONFIG := $(KERNEL_CONFIG) -DJOS_BUILD_DIR=$(BUILD_DIR)
$(KERNEL_OBJS_X86_64) $(KERNEL_OBJS_AA64) $(KERNEL_OBJS_RISCV64): Makefile mk/kernel.mk mk/toolchains.mk

# Keep the incbin inputs in the same graph as the kernel, including under -j.
USER_SRC := user
OUT_DIR  := $(BUILD_DIR)/user
include user/Makefile

USER_FP ?= hard
ifeq ($(filter hard single soft,$(USER_FP)),)
$(error USER_FP must be hard, single, or soft (got '$(USER_FP)'))
endif

# Build independent sets of native ELFs. Each set links its own crt0 and libc.a.
# The primary set stays in $(BUILD_DIR)/user. A lower USER_FP caps the embedded sets.
FP_MAX    = $(if $(filter soft,$(USER_FP)),0,2)
RV_FP_MAX = $(if $(filter single,$(USER_FP)),1,$(FP_MAX))
$(BUILD_DIR)/kobj_x86_64/exec/embedded_user.o: private ASM_FLAGS_KERNEL_X86_64 += -DJOS_FP_MAX=$(FP_MAX)
$(BUILD_DIR)/kobj_aa64/exec/embedded_user.o: private ASM_FLAGS_KERNEL_AA64 += -DJOS_FP_MAX=$(FP_MAX)
$(BUILD_DIR)/kobj_riscv64/exec/embedded_user.o: private ASM_FLAGS_KERNEL_RISCV64 += -DJOS_FP_MAX=$(RV_FP_MAX)

ifneq ($(USER_FP),soft)
.PHONY: soft-x86_64 soft-aarch64 soft-riscv64
soft-x86_64 soft-aarch64 soft-riscv64:
	@$(MAKE) -C user OUT_DIR=$(abspath $(BUILD_DIR)/soft/user) USER_FP=soft user-$(@:soft-%=%)

$(BUILD_DIR)/kobj_x86_64/exec/embedded_user.o: soft-x86_64
$(BUILD_DIR)/kobj_aa64/exec/embedded_user.o: soft-aarch64
$(BUILD_DIR)/kobj_riscv64/exec/embedded_user.o: soft-riscv64
endif
ifeq ($(USER_FP),hard)
.PHONY: single-riscv64
single-riscv64:
	@$(MAKE) -C user OUT_DIR=$(abspath $(BUILD_DIR)/single/user) USER_FP=single user-riscv64

$(BUILD_DIR)/kobj_riscv64/exec/embedded_user.o: single-riscv64
endif

$(BUILD_DIR)/kobj_x86_64/exec/embedded_user.o: $(call user_elfs,x86_64) $(call win_inputs,x86_64)
$(BUILD_DIR)/kobj_aa64/exec/embedded_user.o: $(call user_elfs,aarch64) $(call win_inputs,aarch64)
$(BUILD_DIR)/kobj_riscv64/exec/embedded_user.o: $(call user_elfs,riscv64) $(call win_inputs,riscv64)

-include $(KERNEL_OBJS_X86_64:.o=.d) $(KERNEL_OBJS_AA64:.o=.d) $(KERNEL_OBJS_RISCV64:.o=.d)
-include $(wildcard $(BUILD_DIR)/*.d)

# --- x86_64 ---
$(BUILD_DIR)/kobj_x86_64/%.o: $(SOURCE_DIR)/kernel/%.c
	@mkdir -p $(dir $@)
	@$(COMPILER_KERNEL_X86_64) $(COMPILER_FLAGS_KERNEL_X86_64) $(KERNEL_CONFIG) -fno-omit-frame-pointer -fno-optimize-sibling-calls -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/kobj_x86_64/%.o: $(SOURCE_DIR)/kernel/%.S
	@mkdir -p $(dir $@)
	@$(COMPILER_KERNEL_X86_64) $(ASM_FLAGS_KERNEL_X86_64) $(KERNEL_ASM_CONFIG) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/KRNL64.ELF: $(KERNEL_OBJS_X86_64) $(SOURCE_DIR)/kernel/arch/x86_64/kernel.ld
	@$(LINKER_KERNEL_X86_64) $(LINKER_FLAGS_KERNEL_X86_64) -o $@ $(filter %.o,$^)

# --- AArch64 ---
$(BUILD_DIR)/kobj_aa64/%.o: $(SOURCE_DIR)/kernel/%.c
	@mkdir -p $(dir $@)
	@$(COMPILER_KERNEL_AA64) $(COMPILER_FLAGS_KERNEL_AA64) $(KERNEL_CONFIG) -fno-omit-frame-pointer -fno-optimize-sibling-calls -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/kobj_aa64/%.o: $(SOURCE_DIR)/kernel/%.S
	@mkdir -p $(dir $@)
	@$(COMPILER_KERNEL_AA64) $(ASM_FLAGS_KERNEL_AA64) $(KERNEL_ASM_CONFIG) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/KRNL64_AA64.ELF: $(KERNEL_OBJS_AA64) $(SOURCE_DIR)/kernel/arch/aarch64/kernel.ld
	@$(LINKER_KERNEL_AA64) $(LINKER_FLAGS_KERNEL_AA64) -o $@ $(filter %.o,$^)

# --- RISC-V 64 ---
$(BUILD_DIR)/kobj_riscv64/%.o: $(SOURCE_DIR)/kernel/%.c
	@mkdir -p $(dir $@)
	@$(COMPILER_KERNEL_RISCV64) $(COMPILER_FLAGS_KERNEL_RISCV64) $(KERNEL_CONFIG) -fno-omit-frame-pointer -fno-optimize-sibling-calls -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/kobj_riscv64/%.o: $(SOURCE_DIR)/kernel/%.S
	@mkdir -p $(dir $@)
	@$(COMPILER_KERNEL_RISCV64) $(ASM_FLAGS_KERNEL_RISCV64) $(KERNEL_ASM_CONFIG) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/KRNL64_RISCV64.ELF: $(KERNEL_OBJS_RISCV64) $(SOURCE_DIR)/kernel/arch/riscv64/kernel.ld
	@$(LINKER_KERNEL_RISCV64) $(LINKER_FLAGS_KERNEL_RISCV64) -o $@ $(filter %.o,$^)
