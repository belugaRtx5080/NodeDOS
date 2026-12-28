CC      := clang
CFLAGS  := --target=wasm32 -O2 -nostdlib -ffreestanding -fno-builtin \
           -Wall -Wextra -Iinclude
LDFLAGS := -Wl,--no-entry -Wl,--export=kernel_boot \
           -Wl,--export=kernel_abi_version -Wl,--export=kernel_input_byte -Wl,--allow-undefined

BUILD := build

all: $(BUILD)/kernel.wasm

$(BUILD)/kernel.wasm: kernel/kernel.c include/nodedos.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ kernel/kernel.c

test: $(BUILD)/kernel.wasm
	node tests/smoke.js

clean:
	rm -rf $(BUILD)

.PHONY: all test clean dist

dist: $(BUILD)/kernel.wasm
	python3 tools/make_dist.py
