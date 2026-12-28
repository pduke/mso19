# MSO-19 for Linux
# Makefile - Linux build and test targets
#
# Author: Paul Duke
# Copyright (c) 2026 Paul Duke
# SPDX-License-Identifier: MIT
# See LICENSE in the repository root.

CC ?= cc
AR ?= ar
MATH_LIBS ?= -lm
CPPFLAGS += -Ilib
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic
.PHONY: all test gui desktop desktop-remove dist dist-arm64 dist-all clean
GTK_AVAILABLE := $(shell pkg-config --exists gtk4 && echo yes)
GTK_CFLAGS := $(shell pkg-config --cflags gtk4 2>/dev/null)
GTK_LIBS := $(shell pkg-config --libs gtk4 2>/dev/null)
all: mso19ctl libmso19.a
ifeq ($(GTK_AVAILABLE),yes)
all: mso19
endif
gui: mso19
desktop: gui
	python3 scripts/install-desktop.py
desktop-remove:
	python3 scripts/install-desktop.py --remove
# Build the native Debian package for this machine (no root required).
dist: mso19 mso19ctl
	python3 scripts/build-deb.py
# Cross-build ARM64 in an isolated source tree (native objects untouched).
dist-arm64:
	python3 scripts/build-deb.py --arch arm64
dist-all: dist
	@if [ "$$(dpkg --print-architecture)" != arm64 ]; then $(MAKE) dist-arm64; fi
# GLib's resource compiler is included with the GTK4 development dependencies.
gui/resources.c: gui/resources.gresource.xml gui/logo.png
	glib-compile-resources --sourcedir=gui --c-name=mso19_gui --generate-source --target=$@ $<
gui/resources.o: gui/resources.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -Wno-overlength-strings $(GTK_CFLAGS) -c -o $@ $<
mso19: gui/main.c gui/waveform.c gui/waveform.h gui/settings.c gui/settings.h gui/setup.c gui/setup.h gui/autosetup.c gui/autosetup.h gui/spi.c gui/spi.h gui/spi_window.c gui/spi_window.h gui/i2c.c gui/i2c.h gui/i2c_window.c gui/i2c_window.h gui/resources.o libmso19.a
	@pkg-config --exists gtk4 || (echo "GTK4 headers required: sudo apt install libgtk-4-dev" >&2; exit 1)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(GTK_CFLAGS) $(LDFLAGS) -o $@ gui/main.c gui/waveform.c gui/settings.c gui/setup.c gui/autosetup.c gui/spi.c gui/spi_window.c gui/i2c.c gui/i2c_window.c gui/resources.o libmso19.a $(GTK_LIBS) $(MATH_LIBS) $(LDLIBS)
tests/autosetup: tests/autosetup.c gui/autosetup.c gui/autosetup.h gui/waveform.c gui/waveform.h lib/mso19.h
	$(CC) $(CPPFLAGS) -Igui $(CFLAGS) $(LDFLAGS) -o $@ tests/autosetup.c gui/autosetup.c gui/waveform.c -lm
tests/waveform: tests/waveform.c gui/waveform.c gui/waveform.h lib/mso19.h
	$(CC) $(CPPFLAGS) -Igui $(CFLAGS) $(LDFLAGS) -o $@ tests/waveform.c gui/waveform.c -lm
libmso19.a: lib/mso19.o
	$(AR) rcs $@ $^
lib/mso19.o: lib/mso19.c lib/mso19.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<
cli/main.o: cli/main.c lib/mso19.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<
mso19ctl: cli/main.o libmso19.a
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)
tests/unit: tests/unit.c libmso19.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)
tests/transport: tests/transport.c libmso19.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)
tests/stats: tests/stats.c cli/main.c libmso19.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $< libmso19.a $(LDLIBS)
tests/settings: tests/settings.c gui/settings.c gui/settings.h
	$(CC) $(CPPFLAGS) -Igui $(CFLAGS) $(LDFLAGS) -o $@ tests/settings.c gui/settings.c
tests/spi: tests/spi.c gui/spi.c gui/spi.h lib/mso19.h
	$(CC) $(CPPFLAGS) -Igui $(CFLAGS) $(LDFLAGS) -o $@ tests/spi.c gui/spi.c
tests/i2c: tests/i2c.c gui/i2c.c gui/i2c.h lib/mso19.h
	$(CC) $(CPPFLAGS) -Igui $(CFLAGS) $(LDFLAGS) -o $@ tests/i2c.c gui/i2c.c
test: all tests/unit tests/transport tests/stats tests/waveform tests/settings tests/autosetup tests/spi tests/i2c
	./tests/unit
	./tests/waveform
	./tests/settings
	./tests/autosetup
	./tests/spi
	./tests/i2c
	python3 tests/pty_test.py
clean:
	rm -f lib/*.o cli/*.o mso19ctl mso19 libmso19.a gui/resources.c gui/resources.o tests/unit tests/transport tests/stats tests/waveform tests/settings tests/autosetup tests/spi tests/i2c
