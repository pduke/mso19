# Changelog

Historical versions are development milestones; entries do not imply all introduced behavior was hardware-validated at the time. Detailed original notes are preserved in the [development archive](docs/archive/DEVELOPMENT-NOTES-through-0.3.7.md).

## 0.3.7 — usable GUI checkpoint

- Native dark GUI observed running on the owner's MSO-19.2.
- Both measurement rows have a protected minimum height; horizontal scrollbar uses GTK overlay behavior like the left sidebar.
- Documentation reorganized into a user guide, test checklist, roadmap, protocol reference and changelog.
- MIT license adopted.
- No driver or acquisition behavior changed in the scrollbar/documentation update.

## 0.3.6 — display and slow clock

- Visible orange horizontal T grab handle, confined A/B/T lines, expanded raw pre-trigger range 3–1020.
- Fixed-width monospace measurement rows with horizontal scrolling; native GTK dark theme.
- Experimental slow clock rates and 1 s/div; 2 s/div explicitly partial. Slow-mode bit managed across rate transitions; acquisition timeout extended with cooperative Stop.
- Exact slow-clock write and cancellation tests passed; physical timing still provisional.

## 0.3.5 — interactive cursors

- Six independent draggable time/voltage lines, A/B arrow fine movement, T-relative measurements.
- Freeze/dim during T adjustments, then acquire with the new position or threshold.
- Live position writes between complete records; no GTK widget access from the acquisition worker.
- Persist view, coupling, cursor positions, manual rate and custom T. Source/pattern changes still require Stop/Run.

## 0.3.4 — compact instrument layout

- Grouped Horizontal, Trigger and Vertical controls on left; MSO/Scope/Digital view buttons.
- Run/Stop keyboard shortcuts; live probe/coupling controls implemented; GUI CSV control hidden.
- Time/div selects Auto rate to fill viewport; owner observed major display improvement.
- Coupling, shortcuts and additional clock accuracy still needed physical verification.

## 0.3.3 — digital pattern triggering

- D7..D0 pattern matching with 0/1/X.
- Digital triggers bypass analog alignment; D0 high and D0 low patterns bench checked.
- Trigger mode/source/pattern/presets persisted.

## 0.3.0–0.3.2

- Intermediate development toward improved trigger and display controls. Original handoff does not establish separate release notes for every version; no claims added.

## 0.2.9 — stabilization margins

- Guarded display/pan around analog stabilization to avoid apparent blank ends. Record margins and Auto rate policy were refined in later versions.

## 0.2.8 — trigger verification

- Hysteresis-qualified analog edge search, common waveform alignment and diagnostics for selected/opposite edges.
- Stabilize option; no wrapping or invented samples.

## 0.2.7 — live trigger and settings

- Live analog level/edge changes between completed records.
- Atomic settings file, device selection by USB serial and saved display controls.

## 0.2.6 — voltage display

- Probe-tip volts/div, display-only view center, input range hint and ADC-rail clipping indication.
- Began DAC characterization for future hardware offset.

## 0.2.5 — live sample clock

- Clock changes at acquisition boundaries with idle checks, no reset/DAC reload.
- Record-specific rate metadata.

## 0.2.4 — GUI stabilization

- Compact controls, stable allocation and reduced unnecessary text updates.
- Terminal diagnostics for first capture and drawing.

## 0.2.3 — timebase and pan

- Ten-division time scale, Full record, viewport pan, Auto/manual rate selection.
- Shared analog and digital bounds without fabricated samples.

## 0.2.2 — measured MSO-19.2 clock

- Corrected default rate to approximately 500 kS/s at clock word 0x03c6 from measured signal timing.
- Added provisional clock choices.

## 0.2.1 — analog trigger controls

- Hardware level and rising/falling selector in GTK4.

## 0.2.0 — first GTK4 interface

- Native display of analog and eight digital channels, Run/Stop, basic measurements and physical probe attenuation.
- Historical GUI CSV capture control (hidden in later versions).

## 0.1.4 — persistent acquisition

- Configured once, then repeated normal/forced capture and streamed statistics.
- Physical REF and AA cell calibration checks.

## 0.1.3 — acquisition sequence correction

- Vendor-described ADC reset, DAC-load strobe, clock and logic threshold setup; improved capture consistency.

## 0.1.2 — DAC characterization

- Raw DAC override and statistics for diagnostic measurements.

## 0.1.1 — initial capture

- Forced acquisition, status polling, synchronized sample decode and CSV.

## 0.1.0 — device communication

- Linux serial device discovery, USB identity/calibration fields and status query.
