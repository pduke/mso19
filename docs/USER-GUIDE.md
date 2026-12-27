# MSO-19.2 for Linux — User guide

Applies to v0.3.23, the bench-tested SPI and I²C development checkpoint. New live hardware transitions and Autosetup await complete bench validation. See the [roadmap](ROADMAP.md) for remaining work.

## 1. Getting started

The supported model is the Link Instruments MSO-19.2, tested on model 6/revision 0 (USB ID `3195:f190`). The original MSO-19 and MSO-19.3 are unverified and outside the supported hardware scope. The application retains the MSO-19 Linux Edition branding.

Build using the instructions in [README](../README.md). Connect the instrument via USB, close any other MSO client and launch:

```sh
./mso19
```

Alternatively, run `make desktop` once from the project root to install the MSO-19 Linux Edition desktop and application-menu launcher (no sudo). Rebuilding the GUI updates the executable that launcher opens.

The device selector shows detected instruments matching the supported USB identification. Detection alone does not establish compatibility with untested hardware. **Scan** refreshes the list. Choose the correct instrument and connect a known low-voltage test signal using the appropriate physical probe and circuit ground. Consult the instrument's own input specifications; the displayed scale is a measurement range, not an electrical protection rating. Do not connect unknown or hazardous voltages.

Select the software probe factor to match the actual probe (1× or 10×). Changing a software factor does not provide physical attenuation. Set a useful V/div and view center, begin with **Auto** sample rate and trigger mode, and press **Run**. Choose **Stop** to hold the displayed record.

### Example: the development bench signal

The existing PIC16F18446 test generator provides an approximately 250 Hz triangle on analog DAC output and a synchronized square wave on D0. See the [test generator guide](../testgen/pic16f18446/README.md) for the physical setup. If the generator is already running, there is no need to reprogram it.

Suggested initial GUI settings for this known 0–3.3 V signal, with the physical 10× probe already connected:

| Control | Starting value |
|---|---|
| Display | MSO |
| Probe | 10× |
| Coupling | DC |
| V/div | 500 mV or 1 V |
| View center | Approximately +1.6 V |
| Time/div | 1 ms/div |
| Sample rate | Auto |
| Trigger source | Analog edge |
| Edge | Rising |
| Trigger level | Approximately +1.6 V |
| Trigger mode | Auto |
| Trigger position | Pre 50% |

Expect about two to three triangle periods across a 10 ms-wide plot. The 10-bit acquisition data and the PIC's 5-bit DAC can make individual steps visible. A trial current waveform screenshot from the owner's v0.3.7 build reported 250.6 Hz, 3.3082 Vpp and 49.8% duty; this is a functional example, not a traceable calibration.

### Autosetup

Press **Autosetup** in the top toolbar either while stopped or during acquisition.
It searches the supported sample clocks from fast to slow for a repeatable,
adequately sampled periodic signal. The status line shows search/verification
progress. It uses a separate temporary acquisition request, so the previous
trace and settings remain visible until a candidate passes a fresh-record
check. **Cancel** retains the previous run/stop state and settings; **Stop**
cancels and stops. Acquisition settings are temporarily locked during the search.

In Scope view, only the analog channel is considered; in MSO view, analog is
preferred at each clock, with a periodic raw digital input as fallback. In
Digital view it examines D0–D7. Successful Autosetup:

- Selects a standard Time/div and Auto sample rate to show about four periods.
- For analog, chooses a V/div with headroom, centers the display and selects
  the signal midpoint as rising-edge trigger level.
- For digital, selects the first suitable periodic raw input and its one-bit
  high-level pattern. In MSO view, fit V/div and center to usable analog
  samples from the verified record even with a digital trigger; retain the
  inactive analog threshold. In Digital-only view, leave analog settings unchanged.
- Selects Auto trigger mode, rising edge, Pre 50%, centered pan and Stabilize
  off. Acquisition continues running. A hardware trigger that was not observed
  in the verification frame is explicitly reported, not claimed as confirmed.

Probe factor, AC/DC selection, view mode, cursors and Setup preferences are
preserved. V/div and View center are display controls, not hardware gain or
offset or protection. The search does not perform undocumented register or
calibration writes. Check the physical probe and input rating before measuring.

A typical repetitive waveform is found quickly. DC, insufficient amplitude,
clipping, noise, irregular/pulse-only signals and poorly resolved periods may
not qualify; no-signal searches can take several seconds because of the slow
clocks. The search has a 60-second deadline (an ongoing transport transaction
may need its existing cancellation/timeout to finish). A canceled, timed-out,
or unsuccessful Autosetup retains the previous settings and held trace; if
initially stopped it returns to stopped. A transport error may require the
usual Stop/Run or power-cycle recovery. All rate/frequency values remain
estimates at provisional clocks; verification reduces, but cannot eliminate,
sampling and aliasing errors.

### Quick vertical sliders

The Horizontal, Trigger and Vertical sections each have a narrow slider next
to the existing controls. Move the slider or use the dropdown/voltage entry;
the other control follows immediately. Sliders change the same settings and
use the same live acquisition behavior as the existing controls.

- **Horizontal:** up = longer Time/div, down = shorter; each mark is a
  standard selectable Time/div. The bottom detent selects Full record.
  A standard Time/div switches the sample rate to Auto as before.
- **Trigger:** up raises the voltage threshold, down lowers it. The slider
  shares the calibrated voltage range with the numerical entry, including
  probe scaling. The analog level is inactive when digital triggering.
- **Vertical:** up = more V/div (smaller displayed waveform), down = greater
  display sensitivity. View center remains its separate numeric control.

All three remain adjustable while ordinary acquisition runs. Autosetup
temporarily locks them, then updates their positions along with the accepted
settings. No extra saved slider preferences or hardware gain/offset settings
are introduced.

## 2. Display and acquisition

The MSO-19 Linux Edition badge at the left of the top toolbar is decorative, not a live waveform or a control. The toolbar selects one of three views:

| View | Description |
|---|---|
| MSO | Analog waveform above eight synchronized logic channels |
| Scope | Analog waveform across the full plotting area |
| Digital | Eight logic channels on the common time axis |

Changing view does not require stopping acquisition. **Run** repeatedly acquires records; **Stop** holds the previous complete record. Keyboard shortcuts G/g, 0 (including keypad 0), and F5 toggle Run/Stop when not editing a field. These shortcuts are implemented, but their complete physical GUI test remains on the checklist.

The status line reports the frame number, effective sample-rate setting, frame rate, hardware trigger type and pending changes when applicable. When a new configuration is pending, the previous valid frame may remain visible. A forced capture is not evidence that a real external edge has triggered.

The control panel scrolls vertically in small windows. Bold full-width headers with muted color fills, light text and matching outlines distinguish Run/Cursors (gray), Horizontal (blue), Trigger (amber) and Vertical (green). Both measurement rows scroll together horizontally at the top; the overlay scrollbars expand on hover. The plot is designed to keep as much useful area as possible.

## 3. Horizontal controls

**Time/div** sets the interval per horizontal division. There are ten divisions on the plot. **Full record** displays the captured record's complete time span. Selecting a standard Time/div automatically selects Auto sample rate. Full record retains the selected rate.

**Sample rate** may be manually overridden. If the selected rate is too fast to cover the entire chosen timebase, the UI selects Full record and displays the actual record duration across all ten divisions. Selecting a standard timebase again restores Auto. An incompatible saved pair from an older release restores the timebase with Auto. Auto chooses the fastest available setting that aims to cover the selected time window with the 1024 samples. Clock changes are serialized between completed captures. The visible axis uses the record's actual selected rate, not a requested rate that has not yet arrived.

The **Position** slider pans a viewport over the available record and is disabled when there is no extra record to pan. This is display pan, not the vertical T trigger-position control.

Common longer settings:

| Time/div | Full display span | Notes |
|---|---:|---|
| 5 ms | 50 ms | The owner observed 20 kS/s estimated in Auto |
| 10 ms | 100 ms | Fast-mode clock estimate |
| 20–500 ms | 0.2–5 s | Experimental slow-clock settings |
| 1 s | 10 s | Approximately 100 S/s estimated, 10.23 s record |

The nominal 500 kS/s clock was bench checked at approximately 499.5 kS/s. Other rates have varying levels of verification; the new slow-clock estimates have not been physically timed. Use a suitable known slow signal for these settings; fast signals can alias. The former partial 2 s/div option is removed: a true 20-second record needs a verified rate of approximately 50 S/s or another trustworthy acquisition method. Old preferences selecting 2 s/div migrate to 1 s/div with Auto.

Changing Time/div, pan or Stabilize updates the displayed viewport immediately using the actual captured sample rate. The timebase also requests the next acquisition rate. If the old captured record is shorter than the newly requested timebase, the plot shows the full held record at its actual time scale until the new record arrives; the display labels the held and requested durations. Stabilize cannot translate a viewport beyond the captured record, even at Full record. The renderer neither repeats nor extrapolates samples.

## 4. Vertical controls

- **V/div**: voltage per division at the actual probe tip, with eight analog vertical divisions.
- **View center (V)**: displayed voltage at the plot's midpoint; this is software pan, not a change in the hardware acquisition offset.
- **Zero**: return view center to 0 V.
- **Probe**: 1× or 10×, matching the actual probe attenuation.
- **Coupling**: DC or AC. The AC/DC selector requests the instrument coupling bit. DC capture has bench precedent; AC behavior and live probe changes still require independent verification. Switch physical probe attenuation with acquisition stopped for a conservative repeatable measurement.

ADC rail clipping is reported on the display. Moving the trace or changing V/div cannot recover saturated samples. True hardware vertical offset is deferred; View center remains a software display adjustment.

## 5. Triggers

### Trigger modes

- **Auto** continuously acquires records. It gives normal triggers a chance, then uses a forced capture when necessary.
- **Normal** waits for a hardware trigger without forcing, then re-arms after each accepted capture.
- **Single** waits for a hardware trigger without forcing, then stops and holds the first accepted capture. The status line reports Single capture complete.

In v0.3.20, Normal/Single remain armed even if no edge arrives for a long time.
Stop or changes to acquisition settings can cancel the wait. Transport failures
and a stalled post-trigger record still have deadlines. Actual hardware behavior
remains part of bench verification. A valid pending data-ready status (0x36) on Run now causes the old
record to be consumed and discarded, with idle checked before arming.
After a persistent reset/recovery error, note the displayed status byte,
power-cycle the instrument, and try again.

For an intermittent SPI clock on D0, select Digital display, Digital pattern,
`XXXXXXX1`, Rising edge, Single and a suitable short time/div. Press Run,
wait for the initial instrument setup and the waiting-for-trigger status,
then generate the burst. For an approximately 250 Hz clock, 1 ms/div (Auto
rate) is a useful start. Faster clocks require faster sampling. At 200 ms/div,
the nominal 500 S/s rate cannot resolve a 250 Hz clock reliably and is much too
slow for typical faster SPI clocks.

### Analog edge

Choose **Analog edge**, Rising or Falling, and a threshold within the signal's amplitude. The Level (V) control and orange horizontal T marker represent the requested trigger voltage.

**Stabilize** searches each acquired analog record for the selected threshold crossing and can align both traces to it. Disable it to see raw positioning if the display jumps or the crossing is uncertain. Digital triggering bypasses analog alignment.

### Digital pattern

Trigger source, pattern and edge can be changed while running. Invalid or incomplete pattern edits retain the last valid source/pattern until corrected. **Digital pattern** uses eight characters, from D7 at the left to D0 at the right.

| Character | Meaning |
|---|---|
| 0 | Low |
| 1 | High |
| X | Don't care (at least one bit must be 0 or 1) |

Examples: `XXXXXXX1` matches D0 high; `XXXXXXX0` matches D0 low; `XXXXXX10` constrains D1 high and D0 low. These first two D0 patterns have been checked on the physical instrument. Other combinations and digital edge/match-transition semantics still need verification.

The analog voltage T line is marked inactive in digital-trigger mode; adjusting it does not change the hardware digital trigger. Changing trigger source, pattern, edge, mode, sample rate, position or coupling while running requests the acquisition worker to apply the change. If a record is still filling, the controller is canceled and checked for idle before re-arming; the last complete frame remains visible and is dimmed until a matching new record arrives. Normal/Single may continue to wait if no real trigger occurs. USB device selection and Scan are locked while a session owns the port. Pan has no effect where there is no spare captured record.

### Trigger position

Pre 20%, Pre 50% and Pre 80% are the usual presets. Drag the vertical T line for a custom position; the current raw hardware request is limited to samples 3–1020. The edge margin is intentional and the entire live range still needs systematic bench checks. If the displayed interval is wider than the acquisition, the trigger cannot refer to nonexistent captured samples.

## 6. Cursors and measurements

| Line | Meaning |
|---|---|
| Vertical A, B | Time marker relative to vertical T |
| Horizontal A, B | Voltage at that screen position |
| Vertical T | Trigger-time reference and requested hardware position |
| Horizontal T | Analog trigger voltage |

Left-click and drag near a line; no double-click is needed. A/B dragging lets acquisition continue. Select A or B in the left panel and use the directional arrows for fine movement. Holding an arrow repeats; the horizontal and vertical steps are 1/100 of the corresponding division.

Vertical T dragging temporarily dims and freezes the visible frame, updates the time reference and applies the position on release. Horizontal T has its own right-edge handle and applies the requested voltage on release. In Scope/MSO the horizontal lines are confined to the analog plot; Digital-only shows only timing markers.

If lines coincide, select A or B and use the fine arrows, or grab T using its separate handle/label. Aligning A and B with T yields zero-relative time readings, subject to display and sample resolution. Moving T alone changes both time references but not A−B.

By default, the first readout row reports analog mean, min, max, peak-to-peak, frequency, period and duty over the whole captured record, not just the visible zoomed area. Setup changes the selected metrics and region. Frequency/duty are estimated from hysteresis-qualified analog crossings; insufficient or nearly flat signal yields unavailable timing values. These are not calibrated counter measurements. The second row reports A and B times and screen-position voltages, A−B differences, and T voltage. A/B horizontal voltage is **not** necessarily the voltage of the waveform at the A/B time position.

## 7. Settings

Preferences are saved automatically in `~/.config/mso19/settings.conf` (or `$XDG_CONFIG_HOME/mso19/settings.conf`). The app restores device selection by USB serial when possible, view, probe, coupling, scale, offset, rate, timebase, trigger source/mode/edge/level/pattern/position, stabilization, cursor positions and selected cursor, and window geometry. Acquisition starts **stopped**, not automatically armed. Setup options also persist automatically. Scroll position is not saved. Existing version-1 settings retain their previous fields; new options get defaults when absent.

### Setup (v0.3.8)

Open **Setup** on the toolbar. Changes apply as you make them; **Done** closes the window without reverting them. The window is separate from the main instrument and can be used while acquisition runs.

- **Colors and Lines:** choose colors for the analog trace, each digital input, background, grid, text, A/B and both T lines. Line styles and widths are adjustable for drawn lines. Reset restores this first Setup version's default palette; physical lead colors still need independent confirmation.
- **Logic Analyzer:** assign display aliases (1–12 printable ASCII characters) and independently invert displayed channels. Aliases retain the physical D-number on the plot. Inversion affects only display and its annotations; trigger pattern and raw captured bits never change. The vendor default logic family is fixed until other threshold codes are verified. Normal is the plain trace; Pulse width labels complete high/low intervals; Frequency (high/low) labels high-to-high periods and Frequency (low/high) labels low-to-low periods. Intervals with fewer than two samples per relevant pulse or insufficient label space are omitted; timing uses the selected sample rate estimate.
- **Cursors:** select the six visible lines and the four readout groups independently. Hidden lines retain their positions and cannot be dragged or moved with arrows. Hidden T still defines the trigger. Hiding readouts does not alter the cursor or hardware.
- **Measurements:** choose what appears on the first row. Entire buffer is the default; A–B, A–T and B–T select samples between the time markers, in either order. Uncaptured portions are excluded and flagged. Median is the middle calibrated sample value (average of the two middle values for even counts). Analog timing uses 40%/60% Schmitt crossings relative to the region's minimum/maximum. Cycle count is complete rising-to-rising cycles; pulse count is complete high pulses. Frequency/period and duty require resolved high/low intervals; flat, clipped, or insufficiently sampled timing may be unavailable. Rise/fall time estimates use complete 10%–90% voltage transitions with linear interpolation, requiring at least one sampled interval. V@A and V@B interpolate the actual captured voltage at the corresponding time cursor independently of the selected region. Out-of-record and unavailable readings show --. These are exploratory measurements, not calibrated counter results.
- **Miscellaneous:** choose trigger-relative or buffer-start-relative axis and cursor time; choose time or fractional sample index; show/hide the sample rate in the normal running status. The horizontal timebase and raw trigger behavior do not change.
- **About:** software version, license, project link and selected instrument identity at the time the window was opened.

## 8. CLI diagnostics and captures

Close the GUI before running diagnostics against the same device. Initial communication checks use the USB connection and no external signal leads:

```sh
./mso19ctl list
./mso19ctl info
./mso19ctl status
./mso19ctl --device /dev/ttyUSB0 status
```

Idle status is normally 0x21 or 0x31. The port may differ from example. The CLI uses 460800 8N1 without flow control.

```sh
./mso19ctl capture > capture.csv
./mso19ctl --stats capture
./mso19ctl --count 20 stream
./mso19ctl buffer > capture.csv
```

`capture` is an experimental forced capture at nominal 500 kS/s on the tested MSO-19.2, and outputs 1024 raw sample rows as CSV. `--stats capture` emits a one-line summary instead. `stream` repeatedly acquires records and reports statistics, with the session kept configured. `buffer` reads already-ready data without arming; it is not a way to start a capture. No GUI file-save button is shown in this version.

`--dac` changes the raw acquisition DAC setting for capture/stream (0–1023). It is a development diagnostic, not a calibrated physical offset control; do not change it casually. The default uses factory calibration fields. See [protocol](protocol.md) and [testing](TESTING.md) for the known REF experiments.

## 9. Troubleshooting

| Symptom | Check |
|---|---|
| Device absent | USB cable, Scan, serial permissions, and correct VID/PID |
| Port open failure | Close competing programs, check permissions |
| Protocol or acquisition error | Stop, close GUI, power-cycle instrument, retry; preserve terminal diagnostics |
| Trace clipped | Verify probe factor, decrease input within the instrument's specifications, check ADC CLIP |
| Trace off the screen | Change V/div or view center; Zero centers 0 V |
| Analog trace jumps | Check edge and level; try Stabilize off, then compare on |
| Digital trigger unstable | Verify pattern, D0 wiring, correct electrical levels; analog stabilization should be bypassed |
| Missing waveform on long timebase | Check rate, trigger status and available sample span; slow captures can take seconds |
| Readout is too wide | Mouse over the measurement area and use the horizontal scrollbar |

For debug reports, include hardware model/revision, GUI version, view/trigger mode, probe, timebase, rate, trigger level/pattern, a screenshot and terminal output:

```sh
./mso19 2>&1 | tee mso19-ui.log
```

The [bench checklist](TESTING.md) lists remaining tests and their current verification status.


## SPI decoding (v0.3.19)

Press **SPI** in the top toolbar to open a separate, modeless decoder window.
It uses the displayed record's complete 1024 raw digital samples, not just the
visible horizontal slice. It works in MSO, Scope and Digital views, and does not
start, stop or modify hardware acquisition. Run to update it with live captures;
Stop to inspect the held record. Changes to decoder settings apply immediately
and persist across application restarts.

Default mapping (change to match the actual wiring):

| Wire | Default input |
|---|---|
| SCLK | D0 |
| MOSI | D1 |
| MISO | D2 |
| CS | D3, active low |

Choose None for an unconnected MOSI or MISO (at least one data wire is required),
or for CS if the bus has no select signal. Connect each selected wire to a
distinct digital input. Display-only inversion and renamed channel labels do not
change the raw samples used by the decoder.

| SPI mode | Clock idle | Sampling edge |
|---|---|---|
| 0 | Low | Rising |
| 1 | Low | Falling |
| 2 | High | Falling |
| 3 | High | Rising |

Set word size (1–32 bits), MSB/LSB first, and CS polarity to match your target.
Rows show CS transaction number within the buffer, index/time of the first
observed sampling edge, number of observed bits, and hexadecimal MOSI/MISO.
An absent data wire is marked --. Partial words are displayed using only the
observed bits (MSB-first bits accumulate in arrival order; LSB-first bits begin
at bit zero); they are not padded to pretend a complete transfer.

- **OK**: complete word with observed CS alignment and no detected timing risk.
- **partial**: fewer than the selected word's bits were captured.
- **unaligned**: CS already active at buffer start, no CS, or ambiguous assertion;
  exact word alignment is not established. Alignment resets at the next
  observed valid CS assertion.
- **timing?**: successive observed clock edges only one sample apart, data
  changed in the same sample interval as a sampling edge, or a suspect CS/clock
  boundary. These rows are tentative, not verified decoded bytes.

The summary reports a CS-active capture boundary even if individual complete
words precede it. A partial word and an uncertain word can be the same row.
Timestamps are relative to sample zero and use the captured nominal sample rate.
Aim for at least 10 samples per SPI clock cycle (more for narrow pulses); select
a faster sample rate or slow the bus if necessary. No decoder can detect every
missed transition or prove that sampled edges were not aliased. Use a known
slow SPI test pattern for initial validation. Hardware SPI pattern triggering
is separate and not yet implemented.

## I²C decoding (v0.3.22 and later)

Press **I²C** in the toolbar for a separate modeless decoder window.
It uses the complete actual 1024-sample raw digital record, live or held,
in any waveform display mode. It neither changes the hardware trigger nor
programs instrument registers. SCL and SDA choices persist and may be changed
to re-decode the held record without running another acquisition.

| Wire | Default input |
|---|---|
| SCL | D0 |
| SDA | D1 |

Use distinct digital inputs and connect circuit ground appropriately. The
target I²C bus must have its normal pull-ups and compatible logic levels.
Display inversion and channel renaming do not change decoded raw samples.

The decoder shows transaction number, sample index/time relative to sample
zero, START, repeated START, STOP, 7-bit address, read/write direction,
data bytes, and ACK/NACK on the ninth clock. For example, a raw address byte
0xD0 appears as address 0x68, Write; raw 0xD1 is 0x68, Read. A final NACK
at the end of a read is often expected and is not automatically an error.
A 10-bit address prefix is marked as such and printed as the raw byte;
the full 10-bit address is not reconstructed.

The decoder only groups bytes after an observed START. Clocks before START
are counted but ignored, and a STOP without START is unframed. The summary
indicates when a transaction remains open at the end of the capture. Partial
words contain only observed data bits; no missing byte or ACK is invented.
A clock phase cut off at the end of the capture may appear as a partial word.
In v0.3.23, SDA changing in the same observed interval as rising SCL, or
an observed one-sample clock half-cycle, produces a timing warning. SDA
changes coincident with falling SCL are counted separately as an advisory:
normal data setup may happen there, although the exact order of the
transitions within one sample interval cannot be established. A START/STOP
is only recognized with SCL observed high on both sides of the SDA change.
The shortest observed clock period and half-cycle are reported in samples;
fewer than ten samples per observed clock cycle is labeled low margin.
Even OK cannot exclude aliased or missed edges; use adequate sampling and
known data to validate the decode.

For the first bench test, connect a known slow, low-voltage I²C bus to D0/D1
with common ground. Use Digital view, Auto sample rate, 100 µs/div (nominal
1 MS/s), and Single acquisition. With SCL=D0, SDA=D1, digital pattern
XXXXXX01 with rising match can trigger on SDA low with SCL high; this is
a raw digital pattern, not a dedicated I²C START trigger. Arm while the bus
is idle, wait until the instrument reports waiting for trigger, then initiate
a short transaction. Use approximately 100 kHz clock or slower, ideally
50 kHz for margin. The 1024-sample record may truncate long transactions.
Confirm the address, data, ACK/NACK, and framing against the known transfer.
