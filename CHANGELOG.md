# Changelog

Historical versions are development milestones; entries do not imply all introduced behavior was hardware-validated at the time. Detailed original notes are preserved in the [development archive](docs/archive/DEVELOPMENT-NOTES-through-0.3.7.md).

## 0.3.23 — distinguish I²C setup and sampling-edge timing

- v0.3.22 owner demonstrated a complete RTC-style I²C transaction at nominal 500 kS/s: START, address 0x68 Write ACK, register 0x00 ACK, repeated START, address 0x68 Read ACK, 16 read bytes ending in NACK, STOP, zero partial bytes. The first data bytes 0x01, 0x41, 0x12 match BCD 12:41:01. All 19 bytes were flagged timing? by the conservative coincident-edge check.
- Distinguish SDA changes in the falling SCL sample interval (setup activity, ordering unresolved; count as an advisory) from changes at the rising sampling edge (real sampled-bit/framing ambiguity; retain transaction timing warning). Never infer a START/STOP when SCL and SDA change in the same sample interval.
- Separately display measured minimum observed clock-period samples, half-cycle samples, rising-edge coincidences, short half-cycles and falling-edge advisories. Label fewer than ten samples per observed cycle as low margin; clean rows do not prove the absence of aliasing or missed transitions.
- Add a synthetic 19-byte combined read matching the observed transaction structure and five samples per clock cycle, with falling-edge setup transitions, and an isolated rising-edge ambiguity regression. Decoder, sanitizer and full host regression tests passed. No acquisition, SPI or hardware-register changes.
- Owner built and tested v0.3.23 and confirmed the revised I²C window works, approving the serial-decoder checkpoint. Exact post-fix timing counters and extended configuration coverage are still to be recorded.
- Documentation clarifies supported hardware as MSO-19.2 (tested model 6/revision 0). Original MSO-19 and MSO-19.3 are not claimed as supported. Repository, executable and application branding remain unchanged.

## 0.3.22 — I²C decoder test candidate

- Add independent modeless I²C viewer alongside SPI. Decode the actual displayed 1024-sample record, in any waveform view, live or held; exclude private Autosetup survey records. Persist selectable raw SCL/SDA channels (default D0/D1).
- Display observed START, repeated START, STOP, 7-bit addresses, read/write direction, raw data bytes, ACK/NACK, transaction/sample/time and status. Identify 10-bit prefixes without claiming full 10-bit address reconstruction.
- Wait for a real START before interpreting bytes; resynchronize at the next START. Distinguish the SCL-high preparation for a repeated START/STOP from a clocked bit. Mark partial words, open capture boundaries, coincident SDA/SCL transitions and visibly inadequate sample resolution. No cross-record stitching.
- Support variable clock phase lengths and clock stretching without inferring missing transitions. Expose no I²C hardware trigger or output-register changes; existing acquisition and SPI code are retained.
- Synthetic I²C and settings tests passed; GTK4 compilation and physical I²C verification remain to be performed on the owner's instrument.

## 0.3.21 — recover a pending data-ready state

- Owner reproduced the startup error on every Run and reported post-reset status 0x36 (ADC enabled, data ready). Merely waiting for idle is not sufficient if the previous buffer or ready flag is retained.
- If startup or post-ADC-reset status reports valid data ready, read exactly one old 3072-byte buffer and verify its framing. Discard it without displaying it as a new capture. Check idle; if the ready flag remains, issue the existing controller-reset/ADC-enable sequence used by Stop, then wait for verified idle.
- Fail safely on malformed or incomplete data, unexpected controller states or persistent non-idle after the reset. Do not loop indefinitely or write new acquisition configuration before idle. No new hardware register operations.
- Add PTY regressions for initial/post-reset ready, retained ready after reading, persistent ready and malformed stale data. All host tests passed.
- Owner built v0.3.21 and demonstrated multiple new Single captures, including a changed D3 waveform after connecting chip select. SPI mode 0, eight bits, MSB first, D0/D1/D2 clock/data decoded 0x76 on both MOSI/MISO. With CS None the decoder correctly reported unaligned; with D3 active-low the owner confirmed OK. This is the initial SPI bench checkpoint, not exhaustive validation. Whether recovery occurred without a USB power-cycle was not explicitly reported.

## 0.3.20 — true Normal/Single trigger wait and reset diagnostics

- Owner observed intermittent Single captures while testing the SPI clock and a post-reset protocol error. Previously the GUI used Auto acquisition internally for all modes, forcing after 50 ms and discarding forced frames in Normal/Single. Those re-arm gaps could miss a burst.
- Introduce a separate prepared hardware-trigger wait that never issues the force command. Normal repeats; Single stops on an accepted capture; both stay armed until a trigger, Stop or a settings change. Keep serial transaction deadlines and bound post-trigger buffer fill. Auto and CLI forced-capture behavior are retained.
- After startup reset, poll recognizable controller states for up to 500 ms before rejecting persistent non-idle status. Continue only after observed idle; reject malformed replies without further configuration. Include the actual post-reset status byte in the GUI error when available.
- SPI decoding is unchanged. Host transport simulation and physical hardware validation are separate; no new undocumented register programming.

## 0.3.19 — SPI decoder test candidate

- Add a modeless SPI window decoding the actual displayed 1024-sample record, independent of the chosen waveform display mode. Updates on accepted live records, permits inspection while stopped, and excludes private Autosetup survey captures.
- Independently assign raw D0–D7 to SCLK, MOSI, MISO and optional chip select; MOSI or MISO may be absent. All four SPI modes, 1–32-bit words, MSB/LSB first, either CS polarity. Save decoder choices in the existing settings file; no hardware reconfiguration.
- Show transaction/word sample position, buffer-relative time, actual bit count, MOSI/MISO hexadecimal and status. Flag partial words, unknown alignment on capture entry or absent CS, simultaneous edges and visibly undersampled clock. Aliasing cannot be excluded from sampled data.
- Host synthetic SPI and settings regressions passed. GTK4 build and physical SPI capture still require bench verification. No hardware SPI trigger register changes or test-generator firmware changes.

## 0.3.18 — vertical instrument sliders

- Add native vertical Time/div, V/div and trigger-level sliders alongside existing numerical controls. Keep standard 1/2/5 detents and Full record, exact trigger entry, and existing horizontal pan/View center.
- Time/div and V/div share their existing dropdown selections. The trigger slider shares its calibrated spin-button adjustment, including range changes with probe/device selection. Autosetup and saved settings synchronize controls in both directions; sliders are locked with the instrument controls during Autosetup.
- Use each section's existing height, with a narrow color-matched slider column and high-contrast handles. No acquisition or register changes. True hardware vertical offset and its slider deferred at owner request.
- Core host tests passed; owner built/ran v0.3.18 and confirmed the sliders work. Detailed minimum-window and other bench checks remain.
- Owner deferred true hardware offset, trigger holdoff, waveform zoom and analog pulse-width triggering. Next new feature: SPI decoding, then I²C.

## 0.3.17 — Autosetup analog centering in MSO view

- Fit analog V/div and center from the verified capture independently of trigger source. Digital fallback no longer leaves a usable analog waveform off-screen; retain the selected digital trigger and inactive analog threshold.
- Digital-only view still leaves analog settings alone; flat, clipped or insufficiently resolved analog data are not treated as usable amplitude.
- Added regression reproducing a 250 Hz D0 trigger qualifying at the faster survey clock before the analog triangle; verify upward and downward display recovery and trigger preservation. Owner confirmed the centering correction.

## 0.3.16 — Autosetup test candidate

- One-click finite search of supported clocks while stopped or running, with visible progress and Cancel. Analog preference in MSO/Scope and raw digital-bit support in MSO/Digital.
- Detect repeatable, resolved periods; choose a standard timebase / Auto rate for about four cycles and a calibrated display scale/center/analog midpoint or one-bit digital pattern. Verify a fresh capture at the proposed settings before accepting.
- Successful search enters continuous Auto mode, rising edge, centered trigger/pan and Stabilize off. Preserve selected view, attenuation, coupling, cursor/measurement and appearance preferences. Digital-only results retain analog voltage settings.
- Retain held record and normal requested settings throughout search; cancellation, timeout or no suitable periodic waveform leaves previous settings intact. If stopped before a failed or canceled search, stop again. Use the existing serial worker and verified idle/cancel path, not speculative register writes.
- Host planner and transport regression checks passed. Owner ran Autosetup on the 250 Hz triangle/D0 test; correct timebase but a digital-trigger result retained the old analog center, prompting v0.3.17.

## 0.3.15 — desktop launcher

- Add the supplied analog/digital graticule icon, preserving its proportions as a 256 × 256 PNG.
- `make desktop` builds the GUI and installs a per-user application-menu and desktop launcher pointing to the current project executable. `make desktop-remove` removes the launchers and installed icon.
- Match the launcher ID and window icon to the GTK application ID. No instrument behavior changes. Host launcher checks passed; owner approved the installed desktop launcher.

## 0.3.14 — full instrument badge

- Replace the miniature logo with the owner's supplied MSO-19 Linux Edition graphic, proportionally scaled to 192 × 60 logical pixels, using a high-resolution PNG embedded via a GLib resource.
- Center existing toolbar controls vertically; no extra row or acquisition/settings changes. Owner screenshot and feedback confirm the badge fits the maximized toolbar; minimum window check pending.

## 0.3.13 — instrument logo

- Add a compact original mixed-signal logo at the upper left of the device toolbar: gold analog sine and green logic trace on a dark graticule.
- Native Cairo drawing, no external image dependencies, no extra toolbar row, and no acquisition or settings changes. Visual check pending.

## 0.3.12 — muted sidebar colors

- Keep bold full-width section headers, using muted gray, blue, amber and green with high-contrast light lettering.
- Soften the matching borders to 2 pixels and reduced-brightness colors. Preserve layout, readable labels and dark controls; owner screenshot and feedback confirm the revised appearance.

## 0.3.11 — high-contrast sidebar

- Full-width bold silver, blue, amber and green headings for Run/Cursors, Horizontal, Trigger and Vertical.
- Prominent matching 3-pixel outlines, brighter labels and compact spacing. Keep the dark control backgrounds and existing scroll behavior.
- No acquisition, viewport, waveform palette or settings changes. Visual validation pending.

## 0.3.10 — full-width timebase

- Restore full-width operation even when an incompatible manual sample rate was selected: selecting a standard Time/div uses Auto; a manual rate that cannot cover it selects Full record.
- Old incompatible saved pairs restore with Auto. Pending rate changes keep the actual held record filling the plot with accurate axis units.
- Clamp analog stabilization to the real record, including Full record. Preserve 1 s/div; remove the incomplete 2 s/div view until a slower clock is verified. Migrate saved 2 s/div to 1 s/div with Auto.
- Host viewport tests cover every clock/timebase combination. No acquisition-register changes; GTK4 build and physical validation pending.

## 0.3.9 — live instrument controls test candidate

- Enable trigger source, digital pattern and edge adjustments during acquisition. Invalid pattern input retains the last valid trigger source and pattern.
- Coalesce requested capture configuration; cancel a pending record when a hardware setting changes, verify idle, then reconfigure and re-arm. Keep last completed waveform until a matching new frame arrives.
- Display-only timebase/pan/stabilization and Setup remain responsive even without new captures; actual recorded rate determines the viewport.
- PTY tests cover cancel/reuse, digital/analog source transitions, clock and AC/DC arm words. GTK4/physical validation pending.

## 0.3.8 — Setup test candidate

- Separate live GTK4 Setup window: Colors and Lines, Logic Analyzer, Cursors, Measurements, Miscellaneous and About.
- Per-element colors, trace/cursor/grid widths and styles, digital aliases and display-only inversion, pulse-width and period-frequency annotations.
- Selectable cursor lines and readout groups, selectable region measurements with median, cycle and pulse counts, rise/fall estimates and waveform voltage at A/B.
- Buffer-relative or trigger-relative horizontal reference, sample-index display and sample-rate visibility.
- Backward-compatible settings additions. No acquisition-register changes; alternate logic families remain disabled. GUI build and physical validation pending.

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
