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
COMPILER_FLAGS_EFI     = --target=x86_64-unknown-windows -ffreestanding -O2 -fno-builtin -mno-red-zone -fshort-wchar \
                         -mno-stack-arg-probe -Wall \
                         -I$(INCLUDE_DIR) -I$(SOURCE_DIR)/boot/efi
LINKER_FLAGS_EFI       = -subsystem:efi_application -entry:efi_main -nodefaultlib

# --- Bare-Metal UEFI Bootloader Toolchain (AArch64 / ARM64) ---
COMPILER_EFI_AA64       = clang
LINKER_EFI_AA64         = lld-link
COMPILER_FLAGS_EFI_AA64 = --target=aarch64-unknown-windows -mstrict-align -ffreestanding -O2 -fno-builtin -fshort-wchar \
                          -mno-stack-arg-probe -mgeneral-regs-only -mno-implicit-float -Wall \
                          -I$(INCLUDE_DIR) -I$(SOURCE_DIR)/boot/efi
LINKER_FLAGS_EFI_AA64   = -subsystem:efi_application -entry:efi_main -nodefaultlib

# --- BIOS Bootloader Toolchain (x86_64 / AMD64) ---
ASSEMBLER_BIOS         = nasm
COMPILER_BIOS          = clang
LINKER_BIOS            = ld.lld
COMPILER_FLAGS_BIOS    = --target=i386-unknown-none-elf -ffreestanding -fno-builtin -O2 \
                         -fno-stack-protector -fno-pic -mno-sse -mno-mmx \
                         -Wall -Wextra -Werror -I$(INCLUDE_DIR)

# --- Bare-Metal ARM64 Bootloader Toolchain ---
COMPILER_ARM64            = clang
ASSEMBLER_ARM64           = clang
LINKER_ARM64              = ld.lld
OBJCOPY_ARM64             = llvm-objcopy

COMPILER_FLAGS_ARM64      = --target=aarch64-none-elf -mcpu=cortex-a53 -ffreestanding -O2 -fno-builtin \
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

COMPILER_FLAGS_RISCV64      = --target=riscv64-none-elf $(RV_KERNEL_ABI) -mcmodel=medany -ffreestanding -O2 -fno-builtin -Wall -I$(INCLUDE_DIR)
ASM_FLAGS_RISCV64           = --target=riscv64-none-elf $(RV_KERNEL_ABI) -Wall -I$(INCLUDE_DIR)
LINKER_FLAGS_RISCV64        = -m elf64lriscv -T $(SOURCE_DIR)/boot/riscv64/linker.ld

# --- Unified Kernel Toolchain (x86_64 / AMD64 - UEFI & BIOS) ---
COMPILER_KERNEL_X86_64       = clang
LINKER_KERNEL_X86_64         = ld.lld
COMPILER_FLAGS_KERNEL_X86_64 = --target=x86_64-none-elf -g -ffreestanding -mno-red-zone \
                               -mno-mmx -mno-sse -mno-sse2 -mcmodel=kernel -fno-pie \
                               -Wall -I$(INCLUDE_DIR) -I$(SOURCE_DIR)/kernel
LINKER_FLAGS_KERNEL_X86_64   = -m elf_x86_64 -T $(SOURCE_DIR)/kernel/arch/x86_64/kernel.ld

# --- Unified Kernel Toolchain (AArch64 / ARM64 - UEFI & Bare-Metal) ---
COMPILER_KERNEL_AA64       = clang
LINKER_KERNEL_AA64         = ld.lld
COMPILER_FLAGS_KERNEL_AA64   = --target=aarch64-none-elf -g -ffreestanding \
                               -mgeneral-regs-only -mno-implicit-float \
                               -Wall -I$(INCLUDE_DIR) -I$(SOURCE_DIR)/kernel
LINKER_FLAGS_KERNEL_AA64   = -m aarch64elf -T $(SOURCE_DIR)/kernel/arch/aarch64/kernel.ld

# --- Kernel Toolchain (RISC-V 64 - Bare-Metal) ---
COMPILER_KERNEL_RISCV64       = clang
LINKER_KERNEL_RISCV64         = ld.lld
COMPILER_FLAGS_KERNEL_RISCV64 = --target=riscv64-none-elf $(RV_KERNEL_ABI) -mcmodel=medany \
                                -g -ffreestanding -Wall -I$(INCLUDE_DIR) -I$(SOURCE_DIR)/kernel
LINKER_FLAGS_KERNEL_RISCV64   = -m elf64lriscv -T $(SOURCE_DIR)/kernel/arch/riscv64/kernel.ld

# ==============================================================================
# DYNAMIC FIRMWARE DETECTION (QEMU UEFI)
# ==============================================================================
# Locates the x86_64 OVMF firmware required for emulation.
OPEN_VIRTUAL_MACHINE_FIRMWARE ?= $(shell find /usr/share/OVMF /usr/share/edk2 /usr/share/ovmf /usr/local/share -iname "OVMF.4m.fd" -o -iname "OVMF.fd" -o -iname "OVMF_CODE.fd" -o -iname "OVMF_CODE_4M.fd" 2>/dev/null | head -n 1)

# Locates the AArch64 (ARM) firmware (AAVMF) required for emulation.
ARM_VIRTUAL_MACHINE_FIRMWARE ?= $(shell find /usr/share/qemu-efi-aarch64 /usr/share/AAVMF /usr/share/edk2 -iname "AAVMF_CODE.fd" -o -iname "QEMU_EFI.fd" 2>/dev/null | head -n 1)
