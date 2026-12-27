AARCH64_CC ?= /opt/homebrew/bin/aarch64-elf-gcc
PYTHON     ?= python3

S1_COMMON := common
ELF2NSO   := tools/elf2nso.py
CHECK     := tools/check_imports.py

A64_ASFLAGS := -mcpu=cortex-a57 -fPIC -ffreestanding -fno-stack-protector -mgeneral-regs-only -ffixed-x18
A64_CFLAGS  := $(A64_ASFLAGS) -mno-outline-atomics -std=gnu11 -O2 -fno-builtin \
               -fno-tree-loop-distribute-patterns -fvisibility=hidden -Wall -Wextra \
               -Wno-builtin-declaration-mismatch
A64_LDFLAGS := -shared -nostdlib -T link.ld -Wl,--unresolved-symbols=ignore-all \
               -Wl,-init=bridge_init -Wl,-Bsymbolic -Wl,--hash-style=sysv

COMMON_C := $(S1_COMMON)/cmif.c $(S1_COMMON)/kaihen_ro.c $(S1_COMMON)/sdlog.c
COMMON_S := $(S1_COMMON)/arch/aarch64_svc.S

.PHONY: all clean

all: dist/subsdk2 dist/subsdk2-debug

build/mod_flags.h: ../server/data/mods.json ../server/data/items.json ../overlay/tools/build_chests.py
	$(PYTHON) ../overlay/tools/build_chests.py --flags-h $@

build/quest_flags.h: ../server/data/quests.json ../overlay/tools/build_quests.py
	$(PYTHON) ../overlay/tools/build_quests.py --flags-h $@

build/korok_flags.h: ../server/data/items.json ../overlay/tools/build_koroks.py
	$(PYTHON) ../overlay/tools/build_koroks.py --flags-h $@

define BUILD_VARIANT
build/$(1)/start.o: start.S
	@mkdir -p $$(dir $$@)
	$(AARCH64_CC) $(A64_ASFLAGS) $(2) -c $$< -o $$@

build/$(1)/aarch64_svc.o: $(COMMON_S)
	@mkdir -p $$(dir $$@)
	$(AARCH64_CC) $(A64_ASFLAGS) $(2) -c $$< -o $$@

build/$(1)/bridge.o: bridge.c overlay_link.h live_flags.h build/mod_flags.h build/quest_flags.h build/korok_flags.h
	@mkdir -p $$(dir $$@)
	$(AARCH64_CC) $(A64_CFLAGS) $(2) -Ibuild -c $$< -o $$@

build/$(1)/cmif.o: $(S1_COMMON)/cmif.c
	@mkdir -p $$(dir $$@)
	$(AARCH64_CC) $(A64_CFLAGS) $(2) -c $$< -o $$@

build/$(1)/kaihen_ro.o: $(S1_COMMON)/kaihen_ro.c
	@mkdir -p $$(dir $$@)
	$(AARCH64_CC) $(A64_CFLAGS) $(2) -c $$< -o $$@

build/$(1)/sdlog.o: $(S1_COMMON)/sdlog.c
	@mkdir -p $$(dir $$@)
	$(AARCH64_CC) $(A64_CFLAGS) $(2) -c $$< -o $$@

build/$(1)/bridge.elf: build/$(1)/start.o build/$(1)/aarch64_svc.o build/$(1)/bridge.o \
                       build/$(1)/cmif.o build/$(1)/kaihen_ro.o build/$(1)/sdlog.o link.ld
	@mkdir -p $$(dir $$@)
	$(AARCH64_CC) $(A64_LDFLAGS) $$(filter %.o,$$^) -o $$@

dist/$(1): build/$(1)/bridge.elf $(ELF2NSO) $(CHECK)
	@mkdir -p $$(dir $$@)
	$(PYTHON) $(CHECK) $(AARCH64_CC:gcc=nm) $$<
	$(PYTHON) $(ELF2NSO) $$< $$@
endef

$(eval $(call BUILD_VARIANT,subsdk2,-DS2_DEBUG_LOG=0))
$(eval $(call BUILD_VARIANT,subsdk2-debug,-DS2_DEBUG_LOG=1))

clean:
	rm -rf build dist
