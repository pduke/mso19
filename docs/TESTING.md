# MSO-19.2 validation checklist

Baseline: v0.3.7 bench-checked; v0.3.12 muted sidebar observed by owner; v0.3.14 badge observed by owner; v0.3.15 desktop launcher approved; v0.3.16 Autosetup observed; v0.3.17 centering confirmed by owner; v0.3.18 sliders confirmed by owner; Debian 12, model 6/revision 0. Distinguish host simulations, observed physical behavior, and independently measured quantities. Do not mark an entire feature verified merely because a screen displays a plausible result.

All physical bench observations in this document refer to the owner's MSO-19.2 (model 6/revision 0, USB ID `3195:f190`). The original MSO-19, MSO-19.3 and additional hardware revisions remain unverified.

## Host checks

From the repository root:

```sh
make test
make gui
```

The unit, waveform and settings tests exercise USB calibration parsing, sample decoding, measurements, viewport/cursor bounds, rate selection and settings persistence. The pseudo-terminal tests exercise instrument communication, errors, clock changes, live trigger position, cancellation and data capture. The full suite passed for the v0.3.6 candidate; the unit, waveform and settings tests were rerun for v0.3.7. The owner built and ran its GTK4 interface on the real instrument. The documentation consolidation changes no executable behavior.

## Physical evidence so far

| Check | Result |
|---|---|
| Device discovery and identity | USB 3195:f190, model 6/revision 0, serial 000799 |
| Capture | 1024 simultaneous analog/digital samples; idle and ready status observed |
| Analog voltage | REF and 1.686 V AA cell, both polarities; measured ADC slope within approximately 0.24% of the factory coefficient |
| Sample clock | Word 0x03c6: about 499497 S/s, using a 1002 Hz Fluke 179 reading and 498.5 samples per period |
| Digital pattern | D0 high/low patterns observed stable |
| UI | v0.3.7 owner screenshot showed combined view, dark theme, cursor readouts, about 250.6 Hz and 3.3082 Vpp, 49.8% duty |

Analog stabilization was previously less reliable than ordinary hardware triggering for the owner's test signal. Leave it off unless it improves the display; investigate jumps rather than masking them.

## Bench regression procedure

Use a known isolated low-voltage signal, physical attenuation matching the software probe factor, and actual circuit ground. The optional [PIC test generator](../testgen/pic16f18446/README.md) provides suitable square, triangle and sine signals. Never use a displayed range as a hardware input rating. Close other clients before opening the instrument.

- [ ] Confirm device selection, install permissions, Run, Stop and reconnect; hold the last complete record when stopped.
- [ ] Check MSO, Scope and Digital views during acquisition; ensure analog and digital share the time axis and all eight channels are available.
- [ ] Check Auto sample rate, manual override, Full record, pan, scale, view center, and physical probe factor.
- [ ] Check analog rising/falling, Normal/Auto/Single with present and absent edges; distinguish real and forced triggers. Compare stabilization off and on.
- [ ] Check D0 pattern 0, 1 and don't-care bits; exercise actual transitions and all other inputs in turn. Change source, pattern and edge while running.
- [ ] Drag A and B time and voltage lines through their allowed bounds. Confirm the readouts follow the correct axis; align A/B for zero difference. Confirm the arrow buttons and no acquisition pause during A/B drag.
- [ ] Drag vertical T across the plot; drag orange horizontal T throughout analog area. Confirm pause/dim and resume, inactive voltage when digital trigger selected, actual trigger alignment at both edges, and pre-position presets.
- [ ] Check stable text widths, both readout rows visible, horizontal overlay scrollbar and left vertical overlay scrollbar at minimum window size; maximize again.
- [ ] Exit and restart; verify device, view, scales, cursor positions, trigger settings, coupling and manual rate persistence.
- [ ] Check G/g, 0, keypad 0 and F5 shortcuts, including focus in editable fields.
- [ ] Verify AC response and return to DC against known signals; do not infer correct coupling from the UI label.
- [ ] Compare frequency, period and duty with a known square/triangle source. Check ADC clipping and flat/noisy signals; unsupported measurements must not appear authoritative.

## Clock and long-window verification

Repeat the known-frequency edge measurement for every selectable rate; use a much slower reference signal for the slow clocks so it remains well sampled. Record the configured clock word, slow-mode state, measured reference frequency, samples between edges and calculated effective sample rate. See [protocol](protocol.md) for the current clock table.

- [ ] Check transition into and out of slow mode while running.
- [ ] Check 20 ms/div through 500 ms/div and 1 s/div; validate axis units against observed records.
- [ ] Confirm 1 s/div is the longest standard timebase; legacy 2 s/div partial-record preferences migrate to 1 s/div with Auto. At 100 S/s, the complete record spans approximately 10.23 seconds.
- [ ] Stop while waiting for a slow capture, then resume; check Normal and Auto timeout handling.
- [ ] Check scrolling and cursor clipping at extreme positions, including when only part of the record is visible.

Record exact firmware/software revision, board identity, probe factor, signal source and test conditions with each new result. Preserve failures and uncertainties along with successful tests. Historical version-specific test plans are in the [development archive](archive/DEVELOPMENT-NOTES-through-0.3.7.md).


## v0.3.8 Setup validation

- [ ] Build GTK4 GUI with `make gui`. Open/close/reopen Setup while stopped and running; main window remains responsive. Check all six tabs at small window size.
- [ ] Change analog and individual D-channel colors/styles/widths, grid, background, text, A/B/T; check changes in live and held records and reset defaults.
- [ ] Name D0, invert its displayed trace, confirm D0 hardware pattern and raw capture stay unchanged. Reset aliases.
- [ ] Choose width and both frequency modes at a timebase where complete pulses are visible; zoom in, check units and no partial-interval labels.
- [ ] Hide each A/B/T line independently, check hidden lines retain positions and readouts remain separately selectable; show again.
- [ ] Select each metric, select all four regions and move markers while stopped/running. Check V@A/B against the recorded trace, incomplete regions, flat/clipped signals and unresolved transitions.
- [ ] Switch time/sample units and trigger/buffer reference; verify T stays in the same position; hide/show sample rate.
- [ ] Quit/restart, confirm all preferences and previous configuration persist. Confirm device identity and MIT attribution in About.
- [ ] Confirm no regression in trigger behavior, rate changes, waveform display and minimum window scrollbars.

Host tests cover settings round-trip/migration/invalid values, rectangular and triangle regional measurements, insufficient timing resolution, waveform interpolation and digital intervals. GTK4 compilation and visual checks require the target development machine.


## v0.3.9 live controls

- [ ] With the triangle/D0 bench signal and acquisition running, switch analog to digital trigger; change pattern between D0 high and low, change the edge, then switch back to analog. Verify that the frame counter continues, not a manual Stop/Run.
- [ ] Enter an incomplete or invalid pattern. Previous valid source/pattern remains active until a valid pattern is entered. The input and status indicate the error.
- [ ] Change time/div, manual sample rate, trigger-level, trigger position, Auto/Normal/Single, AC/DC, probe factor, view scale, center, Stabilize, and pan while running. Check actual settings on a complete new frame; software attenuation must still match physical probe. Only device selection/Scan remain locked by design; pan is disabled if no excess recorded data exists.
- [ ] While a slow record fills, change to a faster rate or trigger, confirm the previous record stays visible and the worker cancels/validates idle/re-arms without requiring Stop. Check Stop during a slow record as well. A non-idle response after cancel is an error, not a license to reconfigure an armed controller.
- [ ] With Normal waiting for an edge, change display-only Setup preferences and cursor positions; verify immediate repaint even when no new record has arrived.

Host PTY tests exercise the cancel/idle/restart sequence, slow-to-fast clock, digital trigger source/pattern/edge, AC/DC arm words and return to analog; unexpected non-idle cancellation is rejected. Physical behavior is still to be verified.

## v0.3.10 full-width timebase

- [ ] Reproduce the v0.3.9 screenshot: 5 ms/div, manual 250 kS/s, D0 trigger. In v0.3.10 a restored incompatible pair selects Auto; choosing 250 kS/s manually at 5 ms/div switches to Full record (~4.092 ms actual captured span).
- [ ] Choose 5 ms/div again: Auto selects 20 kS/s and fills the 50 ms axis. Choose 1 s/div: Auto selects 100 S/s; wait for the new approximately 10.23-second record and check the 10-second plot.
- [ ] Change timebase and manual rate during a pending capture; check previous record fills the plot using the actual held rate, and its labelled duration differs from the request until the new record arrives.
- [ ] Test Full record with Stabilize on and off and extreme trigger positions; no invented samples or blank sides. Pan is available only where real samples extend beyond the display.
- [ ] Check A/B region measurements and voltage-at-cursor on the full trace.

Host tests exercise all 17 timebase choices and 15 supported clock rates, with pan and stabilization bounds, and legacy settings migration.


## v0.3.11 high-contrast sidebar

- [ ] Confirm all four sections are easy to distinguish at normal and minimum window sizes, including bright headings and borders.
- [ ] Scroll vertically and check every control remains reachable; verify the waveform area and both readout rows remain usable.
- [ ] Change controls while acquiring and open Setup; confirm the sidebar CSS has not affected the scope palette or other windows.

- [x] v0.3.12: owner screenshot and feedback confirm the toned-down colors remain distinguishable without distracting from the waveform.

## v0.3.14 instrument badge

- [ ] Build GUI; inspect the original MSO-19 Linux Edition badge beside the device selector at normal and minimum window sizes. Confirm aspect ratio, readability, normal-sized centered controls, no missing toolbar buttons, and usable plot/readout area. Launch from a different working directory to confirm the resource is embedded.


## v0.3.15 desktop launcher

- [ ] On Debian, run `make desktop` without sudo; launch MSO-19 Linux Edition from the application menu and desktop shortcut. If required, mark the desktop launcher trusted / Allow Launching.
- [ ] Confirm the supplied icon is visible and the existing executable opens. Rebuild and launch again without reinstalling. Check that `make desktop-remove` removes the launchers and installed icon but preserves the project and preferences.

Host installer test passed in an isolated temporary home: both desktop entries
validated with desktop-file-validate; GIO launched a test executable through
a project path containing spaces; icons and launchers were removed correctly;
a disabled desktop directory skipped the desktop shortcut. GTK build and
desktop appearance still require target validation.


## v0.3.16 Autosetup

Use the known 250 Hz triangle/D0 generator with correct physical attenuation.

- [ ] Deliberately misadjust time/div, V/div, center and trigger; use Autosetup
  from Stop and again while running. Expect about 2 ms/div, 1 V/div at 3.3 Vpp,
  Auto rate/mode, centered analog trace, rising-edge midpoint near 1.6 V and
  Pre 50%; the trace should fill the plot.
- [ ] Confirm the accepted settings persist on exit/restart. Check probe factor,
  coupling, view, cursor fractions, annotations and appearance settings are unchanged.
- [ ] Try square/sine at other known frequencies/amplitudes, including slow
  signals; compare against independent measurements.
- [ ] Digital view: D0 then another periodic digital input with analog
  disconnected. Verify selected raw pattern, trace and trigger behavior.
  MSO view: verify fallback when analog is unusable.
- [ ] DC/no signal, noise, irregular edges and safe clipping simulations:
  deadline reached or no suitable periodic signal; previous settings/held trace
  retained. From stopped, return to stopped; from Run, resume previous settings.
- [ ] Cancel during a fast search and slow-rate search; repeat with Stop,
  Normal waiting for trigger and Single mode; verify no stale survey frame
  replaces the held trace and no manual restart on ordinary cancellation.
- [ ] Disconnect safely during a search; verify transport error is surfaced
  and no speculative reconfiguration is attempted after invalid idle status.

Host planner tests cover calibrated triangle/square/sine, negative DC offset,
1x/10x, slow signals, digital fallback/selection, verification rate and
frequency/amplitude checks, DC, noisy/clipped/undersampled and too-short
records. Actual GTK search lifecycle and hardware trigger alignment need
target validation.

Full `make test` passed for v0.3.16, including the autosetup planner and existing
PTY transport cancellation/idle verification, live rate and source changes.
The planner also passed an undefined-behavior sanitizer run. GTK4 headers
were unavailable on the host, so these are not GUI or physical verification.


## v0.3.17 MSO Autosetup centering

Owner observed v0.3.16 select 2 ms/div and Auto 50 kS/s with digital pattern
trigger, correctly capturing a roughly 3.3 Vpp triangle, but retaining the
prior 4.57 V analog view center (off-screen lower peaks).

- [ ] In MSO view, deliberately put the analog waveform below the plot
  (e.g. center +4.57 V) then above it; press Autosetup each time. Expect
  about 1.5–1.6 V center and 1 V/div whether analog or digital triggers.
- [ ] Confirm the digital pattern and inactive analog trigger voltage remain
  appropriate if a digital candidate wins. Digital-only Autosetup must not
  change analog display/threshold settings.
- [ ] If the analog channel is clipped, flat or below useful resolution,
  preserve the analog display rather than falsely claiming a calibrated fit.

The regression generates the early-digital/late-analog 250 Hz survey frame,
verifies the selected digital capture, fits the actual analog trace, checks
both directions and confirms the trigger/timebase are unmodified.


## v0.3.18 vertical sliders

- [ ] In MSO view, verify the native sliders are visible, comfortably
  adjustable, and do not crop the numerical controls. Check minimum size,
  sidebar scrolling, maximum size and both readout rows.
- [ ] Drag Time/div between 10 µs/div and 1 s/div, including the Full record
  detent. The dropdown follows, standard choices select Auto rate, and the
  waveform remains full-width. Try incompatible manual rate and verify Full
  record selection moves the slider.
- [ ] Drag V/div through all twelve steps; the dropdown follows and the trace
  rescales without changing ADC calibration. Change both dropdowns directly;
  respective sliders follow. Check keyboard adjustment and persistence.
- [ ] Move trigger slider up/down while running, adjust precise spin value,
  drag plot T-voltage, and test 1x/10x selection with matched physical probe.
  Slider/entry agree and the calibrated range changes with the probe.
- [ ] Autosetup locks sliders during search. Accepted settings move all three;
  Cancel retains previous settings and slider positions. Test Stop/Run and
  exit/restart. Verify digital trigger keeps analog trigger level inactive.
- [ ] Confirm no new hardware offset control or calibration writes.

Core unit, waveform, settings and autosetup regression tests passed. GTK4
headers are unavailable in the host environment; visual and widget-behavior
checks are on the owner's Debian machine.

Owner reported that the three sliders work in v0.3.18. The detailed checks above remain to be completed individually; no additional hardware validation is implied.


## v0.3.19 SPI decoder

Host synthetic tests: all four modes, both bit orders and CS polarities,
one-way and full-duplex data, arbitrary channel mapping, 1/8/32-bit words,
consecutive words under one CS, distinct CS assertions, ignored idle clocks,
partial beginning/end, absent CS, same-sample transitions and insufficient
clock resolution. Persistence tests cover the new configuration fields,
defaults from older files and invalid values. The owner built v0.3.21 and
confirmed initial end-to-end SPI operation as documented below; remaining
bench tests are still needed.

Bench checklist:

- [ ] Build the GUI and open SPI while stopped and while running. Verify
  the main instrument remains operable, closing/reopening retains settings,
  and the decoder shows the held record after Stop.
- [ ] Use a known low-voltage SPI source with common ground and distinct
  SCLK/MOSI/MISO/CS connections. Start with a slow clock, mode 0, eight bits,
  MSB first, active-low CS and known asymmetric words (e.g. MOSI 0x96;
  MISO 0x53). Set the capture rate to at least ten times the SPI clock,
  and ensure the CS assertion appears in the record. Confirm exact values.
- [ ] Exercise modes 1–3, LSB first, alternate word length, missing MISO,
  active-high CS, multiple words and transactions.
- [ ] Pan or change display modes; decoder should still refer to the complete
  actual record. Confirm Setup channel inversion does not alter raw decode.
- [ ] Capture mid-transaction, omit CS, or reduce sample rate. Confirm warning
  flags and boundary notices rather than fabricated complete values. A lack
  of a warning does not prove the sample rate is adequate.
- [ ] Confirm settings survive restarting, and Autosetup does not expose
  the private survey frames to the SPI decoder.


## v0.3.20 Normal/Single and reset

- [ ] With a slow known clock on digital D0, set Single and digital pattern
  XXXXXXX1, Rising edge. Arm with no transitions for several seconds, then
  initiate the clock. Confirm the first valid capture holds and the status
  reads Single capture complete. Repeat several times, noting any exact
  post-reset status byte.
- [ ] Check Stop when no trigger arrives and live settings changes in Normal.
  Check Auto still produces forced captures if no trigger arrives.
- [ ] Check slow-clock post-trigger fill completes with accurate time units.
  Check a real SPI burst at a sample rate at least ten times its clock.
- [ ] Confirm a reset error fails safely; power-cycle and retest if it persists.

PTY tests exercise transient and persistent reset states, malformed reset
reply, a never-force wait longer than the old timeout, cancel while armed,
transport timeout, and post-trigger fill timeout. Single was observed at the
bench in v0.3.21; Normal, cancellation and extended timing tests remain.


## v0.3.21 pending-ready recovery

- [ ] Reproduce repeated Run after the prior observed 0x36 post-reset
  error without unplugging, and verify that the next armed capture is
  new, not a previously retained record.
- [ ] Repeat Single and Auto with a known signal, including Stop while
  waiting for a trigger. Verify old buffers are not displayed as fresh
  captures. If recovery still fails, retain the new stage/status diagnostic.

PTY coverage: valid initial-ready, valid post-reset-ready, still-ready
after consuming the old buffer (FSM reset then idle), persistent ready
after reset (fail with no configure/arm), malformed old buffer (fail
without configuration). New capture contains deliberately different
samples from the discarded record.


### Owner-confirmed SPI bench result — December 27, 2026

Hardware: MSO-19.2 model 6/revision 0, S/N 000799, GTK4 GUI v0.3.21 on
owner's Debian i5. Screenshots show Single capture complete, Digital view,
20 µs/div, nominal 1 MS/s, raw D0 clock, D1 MOSI, D2 MISO, mode 0
(rising edge, idle low), MSB first, eight bits per word.

- [x] First record: eight clock pulses. Manual inspection of both digital
  data traces gives 01110110 (0x76). With chip select set to None, the SPI
  window displayed both 0x76 values, eight bits, and unaligned status
  (correct because byte alignment was not independently framed).
- [x] Second Single record: D3 transitions from high to low before the
  first clock pulse, confirming a changed real capture. Initially the
  decoder still reported unaligned with CS None. Selecting D3 active-low
  on the held record produced OK, confirmed by the owner.
- [x] Held record re-decoding worked without a new acquisition.
- The screenshots report minimum half-cycle of four samples, no observed
  timing warning, and nominal 1 MS/s. Approximately 125 kHz clock is
  inferred from the trace, not independently measured; the sampling
  density is below the recommended ten samples per clock cycle.
- The prior repeated 0x36 startup error did not recur in the successful
  screenshots. The owner did not explicitly confirm whether an intervening
  power-cycle occurred, so automatic recovery without a power-cycle
  remains an open bench check.
- Only the above mode 0 case is physically confirmed. Other settings and
  independent full-duplex words remain in the extended checklist.


## v0.3.22 I²C decoder

Host tests construct synchronous digital records for a combined write and
repeated-START read, multiple independent transactions, address and data
ACK/NACK, initial mid-transaction followed by a real START, missing STOP,
partial bit/byte/ACK, STOP and restart setup phases, 10-bit raw prefix,
alternate channels, clock stretching, coincident edges, undersampling,
invalid mappings and maximum-sized records. Settings defaults, old-file
compatibility, invalid fields and save/reload are checked.

Physical checklist:

- [ ] Build GTK4 and open I²C in MSO, Digital and Scope modes; confirm that
  the instrument controls still work, live capture refreshes, and held
  records re-decode after channel changes.
- [ ] Use a known 7-bit-address device on a suitable low-voltage bus with
  common ground. For SCL=D0, SDA=D1 start with approximately 100 kHz or slower,
  sample at least 10 times the clock, and trigger on the initial START via
  digital pattern XXXXXX01 (rising match). Confirm correct address, R/W,
  ACK, payload and STOP. Raw 0xD0/0xD1 correspond to address 0x68 W/R.
- [ ] Capture register pointer write followed by repeated START and a read;
  confirm both addresses/directions, returned data and terminal NACK.
- [ ] Verify multiple transactions, stretched clock, alternative channel
  assignment, absent START, truncated capture and visible timing warnings.
- [ ] Verify decoder settings persist, SPI remains operational and private
  Autosetup survey data are not displayed as I²C records.

No I²C hardware pattern triggering is implemented in this candidate.


### v0.3.22 owner-confirmed I²C bench result — December 27, 2026

Owner screenshots show the GUI built on the i5 and decoded an RTC-style
combined register read from raw D0=SCL, D1=SDA. The first capture at nominal
1 MS/s showed 0x68 Write ACK, register 0x00 ACK, repeated START, 0x68 Read ACK
and initial BCD values 0x18, 0x37, 0x12; the 1024-sample record ended before STOP.

After moving the trigger near the left edge and using 200 µs/div / Auto
(nominal 500 kS/s), the second screenshot showed one transaction, one repeated
START, one STOP, 19 full bytes, one NACK, zero partial words and no open
transaction at capture end. The visible address/register/direction sequence
matched the first capture; returned data began 0x01, 0x41, 0x12, 0x07, 0x27,
0x12 (BCD time/date register pattern). The decoder marked 19 bytes timing
uncertain and minimum half-cycle two samples. This is initial physical
validation of framing and decoding, not proof of resolution of every edge
or independent comparison of every returned byte.

### v0.3.23 timing diagnostics

- [x] Synthetic regression of a 19-byte combined read, final NACK and STOP,
  five observed samples per clock cycle, minimum half-cycle two samples,
  and data setup coincident with falling SCL: correct decoded values, zero
  rising-edge timing warnings, reported falling-edge advisory/low margin.
- [x] Isolated simultaneous rising SCL/SDA transition remains flagged even
  with well-resolved clock phases; previous truncation, one-sample phases
  and unframed cases still pass.
- [x] Owner built and ran v0.3.23 on the same bench hardware and confirmed the revised I²C decoder works after opening the I²C rather than SPI window.
- [ ] Record exact new timing counters and byte values; increase sample rate or shorten the transaction if needed to verify all data at adequate resolution. The owner did not supply a screenshot of the revised I²C diagnostics, so numerical post-fix results are not asserted.

All host regression tests and dedicated I²C sanitizer checks passed. Owner approved v0.3.23 as the working serial-decoder checkpoint. Hardware SPI/I²C pattern triggers and extended physical validation remain separate work.
