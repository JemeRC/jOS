# File: ./Makefile
# ==============================================================================
# jOS Bare-Metal Build System (Unified: UEFI, BIOS, ARM64 & RISC-V 64)
# ==============================================================================

# ==============================================================================
# DIRECTORY DEFINITIONS
# ==============================================================================
SOURCE_DIR       = src
BUILD_DIR        = build
DEBUG_DIR        = debug
INCLUDE_DIR      = $(SOURCE_DIR)/include

# ==============================================================================
# GLOBAL FILE NAMES (FAT32 8.3 Format - STRICTLY 11 CHARACTERS)
# ==============================================================================
KRNL32_ELF_NAME = 'KRNL32  ELF'
KRNL64_ELF_NAME = 'KRNL64  ELF'

# ==============================================================================
# TOOLCHAINS & COMPILATION FLAGS (LLVM / Clang + LLD)
# ==============================================================================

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

# --- BIOS Bootloader Toolchain (x86_64 / AMD64 and i386) ---
ASSEMBLER_BIOS         = nasm
ASSEMBLER_FLAGS_BIOS   = -f bin \
                         -D KRNL32_FILE_MACRO="$(KRNL32_ELF_NAME)" \
                         -D KRNL64_FILE_MACRO="$(KRNL64_ELF_NAME)"

# --- Bare-Metal ARM64 Toolchain ---
COMPILER_ARM64            = clang
ASSEMBLER_ARM64           = clang
LINKER_ARM64              = ld.lld
OBJCOPY_ARM64             = llvm-objcopy

COMPILER_FLAGS_ARM64      = --target=aarch64-none-elf -mcpu=cortex-a53 -ffreestanding -Wall -I$(INCLUDE_DIR)
ASM_FLAGS_ARM64           = --target=aarch64-none-elf -mcpu=cortex-a53 -Wall -I$(INCLUDE_DIR)
LINKER_FLAGS_ARM64        = -m aarch64elf -T $(SOURCE_DIR)/boot/arm64/linker.ld
KERNEL_LINKER_FLAGS_ARM64 = -m aarch64elf -T $(SOURCE_DIR)/kernel/linker_aa64.ld

# --- Bare-Metal RISC-V 64 Toolchain ---
COMPILER_RISCV64            = clang
ASSEMBLER_RISCV64           = clang
LINKER_RISCV64              = ld.lld
OBJCOPY_RISCV64             = llvm-objcopy

COMPILER_FLAGS_RISCV64      = --target=riscv64-none-elf -march=rv64gc_zihintpause -mabi=lp64d -mcmodel=medany -ffreestanding -Wall -I$(INCLUDE_DIR)
ASM_FLAGS_RISCV64           = --target=riscv64-none-elf -march=rv64gc -mabi=lp64d -Wall -I$(INCLUDE_DIR)
LINKER_FLAGS_RISCV64        = -m elf64lriscv -T $(SOURCE_DIR)/boot/riscv64/linker.ld
KERNEL_LINKER_FLAGS_RISCV64 = -m elf64lriscv -T $(SOURCE_DIR)/kernel/linker_riscv64.ld

# --- UEFI Kernel Toolchain (x86_64 / AMD64) ---
COMPILER_EFI_KERNEL       = clang
LINKER_EFI_KERNEL         = ld.lld
COMPILER_FLAGS_EFI_KERNEL = --target=x86_64-none-elf -g -ffreestanding -mno-red-zone -mno-mmx -mno-sse -mno-sse2 \
                            -Wall -I$(INCLUDE_DIR)
LINKER_FLAGS_EFI_KERNEL   = -m elf_x86_64 -T $(SOURCE_DIR)/kernel/linker_64.ld

# --- UEFI Kernel Toolchain (AArch64 / ARM64) ---
COMPILER_EFI_KERNEL_AA64       = clang
LINKER_EFI_KERNEL_AA64         = ld.lld
COMPILER_FLAGS_EFI_KERNEL_AA64 = --target=aarch64-none-elf -g -ffreestanding -mgeneral-regs-only -mno-implicit-float \
                                 -Wall -I$(INCLUDE_DIR)
LINKER_FLAGS_EFI_KERNEL_AA64   = -m aarch64elf -T $(SOURCE_DIR)/kernel/linker_aa64.ld

# --- BIOS Kernel Toolchains (i386) ---
COMPILER_BIOS_32       = clang
LINKER_BIOS_32         = ld.lld
COMPILER_FLAGS_BIOS_32 = --target=i686-none-elf -g -ffreestanding -Wall -I$(INCLUDE_DIR)
LINKER_FLAGS_BIOS_32   = -m elf_i386 -T $(SOURCE_DIR)/kernel/linker_32.ld

# --- BIOS Kernel Toolchains (x86_64 / AMD64) ---
COMPILER_BIOS_64       = clang
LINKER_BIOS_64         = ld.lld
COMPILER_FLAGS_BIOS_64 = --target=x86_64-none-elf -g -ffreestanding -mno-red-zone -fno-pie -Wall -I$(INCLUDE_DIR)
LINKER_FLAGS_BIOS_64   = -m elf_x86_64 -T $(SOURCE_DIR)/kernel/linker_64.ld

# ==============================================================================
# DYNAMIC FIRMWARE DETECTION (QEMU UEFI)
# ==============================================================================
# Locates the x86_64 OVMF firmware required for emulation.
OPEN_VIRTUAL_MACHINE_FIRMWARE ?= $(shell find /usr/share/edk2 /usr/share/ovmf /usr/local/share -iname "OVMF.4m.fd" -o -iname "OVMF.fd" -o -iname "OVMF_CODE.fd" 2>/dev/null | head -n 1)

# Locates the AArch64 (ARM) firmware (AAVMF) required for emulation.
ARM_VIRTUAL_MACHINE_FIRMWARE ?= $(shell find /usr/share/AAVMF /usr/share/edk2 -iname "AAVMF_CODE.fd" -o -iname "QEMU_EFI.fd" 2>/dev/null | head -n 1)

# ==============================================================================
# MAIN USER COMMANDS (PHONY TARGETS)
# ==============================================================================
.PHONY: all efi efi-aa64 bios-32 bios-64 arm64 riscv64 clean help \
        run-efi run-efi-aa64 run-bios-32 run-bios-64 run-arm64 run-riscv64 \
        debug-efi debug-efi-aa64 debug-bios-32 debug-bios-64 debug-arm64 debug-riscv64 BUILD_DIR_Setup

help:
	@echo "======================================================================"
	@echo "                     jOS Build System Help                            "
	@echo "======================================================================"
	@echo "Build Targets:"
	@echo "  make all          - Build all bootloader and kernel targets"
	@echo "  make efi          - Build UEFI x86_64 disk image"
	@echo "  make efi-aa64     - Build UEFI AArch64 (ARM64) disk image"
	@echo "  make bios-32      - Build BIOS i386 (32-bit) disk image"
	@echo "  make bios-64      - Build BIOS x86_64 (64-bit) disk image"
	@echo "  make arm64        - Build Bare-Metal ARM64 disk image"
	@echo "  make riscv64      - Build Bare-Metal RISC-V 64 disk image"
	@echo ""
	@echo "Emulation / Execution Targets (QEMU):"
	@echo "  make run-efi      - Run UEFI x86_64 in QEMU"
	@echo "  make run-efi-aa64 - Run UEFI AArch64 in QEMU"
	@echo "  make run-bios-32  - Run BIOS 32-bit in QEMU"
	@echo "  make run-bios-64  - Run BIOS 64-bit in QEMU"
	@echo "  make run-arm64    - Run Bare-Metal ARM64 in QEMU"
	@echo "  make run-riscv64  - Run Bare-Metal RISC-V 64 in QEMU"
	@echo ""
	@echo "Debugging Targets (QEMU):"
	@echo "  make debug-efi      - Debug UEFI x86_64 (logs to qemu_debug_efi.log)"
	@echo "  make debug-efi-aa64 - Debug UEFI AArch64 (logs to qemu_debug_efi_aa64.log)"
	@echo "  make debug-bios-32  - Debug BIOS 32-bit (logs to qemu_debug_32.log)"
	@echo "  make debug-bios-64  - Debug BIOS 64-bit (logs to qemu_debug_64.log)"
	@echo "  make debug-arm64    - Debug Bare-Metal ARM64 (logs to qemu_debug_arm64.log)"
	@echo "  make debug-riscv64  - Debug Bare-Metal RISC-V 64 (logs to qemu_debug_riscv64.log)"
	@echo ""
	@echo "Utility Targets:"
	@echo "  make clean        - Remove the build directory ($(BUILD_DIR))"
	@echo "  make help         - Display this help menu"
	@echo "======================================================================"

all: efi efi-aa64 bios-32 bios-64 arm64 riscv64

# ==============================================================================
# UEFI BUILD & RUN RULES (x86_64)
# ==============================================================================
efi: BUILD_DIR_Setup $(BUILD_DIR)/disk_efi.img
	@echo "> jOS UEFI (x86_64) Build Complete!"

$(BUILD_DIR)/efi_main_x64.obj: $(SOURCE_DIR)/boot/efi/efi_main.c
	@mkdir -p $(dir $@)
	@$(COMPILER_EFI) $(COMPILER_FLAGS_EFI) -c $< -o $@

$(BUILD_DIR)/BOOTX64.EFI: $(BUILD_DIR)/efi_main_x64.obj
	@$(LINKER_EFI) $(LINKER_FLAGS_EFI) -out:$@ $^

$(BUILD_DIR)/kernel_efi.o: $(SOURCE_DIR)/kernel/kernel.c
	@mkdir -p $(dir $@)
	@$(COMPILER_EFI_KERNEL) $(COMPILER_FLAGS_EFI_KERNEL) -c $< -o $@

$(BUILD_DIR)/KRNL64.ELF: $(BUILD_DIR)/kernel_efi.o
	@$(LINKER_EFI_KERNEL) $(LINKER_FLAGS_EFI_KERNEL) -o $@ $^

$(BUILD_DIR)/disk_efi.img: $(BUILD_DIR)/BOOTX64.EFI $(BUILD_DIR)/KRNL64.ELF
	@dd if=/dev/zero of=$@ bs=1M count=64 status=none
	@mkfs.fat -F 32 -s 1 $@
	@mmd -i $@ ::/EFI
	@mmd -i $@ ::/EFI/BOOT
	@mcopy -i $@ $(BUILD_DIR)/BOOTX64.EFI ::/EFI/BOOT/BOOTX64.EFI
	@mcopy -i $@ $(BUILD_DIR)/KRNL64.ELF ::/KRNL64.ELF

run-efi: efi
	@qemu-system-x86_64 -bios $(OPEN_VIRTUAL_MACHINE_FIRMWARE) -net none -drive format=raw,file=$(BUILD_DIR)/disk_efi.img -serial stdio

debug-efi: efi
	@mkdir -p $(DEBUG_DIR)
	@qemu-system-x86_64 -bios $(OPEN_VIRTUAL_MACHINE_FIRMWARE) -net none \
		-drive format=raw,file=$(BUILD_DIR)/disk_efi.img \
		-no-reboot -no-shutdown \
		-d int,cpu_reset -D $(DEBUG_DIR)/qemu_debug_efi.log \
		-serial stdio

# ==============================================================================
# UEFI BUILD & RUN RULES (AArch64)
# ==============================================================================
efi-aa64: BUILD_DIR_Setup $(BUILD_DIR)/disk_efi_aa64.img
	@echo "> jOS UEFI (AArch64) Build Complete!"

$(BUILD_DIR)/efi_main_aa64.obj: $(SOURCE_DIR)/boot/efi/efi_main.c
	@mkdir -p $(dir $@)
	@$(COMPILER_EFI_AA64) $(COMPILER_FLAGS_EFI_AA64) -c $< -o $@

$(BUILD_DIR)/BOOTAA64.EFI: $(BUILD_DIR)/efi_main_aa64.obj
	@$(LINKER_EFI_AA64) $(LINKER_FLAGS_EFI_AA64) -out:$@ $^

$(BUILD_DIR)/kernel_efi_aa64.o: $(SOURCE_DIR)/kernel/kernel.c
	@mkdir -p $(dir $@)
	@$(COMPILER_EFI_KERNEL_AA64) $(COMPILER_FLAGS_EFI_KERNEL_AA64) -c $< -o $@

$(BUILD_DIR)/KRNL64_AA64.ELF: $(BUILD_DIR)/kernel_efi_aa64.o
	@$(LINKER_EFI_KERNEL_AA64) $(LINKER_FLAGS_EFI_KERNEL_AA64) -o $@ $^

$(BUILD_DIR)/disk_efi_aa64.img: $(BUILD_DIR)/BOOTAA64.EFI $(BUILD_DIR)/KRNL64_AA64.ELF
	@dd if=/dev/zero of=$@ bs=1M count=64 status=none
	@mkfs.fat -F 32 -s 1 $@
	@mmd -i $@ ::/EFI
	@mmd -i $@ ::/EFI/BOOT
	@mcopy -i $@ $(BUILD_DIR)/BOOTAA64.EFI ::/EFI/BOOT/BOOTAA64.EFI
	@mcopy -i $@ $(BUILD_DIR)/KRNL64_AA64.ELF ::/KRNL64.ELF

run-efi-aa64: efi-aa64
	@qemu-system-aarch64 -M virt -cpu cortex-a57 -m 1024 -bios $(ARM_VIRTUAL_MACHINE_FIRMWARE) -device ramfb -display gtk -net none -drive format=raw,file=$(BUILD_DIR)/disk_efi_aa64.img,if=virtio -serial stdio

debug-efi-aa64: efi-aa64
	@mkdir -p $(DEBUG_DIR)
	@qemu-system-aarch64 -M virt -cpu cortex-a57 -m 1024 \
		-bios $(ARM_VIRTUAL_MACHINE_FIRMWARE) -device ramfb -display gtk -net none \
		-drive format=raw,file=$(BUILD_DIR)/disk_efi_aa64.img,if=virtio \
		-no-reboot -no-shutdown \
		-d int,cpu_reset -D $(DEBUG_DIR)/qemu_debug_efi_aa64.log \
		-serial stdio

# ==============================================================================
# BARE-METAL ARM64 BUILD & RUN RULES
# ==============================================================================
arm64: BUILD_DIR_Setup $(BUILD_DIR)/disk_arm64.img
	@echo "> jOS Bare-Metal ARM64 Build Complete!"

$(BUILD_DIR)/stage1_aa64.o: $(SOURCE_DIR)/boot/arm64/stage1.s
	@mkdir -p $(dir $@)
	@$(ASSEMBLER_ARM64) $(ASM_FLAGS_ARM64) -c $< -o $@

$(BUILD_DIR)/stage2_aa64.o: $(SOURCE_DIR)/boot/arm64/stage2.c $(SOURCE_DIR)/boot/fat32.h
	@mkdir -p $(dir $@)
	@$(COMPILER_ARM64) $(COMPILER_FLAGS_ARM64) -c $< -o $@

$(BUILD_DIR)/stage2_aa64.elf: $(BUILD_DIR)/stage1_aa64.o $(BUILD_DIR)/stage2_aa64.o
	@$(LINKER_ARM64) $(LINKER_FLAGS_ARM64) $^ -o $@

$(BUILD_DIR)/stage2_aa64.bin: $(BUILD_DIR)/stage2_aa64.elf
	@$(OBJCOPY_ARM64) -O binary $< $@

$(BUILD_DIR)/kernel_arm64.o: $(SOURCE_DIR)/kernel/kernel.c
	@mkdir -p $(dir $@)
	@$(COMPILER_ARM64) $(COMPILER_FLAGS_ARM64) -c $< -o $@

$(BUILD_DIR)/kernel_arm64.elf: $(BUILD_DIR)/kernel_arm64.o
	@$(LINKER_ARM64) $(KERNEL_LINKER_FLAGS_ARM64) $^ -o $@

$(BUILD_DIR)/disk_arm64.img: $(BUILD_DIR)/stage2_aa64.bin $(BUILD_DIR)/kernel_arm64.elf
	@dd if=/dev/zero of=$@ bs=1M count=64 status=none
	@mkfs.fat -F 32 -s 1 $@ > /dev/null 2>&1
	@mcopy -i $@ $(BUILD_DIR)/stage2_aa64.bin ::/STAGE2.BIN
	@mcopy -i $@ $(BUILD_DIR)/kernel_arm64.elf ::/KRNL64.ELF

run-arm64: arm64
	@qemu-system-aarch64 -M virt -cpu cortex-a53 -m 2G \
		-kernel $(BUILD_DIR)/stage2_aa64.elf \
		-device loader,file=$(BUILD_DIR)/disk_arm64.img,addr=0x44000000 \
		-device ramfb \
		-serial stdio

debug-arm64: arm64
	@mkdir -p $(DEBUG_DIR)
	@qemu-system-aarch64 -M virt -cpu cortex-a53 -m 2G \
		-kernel $(BUILD_DIR)/stage2_aa64.elf \
		-device loader,file=$(BUILD_DIR)/disk_arm64.img,addr=0x44000000 \
		-device ramfb \
		-no-reboot -no-shutdown \
		-d int,cpu_reset -D $(DEBUG_DIR)/qemu_debug_arm64.log \
		-serial stdio

# ==============================================================================
# BARE-METAL RISC-V 64 BUILD & RUN RULES
# ==============================================================================
riscv64: BUILD_DIR_Setup $(BUILD_DIR)/disk_riscv64.img
	@echo "> jOS Bare-Metal RISC-V 64 Build Complete!"

$(BUILD_DIR)/stage1_riscv64.o: $(SOURCE_DIR)/boot/riscv64/stage1.s
	@mkdir -p $(dir $@)
	@$(ASSEMBLER_RISCV64) $(ASM_FLAGS_RISCV64) -c $< -o $@

$(BUILD_DIR)/stage2_riscv64.o: $(SOURCE_DIR)/boot/riscv64/stage2.c $(SOURCE_DIR)/boot/fat32.h
	@mkdir -p $(dir $@)
	@$(COMPILER_RISCV64) $(COMPILER_FLAGS_RISCV64) -c $< -o $@

$(BUILD_DIR)/stage2_riscv64.elf: $(BUILD_DIR)/stage1_riscv64.o $(BUILD_DIR)/stage2_riscv64.o
	@$(LINKER_RISCV64) $(LINKER_FLAGS_RISCV64) $^ -o $@

$(BUILD_DIR)/stage2_riscv64.bin: $(BUILD_DIR)/stage2_riscv64.elf
	@$(OBJCOPY_RISCV64) -O binary $< $@

$(BUILD_DIR)/kernel_riscv64.o: $(SOURCE_DIR)/kernel/kernel.c
	@mkdir -p $(dir $@)
	@$(COMPILER_RISCV64) $(COMPILER_FLAGS_RISCV64) -c $< -o $@

$(BUILD_DIR)/kernel_riscv64.elf: $(BUILD_DIR)/kernel_riscv64.o
	@$(LINKER_RISCV64) $(KERNEL_LINKER_FLAGS_RISCV64) $^ -o $@

$(BUILD_DIR)/disk_riscv64.img: $(BUILD_DIR)/stage2_riscv64.bin $(BUILD_DIR)/kernel_riscv64.elf
	@dd if=/dev/zero of=$@ bs=1M count=64 status=none
	@mkfs.fat -F 32 -s 1 $@ > /dev/null 2>&1
	@mcopy -i $@ $(BUILD_DIR)/stage2_riscv64.bin ::/STAGE2.BIN
	@mcopy -i $@ $(BUILD_DIR)/kernel_riscv64.elf ::/KRNL64.ELF

run-riscv64: riscv64
	@qemu-system-riscv64 -M virt -cpu rv64 -m 2G \
		-bios none \
		-kernel $(BUILD_DIR)/stage2_riscv64.elf \
		-device loader,file=$(BUILD_DIR)/disk_riscv64.img,addr=0x84000000 \
		-device ramfb \
		-serial stdio

debug-riscv64: riscv64
	@mkdir -p $(DEBUG_DIR)
	@qemu-system-riscv64 -M virt -cpu rv64 -m 2G \
		-bios none \
		-kernel $(BUILD_DIR)/stage2_riscv64.elf \
		-device loader,file=$(BUILD_DIR)/disk_riscv64.img,addr=0x84000000 \
		-device ramfb \
		-no-reboot -no-shutdown \
		-d int,cpu_reset -D $(DEBUG_DIR)/qemu_debug_riscv64.log \
		-serial stdio

# ==============================================================================
# BIOS 32-BIT BUILD & RUN RULES
# ==============================================================================
bios-32: BUILD_DIR_Setup $(BUILD_DIR)/disk_bios_32.img
	@echo "> jOS BIOS i386 Build Complete!"

$(BUILD_DIR)/stage1.bin: $(SOURCE_DIR)/boot/bios/stage1.asm
	@mkdir -p $(dir $@)
	@$(ASSEMBLER_BIOS) $(ASSEMBLER_FLAGS_BIOS) $< -o $@

$(BUILD_DIR)/stage2_32.bin: $(SOURCE_DIR)/boot/bios/stage2_i386.asm $(SOURCE_DIR)/boot/bios/fat32.inc
	@mkdir -p $(dir $@)
	@$(ASSEMBLER_BIOS) $(ASSEMBLER_FLAGS_BIOS) $< -o $@

$(BUILD_DIR)/kernel_32.o: $(SOURCE_DIR)/kernel/kernel.c
	@mkdir -p $(dir $@)
	@$(COMPILER_BIOS_32) $(COMPILER_FLAGS_BIOS_32) -c $< -o $@

$(BUILD_DIR)/kernel_32.elf: $(BUILD_DIR)/kernel_32.o
	@$(LINKER_BIOS_32) $(LINKER_FLAGS_BIOS_32) -o $@ $^

$(BUILD_DIR)/disk_bios_32.img: $(BUILD_DIR)/stage1.bin $(BUILD_DIR)/stage2_32.bin $(BUILD_DIR)/kernel_32.elf
	@test -s $(BUILD_DIR)/stage2_32.bin && test "$$(wc -c < $(BUILD_DIR)/stage2_32.bin)" -le 32768 || { echo "Invalid stage 2 size (1..32768 bytes)" >&2; exit 1; }
	@dd if=/dev/zero of=$@ bs=1M count=64 status=none
	@mkfs.fat -F 32 -s 1 -R 96 -b 6 $@ > /dev/null 2>&1
	@dd if=$(BUILD_DIR)/stage1.bin of=$@ bs=1 count=3 conv=notrunc status=none
	@dd if=$(BUILD_DIR)/stage1.bin of=$@ bs=1 seek=90 skip=90 count=422 conv=notrunc status=none
	@dd if=$(BUILD_DIR)/stage2_32.bin of=$@ bs=512 seek=8 conv=notrunc status=none
	@mcopy -i $@ $(BUILD_DIR)/kernel_32.elf ::/KRNL32.ELF

run-bios-32: bios-32
	@qemu-system-i386 -drive file=$(BUILD_DIR)/disk_bios_32.img,format=raw,media=disk,if=ide,index=0 -serial stdio

debug-bios-32: bios-32
	@mkdir -p $(DEBUG_DIR)
	@qemu-system-i386 -drive file=$(BUILD_DIR)/disk_bios_32.img,format=raw,media=disk,if=ide,index=0 \
	-no-reboot -no-shutdown \
	-d int,cpu_reset -D $(DEBUG_DIR)/qemu_debug_32.log \
	-serial stdio

# ==============================================================================
# BIOS 64-BIT BUILD & RUN RULES
# ==============================================================================
bios-64: BUILD_DIR_Setup $(BUILD_DIR)/disk_bios_64.img
	@echo "> jOS BIOS x86_64 Build Complete!"

$(BUILD_DIR)/stage2_64.bin: $(SOURCE_DIR)/boot/bios/stage2_x86_64.asm $(SOURCE_DIR)/boot/bios/fat32.inc
	@mkdir -p $(dir $@)
	@$(ASSEMBLER_BIOS) $(ASSEMBLER_FLAGS_BIOS) $< -o $@

$(BUILD_DIR)/kernel_64.o: $(SOURCE_DIR)/kernel/kernel.c
	@mkdir -p $(dir $@)
	@$(COMPILER_BIOS_64) $(COMPILER_FLAGS_BIOS_64) -c $< -o $@

$(BUILD_DIR)/kernel_64.elf: $(BUILD_DIR)/kernel_64.o
	@$(LINKER_BIOS_64) $(LINKER_FLAGS_BIOS_64) -o $@ $^

$(BUILD_DIR)/disk_bios_64.img: $(BUILD_DIR)/stage1.bin $(BUILD_DIR)/stage2_64.bin $(BUILD_DIR)/kernel_64.elf
	@test -s $(BUILD_DIR)/stage2_64.bin && test "$$(wc -c < $(BUILD_DIR)/stage2_64.bin)" -le 32768 || { echo "Invalid stage 2 size (1..32768 bytes)" >&2; exit 1; }
	@dd if=/dev/zero of=$@ bs=1M count=64 status=none
	@mkfs.fat -F 32 -s 1 -R 96 -b 6 $@ > /dev/null 2>&1
	@dd if=$(BUILD_DIR)/stage1.bin of=$@ bs=1 count=3 conv=notrunc status=none
	@dd if=$(BUILD_DIR)/stage1.bin of=$@ bs=1 seek=90 skip=90 count=422 conv=notrunc status=none
	@dd if=$(BUILD_DIR)/stage2_64.bin of=$@ bs=512 seek=8 conv=notrunc status=none
	@mcopy -i $@ $(BUILD_DIR)/kernel_64.elf ::/KRNL64.ELF

run-bios-64: bios-64
	@qemu-system-x86_64 -drive file=$(BUILD_DIR)/disk_bios_64.img,format=raw,media=disk,if=ide,index=0 -serial stdio

debug-bios-64: bios-64
	@mkdir -p $(DEBUG_DIR)
	@qemu-system-x86_64 -drive file=$(BUILD_DIR)/disk_bios_64.img,format=raw,media=disk,if=ide,index=0 \
	-no-reboot -no-shutdown \
	-d int,cpu_reset -D $(DEBUG_DIR)/qemu_debug_64.log \
	-serial stdio

# ==============================================================================
# UTILITY DIRECTIVES
# ==============================================================================
BUILD_DIR_Setup:
	@mkdir -p $(BUILD_DIR)

clean:
	@rm -rf $(BUILD_DIR)
	@echo "> Removed Build Directory"
