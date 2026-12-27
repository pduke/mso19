# MSO-19.2 for Linux

A standalone native Linux application for the Link Instruments MSO-19.2 mixed-signal oscilloscope and logic analyzer. Written in C with a GTK4 desktop interface, a native instrument library and a diagnostic command-line tool. No Windows, Wine, Sigrok or JAC runtime is required.

**Current version: 0.3.23 (SPI and I²C bench-tested development checkpoint).**

## Supported hardware

This project targets the **MSO-19.2**. Physical testing has been performed on model 6, revision 0, USB ID `3195:f190`. The original MSO-19, MSO-19.3 and other hardware revisions have not been tested and are not claimed as supported. The repository and application retain the existing MSO-19 Linux Edition name.

The developer's MSO-19.2 (USB ID `3195:f190`, model 6, revision 0) has been used for physical testing on Debian 12. The v0.3.7 GUI has been built and used at the bench. The v0.3.8 Setup dialog was observed running by the owner; v0.3.9 was observed running; v0.3.10 was observed with a full-width trace on the owner’s instrument; v0.3.11 improved sidebar readability; v0.3.12 muted-sidebar appearance was observed and approved by the owner; v0.3.14 was observed with the owner-approved MSO-19 Linux Edition badge; v0.3.15 desktop launcher was approved by the owner; v0.3.16 Autosetup was observed at the bench; v0.3.17 corrected analog display centering (confirmed by owner); v0.3.18 adds three native vertical sliders, which the owner confirmed working. In v0.3.21, Single captures and SPI mode 0 decoding were demonstrated on the owner’s instrument: MOSI and MISO both 0x76 with eight clock pulses; D3 active-low CS framing was confirmed by the owner. In v0.3.22 the owner captured a complete I²C mode register read at 7-bit address 0x68: write register 0x00, repeated START, read 16 bytes, final NACK and STOP; timing warnings were conservative. The owner confirmed the improved I²C decoder in v0.3.23 working at the bench. Other protocol configurations, hardware revisions, and slower clock settings still require bench verification.

## Features

- One analog and eight simultaneous digital channels, with three display modes: MSO, Scope and Digital.
- Calibrated voltage display, selectable physical probe attenuation and adjustable voltage scale and view center.
- Analog edge and eight-bit digital pattern triggering; Auto, true hardware-trigger wait in Normal/Single (Single observed at bench; further Normal validation pending); live source, pattern and edge changes (bench-test candidate).
- Automatic and manual sample-rate selection; ten horizontal divisions and record pan.
- Native vertical Time/div, V/div and trigger-voltage sliders alongside precise numerical controls.
- Six interactive A/B/T time and voltage cursors, fine adjustment, analog mean/min/max/Vpp/frequency/period/duty measurements.
- Dark GTK theme, compact high-contrast color-coded control panel, scrollable fixed-width readouts, and automatic local settings persistence.
- Autosetup: bounded periodic-signal search, fresh-record verification and automatic display/trigger settings; Cancel or no suitable signal retains the previous settings.
- Six-tab Setup window with appearance, logic display, cursors, selectable measurements, horizontal readout preferences and About.
- Live SPI software decoder window with selectable wires, modes 0–3, 1–32-bit words, bit order and CS polarity; flags unknown alignment, partial words and observed timing risks. Hardware SPI triggers are not implemented.
- Live I²C software decoder window with selectable SCL/SDA, START, repeated START, STOP, 7-bit addresses, direction, data and ACK/NACK. Unknown framing, truncation and observed timing risks are explicit; 10-bit address prefixes are shown raw, not fully interpreted. Hardware I²C triggers are not implemented.
- Native C library, CLI and synthetic/serial-simulator tests.

The current hardware capture has 1024 simultaneous sample records. The 500 kS/s clock has been checked on the test instrument; alternate rates are nominal or provisional. Slow mode and AC coupling are implemented but not yet fully verified. Time/div automatically selects a compatible clock through 1 s/div. Manual rates that cannot cover the selected timebase switch to Full record. The 2 s/div partial-record option has been removed until a trustworthy slower clock is verified.

## Build and run

On Debian 12, install the build prerequisites:

```sh
sudo apt install build-essential pkg-config libgtk-4-dev python3
make
./mso19
```

`make` builds the library and CLI, and the GUI when GTK4 development files are detected. To explicitly build the desktop application, run `make gui`. The executables are in the project root; no installation or root privileges are needed to launch them.

### Desktop launcher

From the project root, run `make desktop` as your normal user (no sudo).
The launcher uses the project executable in place, so later builds automatically
appear when launching MSO-19 Linux Edition from your desktop or application menu.
Some desktops require **Allow Launching** on a newly installed desktop shortcut.
If the desktop does not support shortcut icons, use the application menu.
Run `make desktop-remove` to remove the shortcuts and installed icon; the source,
build and saved preferences are not removed.

Connect the instrument using USB, initially with signal leads disconnected. Close other applications accessing the instrument. Select the detected device in the GUI and start acquisition with **Run**. See the [user guide](docs/USER-GUIDE.md) for probe settings, triggering and measurements.

If the serial device cannot be opened, check permissions with `id` and `ls -l /dev/ttyUSB*`. On Debian, membership of the `dialout` group normally permits non-root serial access; log out and back in after an administrator adds your user to that group.

## Command-line tool

```sh
./mso19ctl --help
./mso19ctl list
./mso19ctl info
./mso19ctl status
```

The CLI also supports raw captures and persistent capture statistics. The user guide explains these commands and their limitations.

## Tests

```sh
make test
```

Tests cover the core library, waveform calculations, settings and serial protocol using a simulated instrument. They do not replace physical calibration, GUI checks or hardware testing.

## Documentation

| Document | Purpose |
|---|---|
| [User guide](docs/USER-GUIDE.md) | Operating the oscilloscope and logic analyzer |
| [Protocol reference](docs/protocol.md) | Communications, capture format, registers and bench measurements |
| [Testing](docs/TESTING.md) | Host and physical verification checklist |
| [Roadmap](docs/ROADMAP.md) | Approved remaining work and deferred features |
| [Changelog](CHANGELOG.md) | Version history |
| [Development archive](docs/archive/DEVELOPMENT-NOTES-through-0.3.7.md) | Consolidated historical notes and approved requirements |
| [PIC test generator](testgen/pic16f18446/README.md) | Optional standalone test-signal firmware |

## Repository layout

- `lib/`: native C instrument API and static library.
- `cli/`: command-line diagnostics and capture utility.
- `gui/`: GTK4 application, waveform calculations and settings.
- `tests/`: synthetic and pseudo-terminal integration tests.
- `testgen/`: optional PIC test-signal firmware.
- `docs/`: project documentation.

## License and attribution

Released under the [MIT License](LICENSE). Copyright (c) 2026 Paul Duke. The program is independently implemented from instrument protocol documentation and bench research; see the [protocol reference](docs/protocol.md) for technical sources. Link Instruments and MSO-19.2 identify the supported hardware; this is an independent Linux project, not an official vendor application.
