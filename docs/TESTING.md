# MSO-19 validation checklist

Baseline: v0.3.7 bench-checked; v0.3.12 muted sidebar observed by owner; v0.3.14 badge candidate; Debian 12, model 6/revision 0. Distinguish host simulations, observed physical behavior, and independently measured quantities. Do not mark an entire feature verified merely because a screen displays a plausible result.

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
