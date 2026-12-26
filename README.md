# MSO-19 for Linux

A standalone native Linux application for the Link Instruments MSO-19 mixed-signal oscilloscope and logic analyzer. Written in C with a GTK4 desktop interface, a native instrument library and a diagnostic command-line tool. No Windows, Wine, Sigrok or JAC runtime is required.

**Current version: 0.3.7 (development checkpoint).**

The developer's MSO-19.2 (USB ID `3195:f190`, model 6, revision 0) has been used for physical testing on Debian 12. The v0.3.7 GUI has been built and used at the bench. Other hardware revisions and the slower clock settings require further verification.

## Features

- One analog and eight simultaneous digital channels, with three display modes: MSO, Scope and Digital.
- Calibrated voltage display, selectable physical probe attenuation and adjustable voltage scale and view center.
- Analog edge and eight-bit digital pattern triggering; Auto, Normal and Single modes.
- Automatic and manual sample-rate selection; ten horizontal divisions and record pan.
- Six interactive A/B/T time and voltage cursors, fine adjustment, analog mean/min/max/Vpp/frequency/period/duty measurements.
- Dark GTK theme, compact control panel, scrollable fixed-width readouts, and automatic local settings persistence.
- Native C library, CLI and synthetic/serial-simulator tests.

The current hardware capture has 1024 simultaneous sample records. The 500 kS/s clock has been checked on the test instrument; alternate rates are nominal or provisional. Slow mode and AC coupling are implemented but not yet fully verified. The 2 s/div selection is a partial-record view, not a continuous 20-second capture.

## Build and run

On Debian 12, install the build prerequisites:

```sh
sudo apt install build-essential pkg-config libgtk-4-dev python3
make
./mso19
```

`make` builds the library and CLI, and the GUI when GTK4 development files are detected. To explicitly build the desktop application, run `make gui`. The executables are in the project root; no installation or root privileges are needed to launch them.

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

Released under the [MIT License](LICENSE). Copyright (c) 2026 Paul Duke. The program is independently implemented from instrument protocol documentation and bench research; see the [protocol reference](docs/protocol.md) for technical sources. Link Instruments and MSO-19 identify the supported hardware; this is an independent Linux project, not an official vendor application.
