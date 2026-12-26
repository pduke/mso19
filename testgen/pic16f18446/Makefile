# MSO-19 for Linux
# testgen/pic16f18446/Makefile - PIC test generator build targets
#
# Author: Paul Duke
# Copyright (c) 2026 Paul Duke
# SPDX-License-Identifier: MIT
# See LICENSE in the repository root.

XC8 ?= /opt/microchip/xc8/v4.00/bin/xc8-cc
PIC16_DFP ?= $(shell find /opt/microchip/packs/PIC16F1xxxx_DFP -mindepth 2 -maxdepth 2 -type d -name xc8 2>/dev/null | sort -V | tail -1)
OPT ?= -Os
BUILD := .build

.PHONY: all dac test clean
all: $(BUILD)/testgen.hex
$(BUILD)/testgen.hex: main.c Makefile
	@test -x "$(XC8)" || { echo "XC8 not found; set XC8 to your xc8-cc path."; exit 1; }
	@test -n "$(PIC16_DFP)" && test -d "$(PIC16_DFP)" || { echo "PIC16F1xxxx_DFP not found; set PIC16_DFP to its xc8 directory."; exit 1; }
	mkdir -p $(BUILD)
	cd $(BUILD) && "$(XC8)" -mdfp="$(PIC16_DFP)" -mcpu=16F18446 $(OPT) -std=c99 -o testgen.elf ../main.c
	test -s $@
dac: $(BUILD)/dacgen.hex
$(BUILD)/dacgen.hex: dac.c dac_wave.h Makefile
	@test -x "$(XC8)" || { echo "XC8 not found; set XC8 to your xc8-cc path."; exit 1; }
	@test -n "$(PIC16_DFP)" && test -d "$(PIC16_DFP)" || { echo "PIC16F1xxxx_DFP not found; set PIC16_DFP to its xc8 directory."; exit 1; }
	mkdir -p $(BUILD)
	cd $(BUILD) && "$(XC8)" -mdfp="$(PIC16_DFP)" -mcpu=16F18446 $(OPT) -std=c99 -o dacgen.elf ../dac.c
	test -s $@
test:
	mkdir -p $(BUILD)
	$(CC) -std=c99 -Wall -Wextra -Werror -o $(BUILD)/dac-test dac_test.c
	$(BUILD)/dac-test
clean:
	rm -rf $(BUILD)
