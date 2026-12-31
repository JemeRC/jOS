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
	@set -- $(ROOT_FLAGS); if python3 -B tools/root_image.py "$(ROOT_IMAGE)"; then \
		set -- "$$@" -drive "if=none,id=system,file=$(ROOT_IMAGE),format=raw" \
			-device $(ROOT_DEVICE),drive=system; \
	else echo "Root unavailable, starting temporary RAM system" >&2; fi; \
	if test -n "$(DATA_IMAGE)"; then \
		test -f "$(DATA_IMAGE)" || { echo "Missing DATA_IMAGE" >&2; exit 1; }; \
		set -- "$$@" \
			-drive "if=none,id=data,file=$(DATA_IMAGE),format=raw,readonly=on" \
			-device $(ROOT_DEVICE),drive=data; \
	fi; \
	exec $(QEMU_CMD) "$$@"
endef
else
start_vm = @$(QEMU_CMD)
endif
