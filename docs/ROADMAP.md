# MSO-19 Linux development roadmap (MSO-19.2)

Baseline: v0.3.7 physically observed; v0.3.8 Setup observed by owner; v0.3.10 full-width trace observed by owner; v0.3.11 sidebar reviewed; v0.3.12 muted-sidebar appearance approved by owner; v0.3.14 owner-approved instrument badge; v0.3.15 desktop launcher approved; v0.3.16 Autosetup observed; v0.3.17 MSO centering correction confirmed by owner; v0.3.18 vertical sliders confirmed by owner; v0.3.21 Single capture and basic SPI mode 0 decode with/without active-low chip select confirmed at the bench; v0.3.22 complete I²C read observed; v0.3.23 revised I²C decoder confirmed working by owner. The immediate goal is a dependable oscilloscope and logic analyzer, with documented hardware limits rather than guessed register programming.

## Current baseline

Supported hardware scope: MSO-19.2, tested model 6/revision 0. Original MSO-19 and MSO-19.3 are outside the supported scope unless independently validated. No additional hardware is required for the current milestone.

- Native USB serial library and CLI; calibrated analog and synchronized eight-bit logic acquisition.
- MSO, Scope and Digital views; Auto/Normal/Single; analog edge and digital pattern triggers.
- Live scale, timebase and rate requests; three trigger-position presets and draggable custom T; A/B voltage/time cursors and fine arrows.
- Basic analog measurements; dark GTK theme, overlay scrollbars, persistent settings.

Implemented does not imply independently verified. Current [bench tests](TESTING.md) distinguish completed host checks from hardware checks.

## Priority 1 — Setup dialog and instrument usability

The v0.3.8 Setup candidate implements all six tabs with live settings. Verify on hardware before marking the corresponding items complete; alternate logic thresholds remain deferred pending protocol verification. Owner confirmed the Autosetup centering correction; remaining bench checks are listed below. Maintain the narrow control panel and proper waveform height; use a distinct native GTK design.

- [ ] Colors and Lines: customize analog, D0–D7, grid, background, text and cursor colors/styles. Verify actual lead color mapping; contrast-safe defaults.
- [ ] Logic Analyzer: editable names, reset names, independent display inversion (define raw versus inverted trigger/decoder behavior), logic-family selection only with verified threshold mapping, pulse-width/frequency display modes.
- [ ] Cursors: visibility of individual lines, retained positions, selectable readouts.
- [ ] Measurements: selectable mean/min/max/Vpp/median/frequency/period/cycle count/pulse count/rise/fall time/voltage at vertical A/B; regions entire buffer, A–B, A–T, B–T. Clearly distinguish unavailable measurements.
- [ ] Miscellaneous: trigger-relative versus buffer-relative cursor reference; time versus sample index; show/hide physical sample rate. Native sliders (not rotary knobs).
- [ ] About: version, project identity and optional device information.
- [ ] Extend settings persistence and validation to new options, without silently losing earlier settings.
- [ ] Autosetup: v0.3.16 implements finite search and fresh-record verification; v0.3.17 corrects analog centering with digital fallback; bench-check analog/digital, stopped/running, no-signal, cancel, error recovery, and previous-settings preservation.

## Priority 2 — Complete remaining scope mechanics and verify hardware

- [x] Three vertical sliders: Time/div, V/div and trigger voltage alongside existing precise controls; owner confirmed they work in v0.3.18. Remaining detailed checks are in TESTING.md.
- [ ] Confirm AC/DC behavior, physical probe selection, keyboard shortcuts, all trigger modes and full live trigger-position range. v0.3.20 adds a true never-force wait in Normal and Single; verify delayed bursts, cancellation and repeated reset/arm.
- [ ] Confirm digital match onset/end semantics, input thresholds and all channels.
- [ ] Measure each provisional fast and slow clock against known signal; verify Stop and rate changes at slow rates.
- [ ] Investigate full 2 s/div capture only if a supported 50 S/s clock or another trustworthy acquisition method can be verified; retain the 1 s/div maximum until verified.
- [ ] Review stopped/running/waiting/single-complete indicators; consider single Go/Stop toggle per original agreed spec.
- [ ] Bench-verify v0.3.9 live source, pattern, edge, coupling, rate, trigger mode and position; no manual Stop/Run required in the candidate.

## Priority 3 — Serial protocols (next new features)

Begin with SPI decoding, followed by I²C; retain the remaining physical verification checklist.

- [x] Initial SPI decoding: v0.3.19 implements selectable channels, modes, word size, order, CS and partial/uncertainty indicators. Synthetic tests pass; v0.3.21 owner confirmed a real mode 0, eight-bit, MSB-first 0x76 MOSI/MISO capture with unaligned status without CS and OK with D3 active-low CS.
- [ ] Complete extended SPI bench coverage (other modes, bit orders, word lengths, multiple words, alternate routing and boundary/timing cases). See TESTING.md.
- [x] Initial I²C decoding: v0.3.22 owner observed an actual complete 19-byte 0x68 register read including repeated START, final NACK and STOP, no partial bytes.
- [x] Owner confirmed revised I²C decoder v0.3.23 working at the bench.
- [ ] Extended I²C checks: record exact timing counters and verify alternate mapping, clock stretching and capture boundaries. Full 10-bit address interpretation is not implemented (prefix and raw bytes are identified).
- [ ] SPI and I²C hardware pattern triggers: four eight-bit words with don't-care bits, precise match transitions, independently verified routing/register behavior. Do not confuse software decoder operation with hardware-trigger support.

## Approved but deferred

True hardware vertical offset (and its slider; preserve the software View center control), trigger holdoff (verify actual vendor trigger-to-acquisition delay meaning before implementing), waveform zoom (fit, 1:1, 1:2, 1:5, 1:10; preserve real sample boundaries and units), analog pulse-width triggering (verify width, threshold and modes against protocol), pattern and function generator (including PG GO/output connector modes), FFT spectrum, TDR, digital state list, probe calibration. Hardware offset requires future DAC, calibration and trigger-compensation characterization before implementation. No output programming or calibration writes during the current scope/logic-analyzer development.

## Deliberately excluded

Clear window, proprietary data-file open/save, print, screenshot button, reference-memory overlay. Desktop screen capture and diagnostic CLI CSV remain available by their existing means. No dead buttons for unimplemented functions.

## Release checklist

- [ ] Run host and physical validation; distinguish simulated, observed, and calibrated behavior.
- [ ] Update user guide, protocol notes and changelog with actual behavior.
- [x] Select and add an explicit distribution license with the owner: MIT.
- [ ] Review package/install approach and supported platforms.
- [ ] Commit/push approved checkpoint, staging all changed files from the repository root.

Detailed approved historical design decisions are preserved in the [development archive](archive/DEVELOPMENT-NOTES-through-0.3.7.md).
