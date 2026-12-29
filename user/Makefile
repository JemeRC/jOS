CC      := clang
LD      := ld.lld
OUT_DIR := ../build/user
INC     := -I../src/include
COMMON  := -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -O2 -Wall -Wextra -Werror $(INC)

X64_CFLAGS  := --target=x86_64-unknown-none-elf  -mno-red-zone -mno-sse -mno-mmx $(COMMON)
AA64_CFLAGS := --target=aarch64-unknown-none-elf -mgeneral-regs-only $(COMMON)
RV64_CFLAGS := --target=riscv64-unknown-none-elf -march=rv64imac -mabi=lp64 -mcmodel=medany -mno-relax $(COMMON)

PROGS := hello echo ls cat sh

.PHONY: all clean

all: $(foreach p,$(PROGS),$(OUT_DIR)/x86_64/$(p).elf $(OUT_DIR)/aarch64/$(p).elf $(OUT_DIR)/riscv64/$(p).elf)

$(OUT_DIR)/x86_64/crt0.o: crt0.S
	@mkdir -p $(dir $@)
	$(CC) $(X64_CFLAGS) -c $< -o $@

$(OUT_DIR)/aarch64/crt0.o: crt0.S
	@mkdir -p $(dir $@)
	$(CC) $(AA64_CFLAGS) -c $< -o $@

$(OUT_DIR)/riscv64/crt0.o: crt0.S
	@mkdir -p $(dir $@)
	$(CC) $(RV64_CFLAGS) -c $< -o $@

$(OUT_DIR)/x86_64/%.elf: %.c $(OUT_DIR)/x86_64/crt0.o jos_user.h user.ld
	@mkdir -p $(dir $@)
	$(CC) $(X64_CFLAGS) -c $< -o $(OUT_DIR)/x86_64/$*.o
	$(LD) -T user.ld -nostdlib $(OUT_DIR)/x86_64/crt0.o $(OUT_DIR)/x86_64/$*.o -o $@

$(OUT_DIR)/aarch64/%.elf: %.c $(OUT_DIR)/aarch64/crt0.o jos_user.h user.ld
	@mkdir -p $(dir $@)
	$(CC) $(AA64_CFLAGS) -c $< -o $(OUT_DIR)/aarch64/$*.o
	$(LD) -T user.ld -nostdlib $(OUT_DIR)/aarch64/crt0.o $(OUT_DIR)/aarch64/$*.o -o $@

$(OUT_DIR)/riscv64/%.elf: %.c $(OUT_DIR)/riscv64/crt0.o jos_user.h user.ld
	@mkdir -p $(dir $@)
	$(CC) $(RV64_CFLAGS) -c $< -o $(OUT_DIR)/riscv64/$*.o
	$(LD) -T user.ld -nostdlib --no-relax $(OUT_DIR)/riscv64/crt0.o $(OUT_DIR)/riscv64/$*.o -o $@

clean:
	rm -rf $(OUT_DIR)