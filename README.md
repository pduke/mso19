# MSO-19.2 for Linux

Native Linux software for the Link Instruments MSO-19.2 mixed-signal oscilloscope and logic analyzer, with a GTK4 desktop application, C instrument library and command-line utility.

**Version: 0.3.25 · License: MIT**

## Supported hardware

Tested on Debian 12 with an MSO-19.2, model 6/revision 0 (USB ID `3195:f190`). The original MSO-19, MSO-19.3 and other hardware revisions are unverified. This is independent software, not an official vendor application.

## Features

- One analog input and eight synchronized logic inputs; MSO, Scope and Digital views.
- Calibrated voltage display, 1×/10× probe selection, AC/DC selection, adjustable scale and position.
- Analog edge and digital pattern triggers; Auto, Normal and Single acquisition, adjustable pre-trigger position.
- Automatic/manual sample rates, timebase through 1 s/div, full-record display and pan.
- Draggable A/B/T cursors, analog measurements, configurable colors, channel names and logic annotations.
- Autosetup, live SPI and I²C software decoders, dark GTK interface, resizable controls and saved preferences.
- Native C library, CLI capture/statistics and automated tests.

## Install

The Debian package includes the GUI, command-line utility, application-menu entry, icon and documentation. Open the downloaded `.deb` using your software installer or, from the download directory on an AMD64 Debian 12 system:

```sh
sudo apt install ./mso19_0.3.25-1_amd64.deb
```

Launch **MSO-19.2 for Linux** from the application menu or run `mso19`. Reconnect the instrument after installation. The package includes a device-specific udev rule for an active local desktop session. If serial access still fails, see the permissions instructions below. To uninstall: `sudo apt remove mso19`. Personal settings are retained.

If upgrading from a source-tree desktop launcher, first run `make desktop-remove` in that source directory so the old per-user launcher does not override the installed one. The package itself does not manage personal desktop shortcuts or change user groups.

## Build from source

On Debian or a compatible distribution, install the prerequisites and build from the project root:

```sh
sudo apt install build-essential pkg-config libgtk-4-dev python3
make
./mso19
```

Use `make gui` to build the GTK4 application explicitly. The normal build also produces `libmso19.a` and `mso19ctl`.

For an application-menu and desktop shortcut, run `make desktop` **without sudo**. It launches the executable from the project directory. Some desktops require **Allow Launching**. Use `make desktop-remove` to remove the shortcuts and installed icon without deleting saved settings.

Connect the instrument by USB, close other applications accessing it, select the device in the GUI and press **Run**. Match the software probe factor to the physical probe and use a known safe signal.

If the port cannot be opened, check `ls -l /dev/ttyUSB*` and `id`. On Debian, membership of the `dialout` group normally permits serial access. If needed, run `sudo usermod -aG dialout "$USER"`, then log out and back in.

### Build a Debian package

Run on the intended Debian release and architecture (AMD64 or ARM64):

```sh
sudo apt install dpkg-dev
make clean
make dist
```

The package appears in `dist/`, with version and native architecture in its filename. Dependencies are calculated from the compiled executables. No root privileges are needed to build it. ARM64 packages can also be cross-built on AMD64; hardware verification is required.

For cross-building on AMD64 with an initialized ARM64 Debian sysroot:

```sh
make dist-arm64
# Or build both packages:
make dist-all
```

The default sysroot is `~/Toolchains/arm64-bookworm` (override with `ARM64_SYSROOT`). It must include GTK4 development files, the target Debian package database and `dpkg-shlibdeps`, with ARM64 execution through QEMU/binfmt configured. The host needs `aarch64-linux-gnu-gcc`, its binutils and the normal build tools. Cross-compilation is isolated from the native build; dependency resolution and CLI verification use the target sysroot through sudo/chroot. The package appears in `dist/` with the `_arm64.deb` suffix.

## Command line and tests

Close the GUI before using the CLI on the same device. If installed from a package, use `mso19ctl` without the `./` prefix. `make test` is for source builds.

```sh
./mso19ctl --help
./mso19ctl list
./mso19ctl info
./mso19ctl capture > capture.csv
make test
```

The application records 1024 simultaneous samples. The 500 kS/s clock has been independently measured; other rates remain estimates, especially the experimental slow clocks. AC coupling, all trigger configurations and extended decoder modes require further physical validation.

Software V/div and View center do not change the hardware acquisition range. Hardware vertical offset, trigger holdoff, analog pulse-width and serial-protocol triggers, full 10-bit I²C address interpretation, waveform zoom beyond the current viewport/pan, pattern/function generator, FFT, TDR, digital state list and probe calibration are not implemented. GUI waveform file import/export, printing and reference memory are also not provided; the CLI can export raw CSV.

## Documentation

| Document | Purpose |
|---|---|
| [User guide](docs/USER-GUIDE.md) | Controls, acquisition, measurements, decoding and troubleshooting |
| [Protocol reference](docs/protocol.md) | USB communication, calibration, registers and clock table |
| [C API](lib/mso19.h) | Public instrument-library interface |

## Source layout

- `lib/`: instrument library; `cli/`: command-line utility.
- `gui/`: GTK4 interface, waveforms, decoders and settings.
- `tests/`: synthetic and serial-simulator tests.
- `scripts/`, `packaging/`: desktop launcher and Debian package build.

## License

[MIT License](LICENSE). Copyright © 2026 Paul Duke. Independently implemented from protocol documentation and physical testing. Link Instruments and MSO-19.2 identify the supported hardware.
