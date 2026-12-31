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

.DEFAULT_GOAL := help

# ==============================================================================
# MAIN USER COMMANDS (PHONY TARGETS)
# ==============================================================================
.PHONY: all efi efi-aa64 bios-64 arm64 riscv64 clean help \
        run run-all run-efi run-efi-aa64 run-bios-64 run-arm64 run-riscv64 \
        debug-efi debug-efi-aa64 debug-bios-64 debug-arm64 debug-riscv64 \
        check check-host check-system check-storage check-foundation check-exec check-abi \
        check-soft-float check-cpu check-math check-hard-float check-fat32 \
        check-efi check-efi-aa64 check-uefi \
        check-architectures check-shell check-riscv-fp check-fat32-qemu

run: run-bios-64
all: efi efi-aa64 bios-64 arm64 riscv64
# Firmware and direct boot for one architecture share a writable disk.
.NOTPARALLEL: run-all
run-all: run-efi run-efi-aa64 run-bios-64 run-arm64 run-riscv64

include mk/toolchains.mk
include mk/help.mk
include mk/kernel.mk
include mk/qemu.mk
include mk/images.mk
include mk/checks.mk

# ==============================================================================
# UTILITY DIRECTIVES
# ==============================================================================
clean:
	@rm -rf $(BUILD_DIR)
	@echo "> Removed Build Directory"
