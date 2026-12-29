# Build jLibC independently while the user programs still use jos_user.h.
ARCH ?= x86_64
CC := clang
AR := ar
USER_SRC := ../user
include $(USER_SRC)/arch.mk

ifeq ($(strip $(USER_CFLAGS_$(ARCH))),)
$(error Unsupported ARCH=$(ARCH). Choose x86_64, aarch64 or riscv64)
endif

OUT := ../build/jLibC/$(ARCH)
LIB := $(OUT)/libc.a
SOURCES := $(sort $(wildcard src/*.c src/*/*.c))
OBJECTS := $(patsubst src/%.c,$(OUT)/%.o,$(SOURCES))
CPPFLAGS += -Iinclude -Isrc -I$(USER_SRC)

.PHONY: all clean
all: $(LIB)

# Recreate the archive so removing a source also removes its old member.
.PHONY: archive
$(LIB): $(OBJECTS) archive
	@mkdir -p $(@D)
	@rm -f $@.tmp
	$(AR) rcs $@.tmp $(OBJECTS)
	@mv $@.tmp $@

$(OUT)/%.o: src/%.c
	@mkdir -p $(@D)
	$(CC) $(USER_CFLAGS_$(ARCH)) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

clean:
	rm -rf ../build/jLibC

-include $(OBJECTS:.o=.d)
