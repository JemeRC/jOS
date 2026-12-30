# File: ./Makefile
# ==============================================================================
# jOS Bare-Metal Build System (Unified: UEFI, BIOS x86_64, ARM64 & RISC-V 64)
# ==============================================================================

# ==============================================================================
# DIRECTORY DEFINITIONS
# ==============================================================================
SOURCE_DIR       = src
DEBUG           ?= 0
ifneq ($(DEBUG),0)
ifneq ($(DEBUG),1)
$(error DEBUG must be 0 or 1)
endif
endif
export DEBUG
BUILD_DIR        = build$(if $(filter 1,$(DEBUG)),/debug)
DEBUG_DIR        = debug
# Deliver Ctrl+C to the guest on serial input.
QEMU_SERIAL      = -chardev stdio,id=tty,signal=off -serial chardev:tty
INCLUDE_DIR      = $(SOURCE_DIR)/include

# ==============================================================================
# GLOBAL FILE NAMES (FAT32 8.3 Format - STRICTLY 11 CHARACTERS)
# ==============================================================================
KRNL64_ELF_NAME = 'KRNL64  ELF'

# ==============================================================================
# TOOLCHAINS & COMPILATION FLAGS (LLVM / Clang + LLD)
# ==============================================================================

# --- Host Verification Toolchain ---
HOST_CC                ?= cc
EXEC_TEST_FLAGS         = -std=c11 -Wall -Wextra -Werror \
                          -I$(INCLUDE_DIR) -I$(SOURCE_DIR)/kernel
FP_HOST_ARCH           ?= $(firstword $(subst -, ,$(shell $(HOST_CC) -dumpmachine)))

# --- Bare-Metal UEFI Bootloader Toolchain (x86_64 / AMD64) ---
COMPILER_EFI           = clang
LINKER_EFI             = lld-link
COMPILER_FLAGS_EFI     = --target=x86_64-unknown-windows -ffreestanding -mno-red-zone -fshort-wchar \
                         -mno-stack-arg-probe -Wall \
                         -I$(INCLUDE_DIR) -I$(SOURCE_DIR)/boot/efi
LINKER_FLAGS_EFI       = -subsystem:efi_application -entry:efi_main -nodefaultlib

# --- Bare-Metal UEFI Bootloader Toolchain (AArch64 / ARM64) ---
COMPILER_EFI_AA64       = clang
LINKER_EFI_AA64         = lld-link
COMPILER_FLAGS_EFI_AA64 = --target=aarch64-unknown-windows -ffreestanding -fshort-wchar \
                          -mno-stack-arg-probe -mgeneral-regs-only -mno-implicit-float -Wall \
                          -I$(INCLUDE_DIR) -I$(SOURCE_DIR)/boot/efi
LINKER_FLAGS_EFI_AA64   = -subsystem:efi_application -entry:efi_main -nodefaultlib

# --- BIOS Bootloader Toolchain (x86_64 / AMD64) ---
ASSEMBLER_BIOS         = nasm
ASSEMBLER_FLAGS_BIOS   = -f bin \
                         -D KRNL64_FILE_MACRO="$(KRNL64_ELF_NAME)"

# --- Bare-Metal ARM64 Bootloader Toolchain ---
COMPILER_ARM64            = clang
ASSEMBLER_ARM64           = clang
LINKER_ARM64              = ld.lld
OBJCOPY_ARM64             = llvm-objcopy

COMPILER_FLAGS_ARM64      = --target=aarch64-none-elf -mcpu=cortex-a53 -ffreestanding \
                            -mgeneral-regs-only -mno-implicit-float -mstrict-align \
                            -Wall -I$(INCLUDE_DIR)
ASM_FLAGS_ARM64           = --target=aarch64-none-elf -mcpu=cortex-a53 -Wall -I$(INCLUDE_DIR)
LINKER_FLAGS_ARM64        = -m aarch64elf -T $(SOURCE_DIR)/boot/arm64/linker.ld

# --- RISC-V 64 Integer-Only Kernel/Bootloader ABI ---
# switch.S enables F/D locally for the saved user context.
# LP64, LP64F and LP64D user programs are linked separately.
RV_KERNEL_ABI = -march=rv64imac_zicsr_zifencei -mabi=lp64

# --- Bare-Metal RISC-V 64 Bootloader Toolchain ---
COMPILER_RISCV64            = clang
ASSEMBLER_RISCV64           = clang
LINKER_RISCV64              = ld.lld
OBJCOPY_RISCV64             = llvm-objcopy

COMPILER_FLAGS_RISCV64      = --target=riscv64-none-elf $(RV_KERNEL_ABI) -mcmodel=medany -ffreestanding -Wall -I$(INCLUDE_DIR)
ASM_FLAGS_RISCV64           = --target=riscv64-none-elf $(RV_KERNEL_ABI) -Wall -I$(INCLUDE_DIR)
LINKER_FLAGS_RISCV64        = -m elf64lriscv -T $(SOURCE_DIR)/boot/riscv64/linker.ld

# --- Unified Kernel Toolchain (x86_64 / AMD64 - UEFI & BIOS) ---
COMPILER_KERNEL_X86_64       = clang
LINKER_KERNEL_X86_64         = ld.lld
COMPILER_FLAGS_KERNEL_X86_64 = --target=x86_64-none-elf -g -ffreestanding -mno-red-zone \
                               -mno-mmx -mno-sse -mno-sse2 -mcmodel=kernel -fno-pie \
                               -Wall -I$(INCLUDE_DIR) -I$(SOURCE_DIR)/kernel
LINKER_FLAGS_KERNEL_X86_64   = -m elf_x86_64 -T $(SOURCE_DIR)/kernel/linker_64.ld

# --- Unified Kernel Toolchain (AArch64 / ARM64 - UEFI & Bare-Metal) ---
COMPILER_KERNEL_AA64       = clang
LINKER_KERNEL_AA64         = ld.lld
COMPILER_FLAGS_KERNEL_AA64   = --target=aarch64-none-elf -g -ffreestanding \
                               -mgeneral-regs-only -mno-implicit-float \
                               -Wall -I$(INCLUDE_DIR) -I$(SOURCE_DIR)/kernel
LINKER_FLAGS_KERNEL_AA64   = -m aarch64elf -T $(SOURCE_DIR)/kernel/linker_aa64.ld

# --- Kernel Toolchain (RISC-V 64 - Bare-Metal) ---
COMPILER_KERNEL_RISCV64       = clang
LINKER_KERNEL_RISCV64         = ld.lld
COMPILER_FLAGS_KERNEL_RISCV64 = --target=riscv64-none-elf $(RV_KERNEL_ABI) -mcmodel=medany \
                                -g -ffreestanding -Wall -I$(INCLUDE_DIR) -I$(SOURCE_DIR)/kernel
LINKER_FLAGS_KERNEL_RISCV64   = -m elf64lriscv -T $(SOURCE_DIR)/kernel/linker_riscv64.ld

# ==============================================================================
# DYNAMIC FIRMWARE DETECTION (QEMU UEFI)
# ==============================================================================
# Locates the x86_64 OVMF firmware required for emulation.
OPEN_VIRTUAL_MACHINE_FIRMWARE ?= $(shell find /usr/share/OVMF /usr/share/edk2 /usr/share/ovmf /usr/local/share -iname "OVMF.4m.fd" -o -iname "OVMF.fd" -o -iname "OVMF_CODE.fd" -o -iname "OVMF_CODE_4M.fd" 2>/dev/null | head -n 1)

# Locates the AArch64 (ARM) firmware (AAVMF) required for emulation.
ARM_VIRTUAL_MACHINE_FIRMWARE ?= $(shell find /usr/share/qemu-efi-aarch64 /usr/share/AAVMF /usr/share/edk2 -iname "AAVMF_CODE.fd" -o -iname "QEMU_EFI.fd" 2>/dev/null | head -n 1)

# ==============================================================================
# MAIN USER COMMANDS (PHONY TARGETS)
# ==============================================================================
.PHONY: all efi efi-aa64 bios-64 arm64 riscv64 clean help \
        run run-all run-efi run-efi-aa64 run-bios-64 run-arm64 run-riscv64 \
        debug-efi debug-efi-aa64 debug-bios-64 debug-arm64 debug-riscv64 \
        check check-host check-system check-storage check-foundation check-exec check-abi \
        check-soft-float check-cpu check-math check-hard-float check-fat32 \
        check-efi check-efi-aa64 \
        check-architectures check-shell check-riscv-fp check-fat32-qemu

help:
	@echo "======================================================================"
	@echo "                     jOS Build System Help                            "
	@echo "======================================================================"
	@echo "Build Targets:"
	@echo "  make all                 - Build all bootloader and kernel targets"
	@echo "  make efi                 - Build UEFI x86_64 disk image"
	@echo "  make efi-aa64            - Build UEFI AArch64 (ARM64) disk image"
	@echo "  make bios-64             - Build BIOS x86_64 (64-bit) disk image"
	@echo "  make arm64               - Build Bare-Metal ARM64 disk image"
	@echo "  make riscv64             - Build Bare-Metal RISC-V 64 disk image"
	@echo ""
	@echo "Emulation / Execution Targets (QEMU):"
	@echo "  make run                 - Boot the x86-64 system with its persistent root"
	@echo "  make DEBUG=1 run         - Boot diagnostics in RAM, without the system disk"
	@echo "  make run-all             - Boot all five QEMU targets sequentially"
	@echo "  make run-efi             - Run UEFI x86_64 in QEMU"
	@echo "  make run-efi-aa64        - Run UEFI AArch64 in QEMU"
	@echo "  make run-bios-64         - Run BIOS 64-bit in QEMU"
	@echo "  make run-arm64           - Run Bare-Metal ARM64 in QEMU"
	@echo "  make run-riscv64         - Run Bare-Metal RISC-V 64 in QEMU"
	@echo ""
	@echo "Checking / Testing Targets:"
	@echo "  make check               - Run host checks and release + debug QEMU suites"
	@echo "  make check-host          - Run checks without QEMU"
	@echo "  make check-system        - Test normal boot, persistence and recovery on three architectures"
	@echo "  make check-storage       - Test the block driver, split ring and partitions on the host"
	@echo "  make check-soft-float    - Compare software arithmetic with host hardware"
	@echo "  make check-riscv-fp      - Boot one RV64 image with D, F only and no FPU"
	@echo "  make check-fat32         - Test FAT32 with the host VirtIO model"
	@echo "  make check-fat32-qemu    - Test manual and /home mounts across boots on three architectures"
	@echo "  make check-cpu           - Test CPU decoding and RISC-V ABI compatibility"
	@echo "  make check-math          - Compare jLibC math with host libm"
	@echo "  make check-hard-float    - Exercise native FP registers and rounding state"
	@echo "  make check-foundation    - Test kernel diagnostics, discovery and block I/O on the host"
	@echo "  make check-exec          - Test executable formats and Windows runtime on the host"
	@echo "  make check-abi           - Test both Linux syscall tables on the host"
	@echo "  make check-architectures - Run the host and QEMU suites (same as check)"
	@echo "  make check-shell         - Check the user shell and jShell via QEMU serial (Python 3)"
	@echo ""
	@echo "Debugging Targets (QEMU):"
	@echo "  make debug-efi           - Debug UEFI x86_64 (logs to qemu_debug_efi.log)"
	@echo "  make debug-efi-aa64      - Debug UEFI AArch64 (logs to qemu_debug_efi_aa64.log)"
	@echo "  make debug-bios-64       - Debug BIOS 64-bit (logs to qemu_debug_64.log)"
	@echo "  make debug-arm64         - Debug Bare-Metal ARM64 (logs to qemu_debug_arm64.log)"
	@echo "  make debug-riscv64       - Debug Bare-Metal RISC-V 64 (logs to qemu_debug_riscv64.log)"
	@echo ""
	@echo "Utility Targets:"
	@echo "  make clean               - Remove the build directory ($(BUILD_DIR))"
	@echo "  make help                - Display this help menu"
	@echo "======================================================================"

# ==============================================================================
# VERIFICATION & TESTING TARGETS
# ==============================================================================
check-soft-float:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC) $(EXEC_TEST_FLAGS) -O2 -frounding-math -ffp-contract=off -fno-builtin \
		-idirafter jLibC/include tests/soft_float.c jLibC/src/fenv/soft_float.c \
		-lm -o $(BUILD_DIR)/tests/soft-float
	$(BUILD_DIR)/tests/soft-float
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -fno-builtin -DJOS_HARD_FLOAT=0 \
		-DJOS_TEST_SOFT_ABI=1 -IjLibC/include tests/soft_abi.c jLibC/src/fenv/soft_float.c \
		jLibC/src/fenv/fenv.c -o $(BUILD_DIR)/tests/soft-abi
	$(BUILD_DIR)/tests/soft-abi
	@echo "Software FP environment and compiler helpers passed"

check-cpu:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC) $(EXEC_TEST_FLAGS) -ffunction-sections -Wl,--gc-sections tests/cpu.c \
		$(SOURCE_DIR)/kernel/arch/capabilities.c -o $(BUILD_DIR)/tests/cpu
	$(BUILD_DIR)/tests/cpu
	@echo "CPU capability and RISC-V ABI tests passed"

check-math:
	@$(MAKE) -C jLibC math-bench COMPILER="$(HOST_CC)"

check-hard-float:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC) $(EXEC_TEST_FLAGS) -O2 -fno-builtin -frounding-math -ffp-contract=off \
		-DJOS_HARD_FLOAT=1 -IjLibC/include tests/fp_state.c \
		jLibC/src/fenv/fenv.c jLibC/src/fenv/hard_float.c \
		$(SOURCE_DIR)/kernel/arch/$(FP_HOST_ARCH)/switch.S -o $(BUILD_DIR)/tests/fp-state
	$(BUILD_DIR)/tests/fp-state
	@echo "Hard-float context test passed on $(FP_HOST_ARCH)"

check-fat32:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC) $(EXEC_TEST_FLAGS) tests/fat32.c \
		$(SOURCE_DIR)/kernel/drivers/virtio/queue.c \
		$(SOURCE_DIR)/kernel/drivers/block/block.c \
		$(SOURCE_DIR)/kernel/drivers/block/partition.c \
		$(SOURCE_DIR)/kernel/fs/block_nodes.c \
		$(SOURCE_DIR)/kernel/fs/vfs.c \
		$(SOURCE_DIR)/kernel/fs/tmpfs.c \
		$(SOURCE_DIR)/kernel/fs/fat32.c \
		$(SOURCE_DIR)/kernel/fs/fat32_disk.c \
		$(SOURCE_DIR)/kernel/fs/system.c \
		$(SOURCE_DIR)/kernel/arch/capabilities.c \
		-o $(BUILD_DIR)/tests/fat32
	python3 -B tests/fat32_image.py --check $(BUILD_DIR)/tests/fat32

check-storage:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC) $(EXEC_TEST_FLAGS) tests/storage.c \
		$(SOURCE_DIR)/kernel/drivers/virtio/queue.c \
		$(SOURCE_DIR)/kernel/drivers/block/block.c \
		$(SOURCE_DIR)/kernel/drivers/block/partition.c \
		$(SOURCE_DIR)/kernel/fs/block_nodes.c \
		$(SOURCE_DIR)/kernel/arch/x86_64/virtio_pci.c \
		-o $(BUILD_DIR)/tests/storage
	python3 -B tests/storage_image.py --check $(BUILD_DIR)/tests/storage

check-foundation:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC) $(EXEC_TEST_FLAGS) -DJOS_DEBUG=1 tests/foundation.c \
		$(SOURCE_DIR)/kernel/lib/kprintf.c \
		$(SOURCE_DIR)/kernel/lib/klog.c \
		$(SOURCE_DIR)/kernel/drivers/core/device.c \
		$(SOURCE_DIR)/kernel/drivers/bus/pci.c \
		$(SOURCE_DIR)/kernel/drivers/bus/virt_board.c \
		$(SOURCE_DIR)/kernel/drivers/bus/firmware.c \
		$(SOURCE_DIR)/kernel/drivers/virtio/identify.c \
		$(SOURCE_DIR)/kernel/drivers/block/block.c \
		$(SOURCE_DIR)/kernel/drivers/block/ramdisk.c \
		-o $(BUILD_DIR)/tests/foundation
	$(BUILD_DIR)/tests/foundation

check-exec:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC) $(EXEC_TEST_FLAGS) tests/exec_formats.c \
		$(SOURCE_DIR)/kernel/exec/pe_plan.c -o $(BUILD_DIR)/tests/exec-formats
	$(BUILD_DIR)/tests/exec-formats
	$(HOST_CC) $(EXEC_TEST_FLAGS) tests/winrt.c -o $(BUILD_DIR)/tests/winrt
	$(BUILD_DIR)/tests/winrt

check-abi:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC) $(EXEC_TEST_FLAGS) -DJOS_TEST_LINUX_X64=1 \
		tests/linux_abi.c $(SOURCE_DIR)/kernel/syscall/linux.c -o $(BUILD_DIR)/tests/linux-x64
	$(BUILD_DIR)/tests/linux-x64
	$(HOST_CC) $(EXEC_TEST_FLAGS) -DJOS_TEST_LINUX_X64=0 \
		tests/linux_abi.c $(SOURCE_DIR)/kernel/syscall/linux.c -o $(BUILD_DIR)/tests/linux-generic
	$(BUILD_DIR)/tests/linux-generic

# Serial diagnostics need the debug binaries. System checks always use a
# separate release build and fresh temporary disks, never the developer's root.
check: check-architectures
check-host: check-soft-float check-cpu check-hard-float check-storage check-foundation check-abi check-exec check-fat32
	@$(MAKE) -C jLibC test COMPILER="$(HOST_CC)"

ifeq ($(DEBUG),0)
check-architectures check-shell check-riscv-fp check-fat32-qemu:
	@$(MAKE) DEBUG=1 $@

check-system: bios-64 arm64 riscv64
	python3 -B tests/system_smoke.py $(BUILD_DIR)/disk_bios_64.img x86_64
	python3 -B tests/system_smoke.py $(BUILD_DIR)/disk_arm64.img aarch64
	python3 -B tests/system_smoke.py $(BUILD_DIR)/disk_riscv64.img riscv64
else
check-system:
	@$(MAKE) DEBUG=0 check-system

check-fat32-qemu: check-fat32 bios-64 arm64 riscv64
	python3 -B tests/fat32_smoke.py $(BUILD_DIR)/disk_bios_64.img x86_64
	python3 -B tests/fat32_smoke.py $(BUILD_DIR)/disk_arm64.img aarch64
	python3 -B tests/fat32_smoke.py $(BUILD_DIR)/disk_riscv64.img riscv64

check-architectures: check-host check-system check-fat32-qemu bios-64 arm64 riscv64
	$(BUILD_DIR)/tests/exec-formats $(BUILD_DIR)/user/x86_64/probe.exe $(BUILD_DIR)/user/aarch64/probe.exe
	python3 -B tests/shell_smoke.py $(BUILD_DIR)/disk_bios_64.img
	python3 -B tests/shell_smoke.py $(BUILD_DIR)/disk_arm64.img aarch64
	python3 -B tests/riscv_fp.py $(BUILD_DIR) $(USER_FP)
	python3 -B tests/shell_smoke.py $(BUILD_DIR)/disk_riscv64.img riscv64

check-riscv-fp: check-cpu check-soft-float riscv64
	python3 -B tests/riscv_fp.py $(BUILD_DIR) $(USER_FP)
	@set -e; for mode in hard single soft; do \
		echo "Testing RV64 CPU profile $$mode"; \
		JOS_RV_FP=$$mode python3 -B tests/shell_smoke.py $(BUILD_DIR)/disk_riscv64.img riscv64; \
	done

check-shell: check-storage check-foundation check-exec bios-64
	$(BUILD_DIR)/tests/exec-formats $(BUILD_DIR)/user/x86_64/probe.exe
	python3 -B tests/shell_smoke.py $(BUILD_DIR)/disk_bios_64.img
endif

run: run-bios-64
all: efi efi-aa64 bios-64 arm64 riscv64
# Firmware and direct boot for one architecture share a writable disk.
.NOTPARALLEL: run-all
run-all: run-efi run-efi-aa64 run-bios-64 run-arm64 run-riscv64

# ==============================================================================
# KERNEL BUILD RULES (UNIFIED PER ARCHITECTURE)
# ==============================================================================

# --- Kernel Source Lists ---
KERNEL_COMMON_SRCS = \
	$(SOURCE_DIR)/kernel/drivers/virtio/queue.c \
	$(SOURCE_DIR)/kernel/drivers/virtio/blk.c \
	$(SOURCE_DIR)/kernel/drivers/block/partition.c \
	$(SOURCE_DIR)/kernel/fs/block_nodes.c \
	$(SOURCE_DIR)/kernel/lib/klog.c \
	$(SOURCE_DIR)/kernel/drivers/core/device.c \
	$(SOURCE_DIR)/kernel/drivers/core/init.c \
	$(SOURCE_DIR)/kernel/drivers/bus/firmware.c \
	$(SOURCE_DIR)/kernel/drivers/virtio/identify.c \
	$(SOURCE_DIR)/kernel/drivers/block/block.c \
	$(SOURCE_DIR)/kernel/drivers/block/ramdisk.c \
	$(SOURCE_DIR)/kernel/kernel.c \
	$(SOURCE_DIR)/kernel/drivers/fb.c \
	$(SOURCE_DIR)/kernel/drivers/serial.c \
	$(SOURCE_DIR)/kernel/lib/string.c \
	$(SOURCE_DIR)/kernel/lib/console.c \
	$(SOURCE_DIR)/kernel/lib/kprintf.c \
	$(SOURCE_DIR)/kernel/lib/panic.c \
	$(SOURCE_DIR)/kernel/mm/pmm.c \
	$(SOURCE_DIR)/kernel/mm/vmm.c \
	$(SOURCE_DIR)/kernel/mm/kheap.c \
	$(SOURCE_DIR)/kernel/arch/capabilities.c \
	$(SOURCE_DIR)/kernel/arch/irq.c \
	$(SOURCE_DIR)/kernel/arch/time.c \
	$(SOURCE_DIR)/kernel/sched/task.c \
	$(SOURCE_DIR)/kernel/sync/sync.c \
	$(SOURCE_DIR)/kernel/drivers/input.c \
	$(SOURCE_DIR)/kernel/shell/jShell.c \
	$(SOURCE_DIR)/kernel/fs/system.c \
	$(SOURCE_DIR)/kernel/fs/fat32_disk.c \
	$(SOURCE_DIR)/kernel/fs/fat32.c \
	$(SOURCE_DIR)/kernel/fs/vfs.c \
	$(SOURCE_DIR)/kernel/fs/pipe.c \
	$(SOURCE_DIR)/kernel/fs/tmpfs.c \
	$(SOURCE_DIR)/kernel/fs/devfs.c \
	$(SOURCE_DIR)/kernel/syscall/linux.c \
	$(SOURCE_DIR)/kernel/syscall/syscall.c \
	$(SOURCE_DIR)/kernel/exec/exec.c \
	$(SOURCE_DIR)/kernel/exec/pe_plan.c \
	$(SOURCE_DIR)/kernel/exec/pe64.c \
	$(SOURCE_DIR)/kernel/exec/elf64.c \
	$(SOURCE_DIR)/kernel/exec/embedded_user.S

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
$(KERNEL_OBJS_X86_64) $(KERNEL_OBJS_AA64) $(KERNEL_OBJS_RISCV64): Makefile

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

$(BUILD_DIR)/KRNL64.ELF: $(KERNEL_OBJS_X86_64) $(SOURCE_DIR)/kernel/linker_64.ld
	@$(LINKER_KERNEL_X86_64) $(LINKER_FLAGS_KERNEL_X86_64) -o $@ $(filter %.o,$^)

# --- AArch64 ---
$(BUILD_DIR)/kobj_aa64/%.o: $(SOURCE_DIR)/kernel/%.c
	@mkdir -p $(dir $@)
	@$(COMPILER_KERNEL_AA64) $(COMPILER_FLAGS_KERNEL_AA64) $(KERNEL_CONFIG) -fno-omit-frame-pointer -fno-optimize-sibling-calls -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/kobj_aa64/%.o: $(SOURCE_DIR)/kernel/%.S
	@mkdir -p $(dir $@)
	@$(COMPILER_KERNEL_AA64) $(ASM_FLAGS_KERNEL_AA64) $(KERNEL_ASM_CONFIG) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/KRNL64_AA64.ELF: $(KERNEL_OBJS_AA64) $(SOURCE_DIR)/kernel/linker_aa64.ld
	@$(LINKER_KERNEL_AA64) $(LINKER_FLAGS_KERNEL_AA64) -o $@ $(filter %.o,$^)

# --- RISC-V 64 ---
$(BUILD_DIR)/kobj_riscv64/%.o: $(SOURCE_DIR)/kernel/%.c
	@mkdir -p $(dir $@)
	@$(COMPILER_KERNEL_RISCV64) $(COMPILER_FLAGS_KERNEL_RISCV64) $(KERNEL_CONFIG) -fno-omit-frame-pointer -fno-optimize-sibling-calls -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/kobj_riscv64/%.o: $(SOURCE_DIR)/kernel/%.S
	@mkdir -p $(dir $@)
	@$(COMPILER_KERNEL_RISCV64) $(ASM_FLAGS_KERNEL_RISCV64) $(KERNEL_ASM_CONFIG) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/KRNL64_RISCV64.ELF: $(KERNEL_OBJS_RISCV64) $(SOURCE_DIR)/kernel/linker_riscv64.ld
	@$(LINKER_KERNEL_RISCV64) $(LINKER_FLAGS_KERNEL_RISCV64) -o $@ $(filter %.o,$^)

# ==============================================================================
# PERSISTENT ROOT DISK LAUNCHER
# ==============================================================================
# Keep each target and ABI on its own volume. A normal boot never attaches
# an old scratch, home or FAT test image. With DEBUG=1 use tmpfs only.
run-bios-64 debug-bios-64 run-efi debug-efi: ROOT_ARCH = x86_64
run-arm64 debug-arm64 run-efi-aa64 debug-efi-aa64: ROOT_ARCH = aarch64
run-riscv64 debug-riscv64: ROOT_ARCH = riscv64
ROOT_IMAGE ?= jos-root-$(ROOT_ARCH)-$(USER_FP).img
ifeq ($(DEBUG),0)
run-bios-64 debug-bios-64 run-efi debug-efi: ROOT_DEVICE = virtio-blk-pci,disable-legacy=on
run-arm64 debug-arm64 run-efi-aa64 debug-efi-aa64 run-riscv64 debug-riscv64: ROOT_DEVICE = virtio-blk-device
ROOT_FLAGS = $(if $(filter-out x86_64,$(ROOT_ARCH)),-global virtio-mmio.force-legacy=false)
# Preserve the QEMU command and fall back to RAM recovery on an invalid image.
define start_vm
	@set --; if python3 -B tools/root_image.py "$(ROOT_IMAGE)"; then \
		set -- $(ROOT_FLAGS) -drive "if=none,id=system,file=$(ROOT_IMAGE),format=raw" \
			-device $(ROOT_DEVICE),drive=system; \
	else echo "Root unavailable, starting temporary RAM system" >&2; fi; \
	exec $(QEMU_CMD) "$$@"
endef
else
start_vm = @$(QEMU_CMD)
endif

# ==============================================================================
# UEFI BUILD & RUN RULES (x86_64)
# ==============================================================================
efi: $(BUILD_DIR)/disk_efi.img
	@echo "> jOS UEFI (x86_64) Build Complete!"

$(BUILD_DIR)/efi_main_x64.obj: $(SOURCE_DIR)/boot/efi/efi_main.c
	@mkdir -p $(dir $@)
	@$(COMPILER_EFI) $(COMPILER_FLAGS_EFI) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/BOOTX64.EFI: $(BUILD_DIR)/efi_main_x64.obj
	@$(LINKER_EFI) $(LINKER_FLAGS_EFI) -out:$@ $^

$(BUILD_DIR)/disk_efi.img: $(BUILD_DIR)/BOOTX64.EFI $(BUILD_DIR)/KRNL64.ELF
	@dd if=/dev/zero of=$@ bs=1M count=64 status=none
	@mkfs.fat -F 32 -s 1 $@
	@mmd -i $@ ::/EFI
	@mmd -i $@ ::/EFI/BOOT
	@mcopy -i $@ $(BUILD_DIR)/BOOTX64.EFI ::/EFI/BOOT/BOOTX64.EFI
	@mcopy -i $@ $(BUILD_DIR)/KRNL64.ELF ::/KRNL64.ELF

check-efi:
	@test -f "$(OPEN_VIRTUAL_MACHINE_FIRMWARE)" && test -r "$(OPEN_VIRTUAL_MACHINE_FIRMWARE)" || { echo "Missing firmware. Set OPEN_VIRTUAL_MACHINE_FIRMWARE=/path/to/firmware.fd" >&2; exit 1; }

run-efi: private QEMU_CMD = qemu-system-x86_64 -bios "$(OPEN_VIRTUAL_MACHINE_FIRMWARE)" -net none -drive format=raw,file=$(BUILD_DIR)/disk_efi.img $(QEMU_SERIAL)
run-efi: check-efi efi
	$(start_vm)

debug-efi: private QEMU_CMD = qemu-system-x86_64 -bios "$(OPEN_VIRTUAL_MACHINE_FIRMWARE)" -net none \
		-drive format=raw,file=$(BUILD_DIR)/disk_efi.img \
		-no-reboot -no-shutdown \
		-d int,cpu_reset -D $(DEBUG_DIR)/qemu_debug_efi.log \
		$(QEMU_SERIAL)
debug-efi: check-efi efi
	@mkdir -p $(DEBUG_DIR)
	$(start_vm)

# ==============================================================================
# UEFI BUILD & RUN RULES (AArch64)
# ==============================================================================
efi-aa64: $(BUILD_DIR)/disk_efi_aa64.img
	@echo "> jOS UEFI (AArch64) Build Complete!"

$(BUILD_DIR)/efi_main_aa64.obj: $(SOURCE_DIR)/boot/efi/efi_main.c
	@mkdir -p $(dir $@)
	@$(COMPILER_EFI_AA64) $(COMPILER_FLAGS_EFI_AA64) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/BOOTAA64.EFI: $(BUILD_DIR)/efi_main_aa64.obj
	@$(LINKER_EFI_AA64) $(LINKER_FLAGS_EFI_AA64) -out:$@ $^

$(BUILD_DIR)/disk_efi_aa64.img: $(BUILD_DIR)/BOOTAA64.EFI $(BUILD_DIR)/KRNL64_AA64.ELF
	@dd if=/dev/zero of=$@ bs=1M count=64 status=none
	@mkfs.fat -F 32 -s 1 $@
	@mmd -i $@ ::/EFI
	@mmd -i $@ ::/EFI/BOOT
	@mcopy -i $@ $(BUILD_DIR)/BOOTAA64.EFI ::/EFI/BOOT/BOOTAA64.EFI
	@mcopy -i $@ $(BUILD_DIR)/KRNL64_AA64.ELF ::/KRNL64.ELF

check-efi-aa64:
	@test -f "$(ARM_VIRTUAL_MACHINE_FIRMWARE)" && test -r "$(ARM_VIRTUAL_MACHINE_FIRMWARE)" || { echo "Missing firmware. Set ARM_VIRTUAL_MACHINE_FIRMWARE=/path/to/firmware.fd" >&2; exit 1; }

run-efi-aa64: private QEMU_CMD = qemu-system-aarch64 -M virt,acpi=off -cpu cortex-a57 -m 1024 -bios "$(ARM_VIRTUAL_MACHINE_FIRMWARE)" -device ramfb -display gtk -net none -drive format=raw,file=$(BUILD_DIR)/disk_efi_aa64.img,if=virtio $(QEMU_SERIAL)
run-efi-aa64: check-efi-aa64 efi-aa64
	$(start_vm)

debug-efi-aa64: private QEMU_CMD = qemu-system-aarch64 -M virt,acpi=off -cpu cortex-a57 -m 1024 \
		-bios "$(ARM_VIRTUAL_MACHINE_FIRMWARE)" -device ramfb -display gtk -net none \
		-drive format=raw,file=$(BUILD_DIR)/disk_efi_aa64.img,if=virtio \
		-no-reboot -no-shutdown \
		-d int,cpu_reset -D $(DEBUG_DIR)/qemu_debug_efi_aa64.log \
		$(QEMU_SERIAL)
debug-efi-aa64: check-efi-aa64 efi-aa64
	@mkdir -p $(DEBUG_DIR)
	$(start_vm)

# ==============================================================================
# BARE-METAL ARM64 BUILD & RUN RULES
# ==============================================================================
arm64: $(BUILD_DIR)/disk_arm64.img
	@echo "> jOS Bare-Metal ARM64 Build Complete!"

$(BUILD_DIR)/stage1_aa64.o: $(SOURCE_DIR)/boot/arm64/stage1.s
	@mkdir -p $(dir $@)
	@$(ASSEMBLER_ARM64) $(ASM_FLAGS_ARM64) -c $< -o $@

$(BUILD_DIR)/stage2_aa64.o: $(SOURCE_DIR)/boot/arm64/stage2.c
	@mkdir -p $(dir $@)
	@$(COMPILER_ARM64) $(COMPILER_FLAGS_ARM64) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/stage2_aa64.elf: $(BUILD_DIR)/stage1_aa64.o $(BUILD_DIR)/stage2_aa64.o $(SOURCE_DIR)/boot/arm64/linker.ld
	@$(LINKER_ARM64) $(LINKER_FLAGS_ARM64) $(filter %.o,$^) -o $@

$(BUILD_DIR)/stage2_aa64.bin: $(BUILD_DIR)/stage2_aa64.elf
	@$(OBJCOPY_ARM64) -O binary $< $@

$(BUILD_DIR)/disk_arm64.img: $(BUILD_DIR)/stage2_aa64.bin $(BUILD_DIR)/KRNL64_AA64.ELF
	@dd if=/dev/zero of=$@ bs=1M count=64 status=none
	@mkfs.fat -F 32 -s 1 $@ > /dev/null 2>&1
	@mcopy -i $@ $(BUILD_DIR)/stage2_aa64.bin ::/STAGE2.BIN
	@mcopy -i $@ $(BUILD_DIR)/KRNL64_AA64.ELF ::/KRNL64.ELF

run-arm64: private QEMU_CMD = qemu-system-aarch64 -M virt -cpu cortex-a53 -m 2G \
		-kernel $(BUILD_DIR)/stage2_aa64.elf \
		-device loader,file=$(BUILD_DIR)/disk_arm64.img,addr=0x44000000 \
		-device ramfb \
		$(QEMU_SERIAL)
run-arm64: arm64
	$(start_vm)

debug-arm64: private QEMU_CMD = qemu-system-aarch64 -M virt -cpu cortex-a53 -m 2G \
		-kernel $(BUILD_DIR)/stage2_aa64.elf \
		-device loader,file=$(BUILD_DIR)/disk_arm64.img,addr=0x44000000 \
		-device ramfb \
		-no-reboot -no-shutdown \
		-d int,cpu_reset -D $(DEBUG_DIR)/qemu_debug_arm64.log \
		$(QEMU_SERIAL)
debug-arm64: arm64
	@mkdir -p $(DEBUG_DIR)
	$(start_vm)

# ==============================================================================
# BARE-METAL RISC-V 64 BUILD & RUN RULES
# ==============================================================================
riscv64: $(BUILD_DIR)/disk_riscv64.img
	@echo "> jOS Bare-Metal RISC-V 64 Build Complete!"

$(BUILD_DIR)/stage1_riscv64.o: $(SOURCE_DIR)/boot/riscv64/stage1.s Makefile
	@mkdir -p $(dir $@)
	@$(ASSEMBLER_RISCV64) $(ASM_FLAGS_RISCV64) -c $< -o $@

$(BUILD_DIR)/stage2_riscv64.o: $(SOURCE_DIR)/boot/riscv64/stage2.c Makefile
	@mkdir -p $(dir $@)
	@$(COMPILER_RISCV64) $(COMPILER_FLAGS_RISCV64) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/stage2_riscv64.elf: $(BUILD_DIR)/stage1_riscv64.o $(BUILD_DIR)/stage2_riscv64.o $(SOURCE_DIR)/boot/riscv64/linker.ld
	@$(LINKER_RISCV64) $(LINKER_FLAGS_RISCV64) $(filter %.o,$^) -o $@

$(BUILD_DIR)/stage2_riscv64.bin: $(BUILD_DIR)/stage2_riscv64.elf
	@$(OBJCOPY_RISCV64) -O binary $< $@

$(BUILD_DIR)/disk_riscv64.img: $(BUILD_DIR)/stage2_riscv64.bin $(BUILD_DIR)/KRNL64_RISCV64.ELF
	@dd if=/dev/zero of=$@ bs=1M count=64 status=none
	@mkfs.fat -F 32 -s 1 $@ > /dev/null 2>&1
	@mcopy -i $@ $(BUILD_DIR)/stage2_riscv64.bin ::/STAGE2.BIN
	@mcopy -i $@ $(BUILD_DIR)/KRNL64_RISCV64.ELF ::/KRNL64.ELF

run-riscv64: private QEMU_CMD = qemu-system-riscv64 -M virt -cpu rv64 -m 2G \
		-bios none \
		-kernel $(BUILD_DIR)/stage2_riscv64.elf \
		-device loader,file=$(BUILD_DIR)/disk_riscv64.img,addr=0x84000000 \
		-device ramfb \
		$(QEMU_SERIAL)
run-riscv64: riscv64
	$(start_vm)

debug-riscv64: private QEMU_CMD = qemu-system-riscv64 -M virt -cpu rv64 -m 2G \
		-bios none \
		-kernel $(BUILD_DIR)/stage2_riscv64.elf \
		-device loader,file=$(BUILD_DIR)/disk_riscv64.img,addr=0x84000000 \
		-device ramfb \
		-no-reboot -no-shutdown \
		-d int,cpu_reset -D $(DEBUG_DIR)/qemu_debug_riscv64.log \
		$(QEMU_SERIAL)
debug-riscv64: riscv64
	@mkdir -p $(DEBUG_DIR)
	$(start_vm)

# ==============================================================================
# BIOS 64-BIT BUILD & RUN RULES
# ==============================================================================
bios-64: $(BUILD_DIR)/disk_bios_64.img
	@echo "> jOS BIOS x86_64 Build Complete!"

$(BUILD_DIR)/stage1.bin: $(SOURCE_DIR)/boot/bios/stage1.asm
	@mkdir -p $(dir $@)
	@$(ASSEMBLER_BIOS) $(ASSEMBLER_FLAGS_BIOS) $< -o $@

$(BUILD_DIR)/stage2_64.bin: $(SOURCE_DIR)/boot/bios/stage2.asm
	@mkdir -p $(dir $@)
	@$(ASSEMBLER_BIOS) $(ASSEMBLER_FLAGS_BIOS) $< -o $@

$(BUILD_DIR)/disk_bios_64.img: $(BUILD_DIR)/stage1.bin $(BUILD_DIR)/stage2_64.bin $(BUILD_DIR)/KRNL64.ELF
	@test -s $(BUILD_DIR)/stage2_64.bin && test "$$(wc -c < $(BUILD_DIR)/stage2_64.bin)" -le 32768 || { echo "Invalid stage 2 size (1..32768 bytes)" >&2; exit 1; }
	@dd if=/dev/zero of=$@ bs=1M count=64 status=none
	@mkfs.fat -F 32 -s 1 -R 96 -b 6 $@ > /dev/null 2>&1
	@dd if=$(BUILD_DIR)/stage1.bin of=$@ bs=1 count=3 conv=notrunc status=none
	@dd if=$(BUILD_DIR)/stage1.bin of=$@ bs=1 seek=90 skip=90 count=422 conv=notrunc status=none
	@dd if=$(BUILD_DIR)/stage2_64.bin of=$@ bs=512 seek=8 conv=notrunc status=none
	@mcopy -i $@ $(BUILD_DIR)/KRNL64.ELF ::/KRNL64.ELF

run-bios-64: private QEMU_CMD = qemu-system-x86_64 -drive file=$(BUILD_DIR)/disk_bios_64.img,format=raw,media=disk,if=ide,index=0 $(QEMU_SERIAL)
run-bios-64: bios-64
	$(start_vm)

debug-bios-64: private QEMU_CMD = qemu-system-x86_64 -drive file=$(BUILD_DIR)/disk_bios_64.img,format=raw,media=disk,if=ide,index=0 \
	-no-reboot -no-shutdown \
	-d int,cpu_reset -D $(DEBUG_DIR)/qemu_debug_64.log \
	$(QEMU_SERIAL)
debug-bios-64: bios-64
	@mkdir -p $(DEBUG_DIR)
	$(start_vm)

# ==============================================================================
# UTILITY DIRECTIVES
# ==============================================================================
clean:
	@rm -rf $(BUILD_DIR)
	@echo "> Removed Build Directory"