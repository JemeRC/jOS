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
# Keep paths as single shell arguments. Commas would be parsed by -drive.
disk_quote = '$(subst ','"'"',$(1))'
define start_vm
	@set -- $(ROOT_FLAGS); \
	root=$(call disk_quote,$(ROOT_IMAGE)); data=$(call disk_quote,$(DATA_IMAGE)); \
	case "$$root$$data" in *,*) echo "Image paths cannot contain commas" >&2; exit 1;; esac; \
	if test -n "$$data"; then \
		test -f "$$data" || { echo "Missing DATA_IMAGE" >&2; exit 1; }; \
		if test "$$root" -ef "$$data"; then \
			echo "DATA_IMAGE must differ from ROOT_IMAGE" >&2; exit 1; \
		fi; \
	fi; \
	if python3 -B tools/root_image.py -- "$$root"; then \
		set -- "$$@" -drive "if=none,id=system,file=$$root,format=raw" \
			-device $(ROOT_DEVICE),drive=system; \
		if test -n "$$data"; then \
			set -- "$$@" -drive "if=none,id=data,file=$$data,format=raw,readonly=on" \
				-device $(ROOT_DEVICE),drive=data; \
		fi; \
	else echo "Root unavailable, starting temporary RAM system without disks" >&2; fi; \
	exec $(QEMU_CMD) "$$@"
endef
else
start_vm = @$(QEMU_CMD)
endif
