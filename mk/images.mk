# ==============================================================================
# UEFI BUILD & RUN RULES (x86_64)
# ==============================================================================
# Split firmware has a read-only code image and a template for NVRAM.
# Keep variable writes private to this VM. Combined images still use -bios.
firmware_vars = $(subst _CODE,_VARS,$(1))
pflash_args = -drive if=pflash,unit=0,format=raw,readonly=on,file="$(1)" \
              -drive if=pflash,unit=1,format=raw,snapshot=on,file="$(call firmware_vars,$(1))"
firmware_args = $(if $(and $(findstring _CODE,$(1)),$(wildcard $(call firmware_vars,$(1)))),\
                     $(call pflash_args,$(1)),-bios "$(1)")

UEFI_X64_VM = qemu-system-x86_64 -m 512 $(call firmware_args,$(OPEN_VIRTUAL_MACHINE_FIRMWARE)) \
              -net none -drive format=raw,file=$(BUILD_DIR)/disk_efi.img,snapshot=on
UEFI_AA64_VM = qemu-system-aarch64 -M virt,acpi=off -cpu cortex-a57 -m 1024 \
               $(call firmware_args,$(ARM_VIRTUAL_MACHINE_FIRMWARE)) -device ramfb \
               -net none -drive format=raw,file=$(BUILD_DIR)/disk_efi_aa64.img,if=virtio,snapshot=on

efi: $(BUILD_DIR)/disk_efi.img
	@echo "> jOS UEFI (x86_64) Build Complete!"

$(BUILD_DIR)/efi_main_x64.obj: $(SOURCE_DIR)/boot/efi/efi_main.c mk/toolchains.mk mk/images.mk
	@mkdir -p $(dir $@)
	@$(COMPILER_EFI) $(COMPILER_FLAGS_EFI) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/BOOTX64.EFI: $(BUILD_DIR)/efi_main_x64.obj
	@$(LINKER_EFI) $(LINKER_FLAGS_EFI) -out:$@ $^

$(BUILD_DIR)/disk_efi.img: $(BUILD_DIR)/KRNL64.ELF $(BUILD_DIR)/BOOTX64.EFI tools/boot_image.py
	@python3 -B tools/boot_image.py $@ $< --efi $(word 2,$^)

check-efi:
	@test -f "$(OPEN_VIRTUAL_MACHINE_FIRMWARE)" && test -r "$(OPEN_VIRTUAL_MACHINE_FIRMWARE)" || { echo "Missing firmware. Set OPEN_VIRTUAL_MACHINE_FIRMWARE=/path/to/firmware.fd" >&2; exit 1; }

run-efi: private QEMU_CMD = $(UEFI_X64_VM) $(QEMU_SERIAL)
run-efi: check-efi efi
	$(start_vm)

debug-efi: private QEMU_CMD = $(UEFI_X64_VM) \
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

$(BUILD_DIR)/efi_main_aa64.obj: $(SOURCE_DIR)/boot/efi/efi_main.c mk/toolchains.mk mk/images.mk
	@mkdir -p $(dir $@)
	@$(COMPILER_EFI_AA64) $(COMPILER_FLAGS_EFI_AA64) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/BOOTAA64.EFI: $(BUILD_DIR)/efi_main_aa64.obj
	@$(LINKER_EFI_AA64) $(LINKER_FLAGS_EFI_AA64) -out:$@ $^

$(BUILD_DIR)/disk_efi_aa64.img: $(BUILD_DIR)/KRNL64_AA64.ELF $(BUILD_DIR)/BOOTAA64.EFI tools/boot_image.py
	@python3 -B tools/boot_image.py $@ $< --efi $(word 2,$^)

check-efi-aa64:
	@test -f "$(ARM_VIRTUAL_MACHINE_FIRMWARE)" && test -r "$(ARM_VIRTUAL_MACHINE_FIRMWARE)" || { echo "Missing firmware. Set ARM_VIRTUAL_MACHINE_FIRMWARE=/path/to/firmware.fd" >&2; exit 1; }

run-efi-aa64: private QEMU_CMD = $(UEFI_AA64_VM) -display gtk $(QEMU_SERIAL)
run-efi-aa64: check-efi-aa64 efi-aa64
	$(start_vm)

debug-efi-aa64: private QEMU_CMD = $(UEFI_AA64_VM) -display gtk \
		-no-reboot -no-shutdown \
		-d int,cpu_reset -D $(DEBUG_DIR)/qemu_debug_efi_aa64.log \
		$(QEMU_SERIAL)
debug-efi-aa64: check-efi-aa64 efi-aa64
	@mkdir -p $(DEBUG_DIR)
	$(start_vm)

# ==============================================================================
# BARE-METAL ARM64 BUILD & RUN RULES
# ==============================================================================
arm64: $(BUILD_DIR)/disk_arm64.img $(BUILD_DIR)/stage2_aa64.elf
	@echo "> jOS Bare-Metal ARM64 Build Complete!"

$(BUILD_DIR)/stage1_aa64.o: $(SOURCE_DIR)/boot/arm64/stage1.s
	@mkdir -p $(dir $@)
	@$(ASSEMBLER_ARM64) $(ASM_FLAGS_ARM64) -c $< -o $@

$(BUILD_DIR)/stage2_aa64.o: $(SOURCE_DIR)/boot/arm64/stage2.c $(BUILD_DIR)/disk_arm64.img mk/images.mk mk/toolchains.mk
	@mkdir -p $(dir $@)
	@$(COMPILER_ARM64) $(COMPILER_FLAGS_ARM64) -DDISK_IMAGE_SIZE=$$(wc -c < $(BUILD_DIR)/disk_arm64.img)ULL \
		-MMD -MP -MF $(basename $@).d -c $< -o $@


$(BUILD_DIR)/stage2_aa64.elf: $(BUILD_DIR)/stage1_aa64.o $(BUILD_DIR)/stage2_aa64.o $(SOURCE_DIR)/boot/arm64/linker.ld
	@$(LINKER_ARM64) $(LINKER_FLAGS_ARM64) $(filter %.o,$^) -o $@

$(BUILD_DIR)/stage2_aa64.bin: $(BUILD_DIR)/stage2_aa64.elf
	@$(OBJCOPY_ARM64) -O binary $< $@

$(BUILD_DIR)/disk_arm64.img: $(BUILD_DIR)/KRNL64_AA64.ELF tools/boot_image.py
	@python3 -B tools/boot_image.py $@ $<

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
riscv64: $(BUILD_DIR)/disk_riscv64.img $(BUILD_DIR)/stage2_riscv64.elf
	@echo "> jOS Bare-Metal RISC-V 64 Build Complete!"

$(BUILD_DIR)/stage1_riscv64.o: $(SOURCE_DIR)/boot/riscv64/stage1.s Makefile mk/images.mk mk/toolchains.mk
	@mkdir -p $(dir $@)
	@$(ASSEMBLER_RISCV64) $(ASM_FLAGS_RISCV64) -c $< -o $@

$(BUILD_DIR)/stage2_riscv64.o: $(SOURCE_DIR)/boot/riscv64/stage2.c $(BUILD_DIR)/disk_riscv64.img mk/images.mk mk/toolchains.mk
	@mkdir -p $(dir $@)
	@$(COMPILER_RISCV64) $(COMPILER_FLAGS_RISCV64) -DDISK_IMAGE_SIZE=$$(wc -c < $(BUILD_DIR)/disk_riscv64.img)ULL \
		-MMD -MP -MF $(basename $@).d -c $< -o $@


$(BUILD_DIR)/stage2_riscv64.elf: $(BUILD_DIR)/stage1_riscv64.o $(BUILD_DIR)/stage2_riscv64.o $(SOURCE_DIR)/boot/riscv64/linker.ld
	@$(LINKER_RISCV64) $(LINKER_FLAGS_RISCV64) $(filter %.o,$^) -o $@

$(BUILD_DIR)/stage2_riscv64.bin: $(BUILD_DIR)/stage2_riscv64.elf
	@$(OBJCOPY_RISCV64) -O binary $< $@

$(BUILD_DIR)/disk_riscv64.img: $(BUILD_DIR)/KRNL64_RISCV64.ELF tools/boot_image.py
	@python3 -B tools/boot_image.py $@ $<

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

$(BUILD_DIR)/stage1.bin: $(SOURCE_DIR)/boot/bios/stage1.asm $(BUILD_DIR)/stage2_64.bin mk/images.mk
	@mkdir -p $(dir $@)
	@bytes=$$(wc -c < $(word 2,$^)); \
		$(ASSEMBLER_BIOS) -f bin -D STAGE2_SECTORS=$$(((bytes + 511) / 512)) $< -o $@

$(BUILD_DIR)/bios_entry.o: $(SOURCE_DIR)/boot/bios/stage2.asm mk/images.mk
	@mkdir -p $(dir $@)
	@$(ASSEMBLER_BIOS) -f elf32 $< -o $@

$(BUILD_DIR)/bios_loader.o: $(SOURCE_DIR)/boot/bios/loader.c mk/toolchains.mk mk/images.mk
	@mkdir -p $(dir $@)
	@$(COMPILER_BIOS) $(COMPILER_FLAGS_BIOS) -MMD -MP -MF $(basename $@).d -c $< -o $@

$(BUILD_DIR)/stage2_64.bin: $(BUILD_DIR)/bios_entry.o $(BUILD_DIR)/bios_loader.o $(SOURCE_DIR)/boot/bios/linker.ld
	@$(LINKER_BIOS) -m elf_i386 --oformat=binary -T $(SOURCE_DIR)/boot/bios/linker.ld $(filter %.o,$^) -o $@

$(BUILD_DIR)/disk_bios_64.img: $(BUILD_DIR)/KRNL64.ELF $(BUILD_DIR)/stage1.bin $(BUILD_DIR)/stage2_64.bin tools/boot_image.py
	@python3 -B tools/boot_image.py $@ $< --bios $(word 2,$^) $(word 3,$^)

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
