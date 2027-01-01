# ==============================================================================
# VERIFICATION & TESTING TARGETS
# ==============================================================================
.PHONY: check-boot check-boot-qemu
check-boot:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC) $(EXEC_TEST_FLAGS) -O2 tests/boot.c -o $(BUILD_DIR)/tests/boot
	$(BUILD_DIR)/tests/boot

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

FS_MODEL_SOURCES = \
	$(SOURCE_DIR)/kernel/drivers/virtio/queue.c \
	$(SOURCE_DIR)/kernel/drivers/block/block.c \
	$(SOURCE_DIR)/kernel/drivers/block/partition.c \
	$(SOURCE_DIR)/kernel/fs/block_nodes.c \
	$(SOURCE_DIR)/kernel/fs/vfs.c \
	$(SOURCE_DIR)/kernel/fs/volume.c \
	$(SOURCE_DIR)/kernel/fs/ext2/disk.c \
	$(SOURCE_DIR)/kernel/fs/ext2/nodes.c \
	$(SOURCE_DIR)/kernel/fs/tmpfs.c \
	$(SOURCE_DIR)/kernel/fs/fat32/nodes.c \
	$(SOURCE_DIR)/kernel/fs/fat32/disk.c

.PHONY: check-ext2
check-ext2:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC) $(EXEC_TEST_FLAGS) tests/ext2.c $(FS_MODEL_SOURCES) -o $(BUILD_DIR)/tests/ext2
	python3 -B tests/ext2_test.py $(BUILD_DIR)/tests/ext2

check-fat32:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC) $(EXEC_TEST_FLAGS) tests/fat32.c \
		$(FS_MODEL_SOURCES) \
		$(SOURCE_DIR)/kernel/compat/registry.c \
		$(SOURCE_DIR)/kernel/fs/snapshot.c \
		$(SOURCE_DIR)/kernel/fs/procfs.c \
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
	python3 -B tests/launcher.py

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
		$(SOURCE_DIR)/kernel/compat/windows/pe_plan.c -o $(BUILD_DIR)/tests/exec-formats
	$(BUILD_DIR)/tests/exec-formats
	$(HOST_CC) $(EXEC_TEST_FLAGS) tests/compat.c $(SOURCE_DIR)/kernel/compat/registry.c -o $(BUILD_DIR)/tests/compat
	python3 -B tests/compat.py $(BUILD_DIR)/tests/compat
	$(HOST_CC) $(EXEC_TEST_FLAGS) tests/winrt.c -o $(BUILD_DIR)/tests/winrt
	$(BUILD_DIR)/tests/winrt

check-abi:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC) $(EXEC_TEST_FLAGS) -DJOS_TEST_LINUX_X64=1 \
		tests/linux_abi.c $(SOURCE_DIR)/kernel/compat/linux/syscalls.c -o $(BUILD_DIR)/tests/linux-x64
	$(BUILD_DIR)/tests/linux-x64
	$(HOST_CC) $(EXEC_TEST_FLAGS) -DJOS_TEST_LINUX_X64=0 \
		tests/linux_abi.c $(SOURCE_DIR)/kernel/compat/linux/syscalls.c -o $(BUILD_DIR)/tests/linux-generic
	$(BUILD_DIR)/tests/linux-generic

# Serial diagnostics need the debug binaries. System checks always use a
# separate release build and fresh temporary disks, never the developer's root.
check: check-architectures
check-host: check-boot check-soft-float check-cpu check-hard-float check-storage check-foundation check-abi check-exec check-fat32 check-ext2
	@$(MAKE) -C jLibC test COMPILER="$(HOST_CC)"

ifeq ($(DEBUG),0)
check-architectures check-shell check-riscv-fp check-fat32-qemu:
	@$(MAKE) DEBUG=1 $@

check-uefi: check-efi check-efi-aa64 efi efi-aa64 bios-64 arm64
	python3 -B tests/uefi_smoke.py $(BUILD_DIR)/disk_bios_64.img x86_64 $(UEFI_X64_VM)
	python3 -B tests/uefi_smoke.py $(BUILD_DIR)/disk_arm64.img aarch64 $(UEFI_AA64_VM)
	python3 -B tests/boot_smoke.py $(BUILD_DIR) x86_64 $(UEFI_X64_VM)
	python3 -B tests/boot_smoke.py $(BUILD_DIR) aarch64 $(UEFI_AA64_VM)

check-boot-qemu: check-boot bios-64 arm64 riscv64
	$(BUILD_DIR)/tests/boot $(BUILD_DIR)/KRNL64.ELF $(BUILD_DIR)/KRNL64_AA64.ELF $(BUILD_DIR)/KRNL64_RISCV64.ELF --bios $(BUILD_DIR)/disk_bios_64.img
	python3 -B tests/boot_smoke.py $(BUILD_DIR) x86_64
	python3 -B tests/boot_smoke.py $(BUILD_DIR) aarch64
	python3 -B tests/boot_smoke.py $(BUILD_DIR) riscv64

check-system: check-boot-qemu
	python3 -B tests/system_smoke.py $(BUILD_DIR)/disk_bios_64.img x86_64
	python3 -B tests/system_smoke.py $(BUILD_DIR)/disk_arm64.img aarch64
	python3 -B tests/system_smoke.py $(BUILD_DIR)/disk_riscv64.img riscv64
else
check-system check-uefi check-boot-qemu:
	@$(MAKE) DEBUG=0 $@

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
