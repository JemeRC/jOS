# File: ./Makefile
# ==============================================================================
# jOS Bare-Metal Build System (Unified: UEFI & BIOS)
# ==============================================================================

# ==============================================================================
# DIRECTORY DEFINITIONS
# ==============================================================================
SOURCE_DIR       = src
BUILD_DIR        = build
INCLUDE_DIR      = $(SOURCE_DIR)/include

# ==============================================================================
# GLOBAL FILE NAMES (FAT32 8.3 Format - STRICTLY 11 CHARACTERS)
# ==============================================================================
STAGE2_BIN_NAME = 'STAGE2  BIN'
KRNL32_BIN_NAME = 'KRNL32  BIN'
KRNL64_BIN_NAME = 'KRNL64  BIN'

# ==============================================================================
# TOOLCHAINS & COMPILATION FLAGS
# ==============================================================================

# --- Bare-Metal UEFI Bootloader Toolchain ---
COMPILER_EFI           = x86_64-w64-mingw32-gcc
COMPILER_FLAGS_EFI     = -ffreestanding -mno-red-zone -fshort-wchar -Wall \
                         -I$(INCLUDE_DIR) -I$(SOURCE_DIR)/boot/efi
LINKER_FLAGS_EFI       = -nostdlib -Wl,--subsystem,10 -e efi_main

# --- UEFI Kernel Toolchain ---
COMPILER_EFI_KERNEL    = x86_64-elf-gcc
LINKER_EFI_KERNEL      = x86_64-elf-ld
COMPILER_FLAGS_EFI_KERNEL = -g -ffreestanding -m64 -mno-red-zone -mno-mmx -mno-sse -mno-sse2 \
                            -Wall -I$(INCLUDE_DIR)
LINKER_FLAGS_EFI_KERNEL   = -m elf_x86_64 -T $(SOURCE_DIR)/kernel/linker.ld

# --- BIOS Bootloader Toolchain ---
ASSEMBLER_BIOS         = nasm
ASSEMBLER_FLAGS_BIOS   = -f bin \
                         -D STAGE2_FILE_MACRO="$(STAGE2_BIN_NAME)" \
                         -D KRNL32_FILE_MACRO="$(KRNL32_BIN_NAME)" \
                         -D KRNL64_FILE_MACRO="$(KRNL64_BIN_NAME)"

# --- BIOS Legacy Kernel Toolchains ---
COMPILER_BIOS_32       = i686-elf-gcc
LINKER_BIOS_32         = i686-elf-ld
COMPILER_FLAGS_BIOS_32 = -g -ffreestanding -m32 -Wall -I$(INCLUDE_DIR)
LINKER_FLAGS_BIOS_32   = -m elf_i386 -T $(SOURCE_DIR)/kernel/legacy/linker.ld

COMPILER_BIOS_64       = x86_64-elf-gcc
LINKER_BIOS_64         = x86_64-elf-ld
COMPILER_FLAGS_BIOS_64 = -g -ffreestanding -m64 -mno-red-zone -fno-pie -Wall -I$(INCLUDE_DIR)
LINKER_FLAGS_BIOS_64   = -m elf_x86_64 -T $(SOURCE_DIR)/kernel/legacy/linker.ld

# ==============================================================================
# DYNAMIC FIRMWARE DETECTION (QEMU UEFI)
# ==============================================================================
OPEN_VIRTUAL_MACHINE_FIRMWARE ?= $(shell find /usr/share/edk2 /usr/share/ovmf /usr/local/share -iname "OVMF.4m.fd" -o -iname "OVMF.fd" -o -iname "OVMF_CODE.fd" 2>/dev/null | head -n 1)

# ==============================================================================
# MAIN USER COMMANDS (PHONY TARGETS)
# ==============================================================================
.PHONY: all efi bios-32 bios-64 clean run-efi run-bios-32 run-bios-64 BUILD_DIR_Setup

all: efi bios-32 bios-64

# ==============================================================================
# UEFI BUILD & RUN RULES
# ==============================================================================
efi: BUILD_DIR_Setup $(BUILD_DIR)/disk_efi.img
	@echo "> jOS UEFI Build Complete!"

$(BUILD_DIR)/BOOTX64.EFI: $(SOURCE_DIR)/boot/efi/efi_main.c
	@$(COMPILER_EFI) $(COMPILER_FLAGS_EFI) $(LINKER_FLAGS_EFI) $< -o $@

$(BUILD_DIR)/kernel_efi.o: $(SOURCE_DIR)/kernel/kernel.c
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

# ==============================================================================
# BIOS 32-BIT BUILD & RUN RULES
# ==============================================================================
bios-32: BUILD_DIR_Setup $(BUILD_DIR)/disk_bios_32.img
	@echo "> jOS BIOS i386 Build Complete!"

$(BUILD_DIR)/stage1.bin: $(SOURCE_DIR)/boot/bios/stage1.asm
	@$(ASSEMBLER_BIOS) $(ASSEMBLER_FLAGS_BIOS) $< -o $@

$(BUILD_DIR)/stage2_32.bin: $(SOURCE_DIR)/boot/bios/stage2_i386.asm
	@$(ASSEMBLER_BIOS) $(ASSEMBLER_FLAGS_BIOS) $< -o $@

$(BUILD_DIR)/kernel_legacy_32.o: $(SOURCE_DIR)/kernel/legacy/kernel.c
	@$(COMPILER_BIOS_32) $(COMPILER_FLAGS_BIOS_32) -c $< -o $@

$(BUILD_DIR)/kernel_legacy_32.bin: $(BUILD_DIR)/kernel_legacy_32.o
	@$(LINKER_BIOS_32) $(LINKER_FLAGS_BIOS_32) --oformat binary -o $@ $^

$(BUILD_DIR)/disk_bios_32.img: $(BUILD_DIR)/stage1.bin $(BUILD_DIR)/stage2_32.bin $(BUILD_DIR)/kernel_legacy_32.bin
	@dd if=/dev/zero of=$@ bs=1M count=32 status=none
	@mkfs.fat -F 32 -s 8 $@ > /dev/null 2>&1
	@dd if=$(BUILD_DIR)/stage1.bin of=$@ bs=1 count=3 conv=notrunc status=none
	@dd if=$(BUILD_DIR)/stage1.bin of=$@ bs=1 seek=90 skip=90 count=422 conv=notrunc status=none
	@mcopy -i $@ $(BUILD_DIR)/stage2_32.bin ::/STAGE2.BIN
	@mcopy -i $@ $(BUILD_DIR)/kernel_legacy_32.bin ::/KRNL32.BIN

run-bios-32: bios-32
	@qemu-system-i386 -drive file=$(BUILD_DIR)/disk_bios_32.img,format=raw,media=disk -serial stdio

# ==============================================================================
# BIOS 64-BIT BUILD & RUN RULES
# ==============================================================================
bios-64: BUILD_DIR_Setup $(BUILD_DIR)/disk_bios_64.img
	@echo "> jOS BIOS x86_64 Build Complete!"

$(BUILD_DIR)/stage2_64.bin: $(SOURCE_DIR)/boot/bios/stage2_x86_64.asm
	@$(ASSEMBLER_BIOS) $(ASSEMBLER_FLAGS_BIOS) $< -o $@

$(BUILD_DIR)/kernel_legacy_64.o: $(SOURCE_DIR)/kernel/legacy/kernel.c
	@$(COMPILER_BIOS_64) $(COMPILER_FLAGS_BIOS_64) -c $< -o $@

$(BUILD_DIR)/kernel_legacy_64.bin: $(BUILD_DIR)/kernel_legacy_64.o
	@$(LINKER_BIOS_64) $(LINKER_FLAGS_BIOS_64) --oformat binary -o $@ $^

$(BUILD_DIR)/disk_bios_64.img: $(BUILD_DIR)/stage1.bin $(BUILD_DIR)/stage2_64.bin $(BUILD_DIR)/kernel_legacy_64.bin
	@dd if=/dev/zero of=$@ bs=1M count=32 status=none
	@mkfs.fat -F 32 -s 8 $@ > /dev/null 2>&1
	@dd if=$(BUILD_DIR)/stage1.bin of=$@ bs=1 count=3 conv=notrunc status=none
	@dd if=$(BUILD_DIR)/stage1.bin of=$@ bs=1 seek=90 skip=90 count=422 conv=notrunc status=none
	@mcopy -i $@ $(BUILD_DIR)/stage2_64.bin ::/STAGE2.BIN
	@mcopy -i $@ $(BUILD_DIR)/kernel_legacy_64.bin ::/KRNL64.BIN

run-bios-64: bios-64
	@qemu-system-x86_64 -drive file=$(BUILD_DIR)/disk_bios_64.img,format=raw,media=disk -serial stdio

# ==============================================================================
# UTILITY DIRECTIVES
# ==============================================================================
BUILD_DIR_Setup:
	@mkdir -p $(BUILD_DIR)

clean:
	@rm -rf $(BUILD_DIR)
	@echo "> Removed Build Directory"