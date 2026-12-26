# Archived development notes through v0.3.7

These are the original development documents from the v0.3.7 working tree, consolidated here before the documentation cleanup. Their version-specific instructions, obsolete limitations, file paths and test results are historical, not current operating instructions. See the [current user guide](../USER-GUIDE.md), [bench checklist](../TESTING.md), [roadmap](../ROADMAP.md) and [changelog](../../CHANGELOG.md).

The approved December 25 GUI specification and validation handoff are appended as historical requirements; see the current roadmap for status. Reference photographs, vendor help, and proprietary software are not included.


---

## Original file: `README.md`

# mso19

Standalone native Linux software for the Link Instruments MSO-19 mixed-signal instrument. Independent of JAC, Wine, Sigrok and Windows.

Current source: 0.3.7 bench-test candidate (overlay readout scrollbar and minimum readout height).
The 0.3.4 layout/fill changes were tested by the owner; the new 0.3.6 GUI
and live position changes still require hardware validation. First target: MSO-19.2 (USB 3195:f190).
Device discovery, calibration parsing and status were verified on a physical
MSO-19.2 using 0.1.0. Version 0.1.1 successfully captured synchronized samples
on the physical unit. Version 0.1.2 added a DAC override and one-line statistics. This release corrects the acquisition sequence using the vendor PiMSO19 reference after unstable repeat captures.
Nominal sample rate is not yet independently verified; voltage calibration has been checked at REF and with an isolated AA cell;
no pattern generator commands are issued.

## Build and test

On Debian, install build-essential and python3 if needed:
`sudo apt install build-essential python3`

    make
    make test

Tests simulate the device over a pseudo-terminal and use synthetic sample data.
No target hardware is required for tests. This does not prove actual acquisition.

## Run

Connect only the instrument USB cable; leave analog and digital leads disconnected for initial tests.
Close other programs accessing it. Power-cycle the instrument before the first status
test so its default register bank is selected.

    ./mso19ctl list
    ./mso19ctl info
    ./mso19ctl status

If multiple instruments are connected:

    ./mso19ctl --device /dev/ttyUSB0 status

The CLI probes only Linux ttyUSB ports with matching USB vendor/product IDs.
It uses 460800 8N1 without software or hardware flow control, matching the vendor Pi implementation. The status command now uses the vendor zero-data register encoding.
If permission is denied, check `id` and the device's permissions; membership in
the dialout group typically grants access (log out and back in after adding).
If communication fails, close the client, power-cycle the device, and retry.

Expected idle status is 0x21 or 0x31. With ALL signal leads disconnected
and the instrument freshly power-cycled, try:

    ./mso19ctl capture > capture.csv && head -12 capture.csv && wc -l capture.csv

This experimental command resets ADC/controller, sets nominal 1 MS/s clock,
raw DAC offset, and trigger, arms, forces, polls for ready and reads 3072 bytes.
Progress/status and min/max statistics go to stderr; stdout is CSV only.
On failure, the reported stage and errno help diagnose the next iteration.
Power-cycle before retrying. A data-ready instrument can also be read using
`./mso19ctl buffer > capture.csv` without initiating acquisition.
The raw ADC code (0–1023) and digital byte are exported; calibrated volts and
time axes are intentionally not claimed yet.

## Structure

- lib/: native C API and static library, no third-party dependencies.
- cli/: mso19ctl diagnostic application.
- tests/: encoding, decoding and serial integration tests.
- gui/: native GTK4 application and waveform calculations.
- docs/: protocol notes and next milestones.

License selection pending owner confirmation before public distribution.

## Reference position and DAC experiments

With the probe in REF and no signal leads connected to circuitry:

    ./mso19ctl --dac 344 --stats capture
    ./mso19ctl --dac 360 --stats capture

The override changes only the acquisition DAC code. Allowed codes: 0 through 1023.
The factory field in the USB serial and default capture behavior are unchanged.
Stats include all samples, plus the first sample and a separately labeled mean
excluding it for diagnosing startup anomalies. The actual DAC-to-ADC relation
is not assumed. A capture without --stats still outputs the full CSV.

## Version 0.1.3 validation

All capture repeats must stabilize before attempting calibration. With the probe
in REF, disconnect leads from all circuits, power-cycle and run six captures
with raw DAC 344. The vendor source indicates a distinct DAC-load control write
(0x30), ADC reset with enable (0x50 -> 0x10), 1 MHz clock code 0x03c6,
DC coupling bit 0x80, and separate logic-threshold DAC setting. These changes
were subsequently validated for stable DC acquisition using the persistent stream; the old clock 0x0362 was not validated.
Do not assume the new data are calibrated until checked against known inputs.

## Persistent auto-trigger test (0.1.4)

0.1.3 gave stable REF readings near 511.4 when separate capture processes
were spaced by two seconds. Immediate repeated reset/reconfiguration was unstable.
The new stream command configures once, selects centered hardware trigger position
503, selects DC coupling and waits two seconds once. It subsequently arms,
waits up to approximately 50 ms for a normal trigger, and if necessary uses
the experimental force command. It reports waveform statistics and trigger type.

    ./mso19ctl --count 20 --dac 344 stream

The default count is 20. No inter-frame settling delay or ADC/DAC reconfiguration
is performed. The one-shot capture command retains the earlier zero trigger
position and immediate force behavior as a diagnostic baseline. Stream behavior
was verified on the physical MSO-19.2 after serial simulator testing. The first
sample is retained even when anomalous. On failure, the stream stops; inspect
the error and power-cycle before retrying. No output drivers configured.

## First GTK4 app: 0.2.0

    sudo apt install libgtk-4-dev
    make gui
    ./mso19

Run/Stop controls the verified persistent acquisition API. The analog trace
and eight logic traces are presented together with min/max/mean/Vpp, live frame
rate, probe attenuation and vertical scale. Timing remains nominal 1 MS/s;
rates, trigger level and mode controls will come later. Save CSV writes the
displayed frame to a unique file in the current directory. No generated
waveforms are displayed before capture. The factory calibration value is
4.2963 mV/count on the test instrument, with center code 512 inferred from
the vendor reference. Hardware DC validation used an isolated 1.686 V cell.
The GTK4 front end awaits the first build and live visual verification;
the library and waveform math are independently tested.

## Adjustable analog trigger (0.2.1)

Stop acquisition and set the physical probe attenuation in the Probe control.
Set Trigger level in measured volts (e.g. 1.60 V for a 0–3.3 V square wave)
and choose rising or falling edge, then Run. The red horizontal dashed marker
shows the selected threshold; while running it reflects quantized ADC level.
Probe and trigger controls are locked during acquisition to keep their settings
consistent with the hardware. The timebase is still nominal and the CLI
default trigger behavior is unchanged. On the PIC square-wave test, 0.2.0
triggered at ground-level noise and the waveform moved horizontally.
The new threshold and edge encoding has been checked in serial simulation,
but GUI build and hardware behavior await bench verification.

## Sample rate correction and selection (0.2.2)

The physical MSO-19.2 with 0x03c6 clock setting captures about 500 kS/s,
not 1 MS/s as assumed in earlier versions. A 1002 Hz signal (Fluke 179)
was captured with 498 and 499 samples between successive rising edges,
implying 499497 samples/sec. Earlier documentation is historical.

The GUI now defaults to 500 kS/s and offers 250 kS/s and 1 MS/s settings
with estimated timebases pending further physical verification. Stop
before changing rates and Run to apply; a previously captured waveform
retains its own sampling rate for display and CSV. The default clock
register values and CLI capture protocol have not changed. The axis
and CSV times are nominal at the selected rate (no ppm calibration).
The serial simulator validates all three clock packets; the new GUI
and the alternate clock rates still require a bench test.

## Timebase and horizontal zoom (0.2.3)

Time/div sets the scale of the ten horizontal divisions, independent of
the sample clock. Choose Full record to show all 1024 samples. The
horizontal position slider pans a zoomed viewport across the record.
Both analog and logic channels share the exact same viewport. Regions
outside the record remain blank; data are not repeated or extrapolated.
The horizontal labels are milliseconds from the beginning of the record.
CSV and the measurement readout continue to use the entire acquired
record, even while zoomed.

Leave Sample rate on Auto to use the fastest supported clock whose
1024 samples cover the requested time window. Time/div changes the
display immediately; if Auto needs a different physical sample rate,
Stop and Run to apply it. The hint shows the current and pending rates.
Manual sample rate selection remains available when stopped.

New 10, 25, 50 and 100 kS/s clock settings are estimates for the MSO-19.2
and remain hardware-unverified. The physical 250 and 1000 kS/s settings
were visually checked, and 500 kS/s was checked against a Fluke reading.
The acquisition trigger position is still fixed at the existing centered
setting. Changing horizontal position changes only display, not trigger.
The tests exercise rate selection, sample-time mapping, viewport boundaries
and exact clock encodings. GTK4 build and live UI still require i5 testing.

## GUI stabilization (0.2.4)

Following reports of control text flashing on each click with no visible
waveform in 0.2.3, this release compacts the horizontal controls into one
row, gives the plot a minimum 500x320 allocation, avoids wrapped dynamic
labels and unnecessary label writes, and separates display changes from
device/probe calibration updates. Hardware commands and timing calculations
are unchanged. Terminal diagnostics report version, device discovery, plot
allocation, Run event, acquisition startup, first frame and first waveform
draw (or I/O errors). Run with ./mso19 2>&1 | tee mso19-ui.log. The root cause
is not confirmed; physical GUI retest is needed.

## Live timebase and sample clock changes (0.2.5)

In Auto, changing Time/div now requests a new clock automatically during
acquisition, without Stop/Run. Manual sample-rate selection is also live.
The worker finishes reading the previous buffer, verifies idle status,
writes only registers 9 and 10, waits 30 ms and verifies idle status again.
No USB reopen, ADC reset or DAC load occurs during the change. Multiple
rapid clicks coalesce to the current selection before the worker rearms.
If the state is unexpected or communication fails, acquisition stops with
diagnostics instead of assigning a new timebase to unreliable samples.
Every frame carries its acquisition rate, so plots and CSV timestamps
continue to use the actual rate setting of that frame. A short transition
may display the previous frame until the next acquisition is received.

The 100 kS/s setting was visually confirmed at 500 us/div with a 1 kHz
PIC signal using Stop/Run in 0.2.4. Clock-only changes while running are
new in 0.2.5 and still need hardware verification; the PTY simulator tests
clock-only writes without ADC/DAC reset, valid data after the change, and
refusal to write when the instrument is armed. The initial startup sequence
is unchanged and now reports its initial and post-reset status on error.


## Actual vertical scale and clipping (0.2.6)

V/div now describes the actual voltage at the probe tip, independently of
whether the probe is 1x or 10x. Select the matching physical attenuation.
View center (V) pans the vertical display; Zero returns its center to 0 V.
Both controls are live and neither modifies the captured samples, calibration,
trigger level, or hardware DAC setting.

The ADC range label reports the voltage span implied by the factory gain
calibration and current record's probe attenuation, with the DAC at the
factory center. It is a measurement range, not an input safety rating.
Samples at raw ADC codes 0 or 1023 generate a positive/negative ADC CLIP
warning with the number of rail samples. Values outside the screen can
be viewed by changing the scale or center, but saturated samples cannot
be recovered by display adjustments. New acquisitions preserve the probe
factor used at acquisition for plots, measurements and CSV export.

Hardware vertical offset is intentionally not exposed yet. Validate the
DAC gain and direction using REF and no external signal with the GUI closed:

    for dac in 304 344 384 344; do
        ./mso19ctl --dac "$dac" --count 3 stream || break
    done

These values are for the test instrument with factory DAC center 344.
Once the relation between offset DAC and ADC values is bench verified,
hardware offset can extend the measurement window and compensate both
voltage measurements and trigger thresholds.

## Live trigger and persistent settings (0.2.7)

Trigger level and rising/falling edge can be changed while capturing.
The acquisition worker applies the latest requested trigger word using
only registers 3 and 4 between complete frames, with idle-state checks
on both sides of the write. No restart, DAC reload, reset or serial
reopen is required. The displayed trigger marker reflects the captured
frame's actual quantized threshold and edge while running. A pending
change is indicated in the status line until a new frame arrives.
Sample-rate changes continue to operate in the same acquisition worker.
Changing the physical probe or selecting another instrument still
requires Stop/Run.

Settings automatically save after brief inactivity and on window close.
The configuration file is `~/.config/mso19/settings.conf` by default
(or `$XDG_CONFIG_HOME/mso19/settings.conf`). The program remembers:
instrument USB serial, probe attenuation, V/div, vertical center,
trigger level and edge, time/div, auto/manual sample-rate setting,
horizontal pan, window size and maximized state. Restored voltages are
limited to the current instrument's calibrated range. If the preferred
instrument is not currently detected, Scan can find it again. Settings
are written atomically with private permissions. Startup restores the
controls but does not automatically arm a device.

The pure-C config tests validate every saved field, missing files,
malformed values and replacement. PTY tests verify exact trigger
register writes, live clock and trigger changes, and refusal to write
when the instrument is not idle. New live trigger behavior and GTK
settings restoration still require physical i5 validation. Auto remains
the only trigger mode; hardware vertical offset remains experimental
and unavailable in the GUI.

## Trigger verification and display stabilization (0.2.8)

The PIC DAC triangle test revealed alternating or unstable trigger phase
even when the controller reported a normal trigger. The existing register
encoding and capture timing are intentionally unchanged until we can
characterize the physical trigger at each sample rate.

The acquisition worker now examines each complete record in both directions,
using the actual quantized trigger threshold and a three-ADC-count hysteresis
band on each side. It identifies the verified threshold crossings closest
to the nominal trigger position (503), interpolating their location between
real samples. Because the ADC has inverted polarity, rising voltage means
decreasing ADC code. Status displays the hardware report separately from
the matched edge and notes when the opposite edge is closer to the nominal
trigger position. The terminal also reports both sample indices periodically.

Stabilize (enabled initially, saved in settings) translates the common
analog and digital viewport so the verified requested edge has a consistent
position in the record, with time zero at that crossing. The horizontal
position control still pans the view. A vertical T marker indicates the
crossing. Uncheck Stabilize to see the original raw capture position.
The display never wraps, repeats, fills or modifies any samples; if an
aligned window extends beyond the capture, the missing region is blank.
If no selected edge is confirmed, the record is displayed without
alignment and explicitly labeled "No matching edge". DC and auto-forced
captures therefore remain viewable. CSV retains the original sample order
and original acquisition-relative timestamps; the new trigger-relative
axis applies only to the plot.

The tests cover the opposite edge appearing closest to the hardware
trigger, selecting the desired polarity, interpolation, noisy near-threshold
samples, flat DC, and display alignment without wrapping. The GTK build and
physical behavior still need verification on the i5. This is a display
stabilization and diagnostic feature, not a confirmed fix to the firmware
or hardware edge detector.

## Stabilized capture margins (0.2.9)

With a nearly full-record display, trigger alignment can move the 1024-sample
record far enough that either end of the viewport has no samples. The blank
areas are real missing data, not a drawing failure. This release addresses
the alternating ends reported on the PIC triangle wave.

When Auto sample rate and Stabilize are enabled, the clock selector aims
for at least twice the requested display span, using the fastest available
rate that satisfies that requirement. For example, 2 ms/div (20 ms display)
now uses 25 kS/s (about 40.92 ms record) instead of 50 kS/s. Time/div stays
exactly the same. The extra pre/post-trigger data is available to absorb
alignment shifts. The guarded pan range also reserves up to a quarter of
the record on each side; it may be narrower than raw-record pan.
Manual rates are never changed automatically and unchecking Stabilize
restores the original rate selection and pan behavior. Full record
retains its original meaning, and the slowest available rate limits the
margin at long timebases. The rate hint reports limited margin and the
running status reports a partial record when alignment still exceeds the
actual bounds. No samples are fabricated or repeated, and exported CSV
remains the original 1024 samples at the acquisition rate.

Tests include alternating trigger shifts with full-left and full-right
pan at 500 us/div and 2 ms/div, fixed trigger-relative display timestamps,
partial-record reporting when the selected rate cannot supply enough data,
and intact Full record behavior. Physical GTK validation remains on i5.


## 0.3.3 digital pattern triggering (bench tested)

Select **Digital pattern** under Trigger source. Enter eight characters in
**D7..D0**, each `0` (low), `1` (high), or `X` (don't care), for example
`XXXXXXX1` to match D0 high. At least one bit must be specified.
The edge dropdown is available, but bench testing found no visible difference between Rising and Falling for the D0 low-pattern case. Press **Stop**, change
the pattern/source, then **Run**; changes are not applied mid-capture.
The existing analog threshold is still configured during initial setup.
Digital triggering bypasses analog software stabilization and displays the
hardware-positioned capture without searching for an analog threshold crossing.
On the physical MSO-19.2, both `XXXXXXX1` and `XXXXXXX0` remained stable
with Stabilize enabled after this fix. Before the fix, D0 low sometimes
jumped about half a screen; with Stabilize disabled it was steady.
Analog triggering retains its existing software alignment behavior and
shows the same minor jitter previously observed in 0.3.2.
The eight-channel pattern combinations have not all been tested, and
full hardware behavior of the digital edge selector is not yet verified.

### Settings persistence (v0.3.3)

The GTK4 console saves user preferences between sessions, including
analog/digital trigger source, D7..D0 digital trigger pattern,
trigger mode, pre-trigger position, and existing acquisition and
display settings.

Settings are restored automatically when the application starts.


## 0.3.5 — cursor interaction and settings (bench-test candidate)

Six independent A/B/T lines in scope and MSO views; digital-only uses the
three time lines. Left-drag near a line; A/B fine movement uses the selected
cursor and arrow buttons. The time cursor readout is relative to T, with
A minus B for time and horizontal cursor voltage differences. T drag dims
and holds the displayed frame; the worker continues acquisition but only
publishes a matching position/threshold frame on release. Horizontal T
updates the threshold spin control and applies it on release. Dragging A/B
does not pause acquisition. At coincident lines use A/B selection or arrows;
grab T near the T label to move it independently.

Pre-trigger position uses existing registers 7/8 with idle checks and
coalesced requests at capture boundaries. Live position range is deliberately
limited to 205–819 samples (the established 20–80% preset range); the
continuous update has passed serial simulation but is not yet bench verified.
No new clock, DAC, threshold-family or output register programming.
The worker no longer reads a GTK widget. Digital source/pattern changes
still require Stop/Run and digital alignment remains disabled.

Settings version 1 remains backward compatible: coupling, prior DC threshold,
view, cursor positions/selection and custom pre-trigger sample are saved.
Manual rate selection is now preserved at startup. The stopped record retains
its original horizontal display parameters when the timebase changes; the
requested setting is applied on Run. The displayed coupling comes from the
captured frame.

See [0.3.5 bench-test plan](docs/v0.3.5-test-plan.md). Library, CLI, pure
waveform calculations, settings and PTY protocol simulation pass; GTK4 build
and physical validation must be performed on the owner's machine.

## 0.3.6 — cursor visibility, stable readouts, slow timebases (bench candidate)

The horizontal voltage-trigger marker is drawn last, with an orange grab
handle at the right edge. All horizontal markers are kept within the analog
plot; voltage labels stay within the plot. In digital-trigger mode the analog
threshold is visible but marked inactive and no analog-trigger register is
written. A/B/T share the same edge-inset coordinate model; the T hardware
position range is now 3–1020 samples, reserving only a small pipeline margin.
The original 20/50/80 percent presets remain available. The expanded range
requires physical validation.

Readouts use fixed decimal fields, monospace font, no wrapping and one
horizontal scroll area. The surrounding GTK widgets request the native dark
theme. Narrow windows scroll instead of changing the height of the plot.

Time/div extends through 20, 50, 100, 200 and 500 ms/div, 1 s/div and
2 s/div (partial). New slow clock estimates: 5k, 2.5k, 1k, 500, 250,
100 samples/s, based on the vendor's CalcRateMSBLSB table and the factor
of two measured on this particular MSO-19.2 at normal rates. Slow mode is
register 15 bit 5, explicitly restored on crossing between fast and slow
rates. No unsupported 50 S/s register value is programmed: 2 s/div is only
a view of the available approximately 10.23 s record on a 20 s axis. Blanks
are not interpolated or filled with false data. The new rates must be
measured against a slow known signal before using them for accurate timing.

At slow rates the whole-capture timeout extends but individual USB
transaction timeouts do not. Stop requests cooperatively reset the controller
while waiting, rather than holding the UI for the entire slow record.
No PIC firmware or pre-existing fast-rate clock words were changed.


## 0.3.7 — readout scrollbar refinement

The measurement area uses GTK's overlay horizontal scrollbar, matching the
left-panel scrollbar. Both fixed-width text rows have an explicit minimum
height measured using their native font; a 14-pixel blank gutter accommodates
the scrollbar without covering the lower row at minimum window size.
No acquisition, clock, cursor, or settings behavior changed from 0.3.6.

---

## Original file: `gui/README.md`

# GTK4 application
First native desktop front end in 0.2.0. Build with make gui and run ./mso19.
The acquisition worker opens the serial device once and publishes complete
waveforms to the GTK main thread. DC, auto triggering and nominal 1 MS/s are
fixed for now. The voltage display uses the factory calibration and center
512, with selectable 1x/10x attenuation. Select matching physical probe mode.
Use Run, Stop and Save CSV; saved captures go to the current directory.
Graphical layout and GTK4 build require validation on a Linux machine with
GTK4 development headers; the library, serial simulation and waveform
calculation tests are separate.

0.2.1 adds a voltage-level spin control and rising/falling edge selection
using the hardware trigger. Stop before changing trigger or probe settings,
then Run. With a 10x probe on a 3.3 V square wave, try 1.60 V rising edge.

0.2.2 corrects the default timebase to 500 kS/s on this MSO-19.2 and
adds provisional 250 kS/s and 1 MS/s settings. Stop before changing.
Existing captured frames retain the rate at acquisition; CSV includes
the corresponding nominal time in microseconds.

0.2.3: Time/div (or Full record), auto/manual sample rate and horizontal
position. Time/div and pan can change live or stopped. Stop/Run to apply
a new automatically selected physical sample rate. Wider views do not
invent data. Trigger position is unchanged. All CSV rows are retained.

0.2.5: automatic and manual rate changes apply live, at acquisition
boundaries. Each frame stores its acquisition rate; previous frames are
not retimed. Probe and trigger controls still require Stop/Run.


0.2.6: V/div is in actual probe-tip volts, independent of probe selection.
View center (V) and Zero adjust the display only, live or stopped.
ADC range is distinct from display range; ADC CLIP indicates samples
at either ADC rail. Calibration and attenuation are retained for each
record. No hardware DAC offset changes are introduced.

0.2.7: trigger level and edge apply live between completed frames, like
sample rate. Probe changes still require Stop/Run. All current adjustable
controls and normal/maximized window size are automatically saved to
~/.config/mso19/settings.conf (or the XDG config directory). Device
selection uses the USB serial rather than the ttyUSB number. The next
launch starts stopped. Settings storage and serial updates are tested
independently of GTK.

0.2.8: Stabilize uses a hysteresis-qualified crossing of the selected
voltage and edge from each captured frame, aligning both analog and digital
traces to it. Status distinguishes hardware reported normal/forced trigger
from verified data edges. If the opposite edge is closer to the nominal
hardware trigger position, status says so. Disable Stabilize to inspect
raw positioning; CSV is always unchanged. No wrapping or invented data.

0.2.9: Stabilize+Auto selects a record about twice the display time when
the available clocks allow it, and reserves pan margin at either end.
This avoids blinking blank ends caused by shifting a nearly full-record
view. Manual sample rate and Full record are still honored. A limited
margin/partial record is explicitly indicated rather than inventing data.

0.3.5 candidate: draggable A/B/T time and voltage cursors, fine adjustment
arrows, trigger-relative readout, live trigger-position requests, display
freeze during trigger dragging and additional persistent settings. See
../docs/v0.3.5-test-plan.md for required bench checks. GUI compilation
was unavailable in the development workspace (GTK4 headers missing).

---

## Original file: `CHECKPOINT.md`

# MSO-19 GUI research checkpoint — December 25, 2026

**Project:** `~/Documents/WebSites/gethub/mso19`  
**State:** GUI research in progress. **No coding yet.** Seven original Windows 7 photographs included in `photos/`.

## Linux project status
- GTK4 MSO-19 v0.3.3 working: analog and digital acquisition, triggering, cursor functionality, digital pattern triggering, stabilization fix, and persistent settings.
- Last known baseline before settings-persistence commit: `1637b67` (`v0.3.3: digital pattern triggering, stabilization and documentation`). User reported subsequent settings-persistence/README commit and push completed; exact commit hash not captured.
- Compact-layout test improved the GUI, but top control rows still consume excessive waveform height. Whether that test is committed is unknown; inspect `git status` before any edits.
- Exchange source ZIPs in repo root; never assume direct repo access. When user requests a commit, run `git add --all` from repo root.

## Original Windows layout and modes
- Compact toolbar across top; narrow **left** control column with Run/Stop, Auto/Normal/Single, timebase, sample rate, holdoff, trigger source/slope/level, V/div, offset, probe/coupling, A/B arrow controls and PG GO.
- Waveform area uses nearly full available height. Cursor readouts overlay plot rather than consuming top control rows.
- Three display buttons: **Oscilloscope** (analog full plot), **MSO** (analog above eight digital traces, shared time alignment), **Digital only** (eight digital traces in upper region, time readouts across top; lower portion unused in observed screenshot).
- Digital channel trace colors match colored probe leads; exact mapping not yet confirmed.
- Analog horizontal cursor lines can park at bottom of analog area, right above digital region. A draggable analog/digital divider risks collision. **Proposal:** fixed split first; adjustable only with separate unambiguous control.

## Cursor measurements and interactions — confirmed by user
- **Six lines:** A and B each have a vertical time line and horizontal voltage line; T has a vertical trigger-time line and a horizontal trigger-voltage line.
- Hover changes mouse cursor to directional resize indicator. Single press-and-hold drag, **not** double-click.
- Moving vertical T changes A/B time readings and Trigger time reading. Align A/B/T => A and B read 0 ns. A–B time difference independent of T.
- Moving A or B horizontal line changes its voltage reading and A–B voltage difference. Changing V/div does not move lines physically, but their voltage readings change.
- Moving horizontal T changes the trigger voltage dial reading.
- Left sidebar A/B directional arrows provide press-and-hold continuous fine movement. At 10 ms/div, left/right observed 0.1 ms per step. Up/down voltage increments were nonuniform (examples 31.7, 39.7, 55.6, 63.5 mV). Cause not established.
- **A/B dragging:** waveform keeps updating live.
- **Vertical T dragging:** waveform dims and temporarily stops updating in all three modes, readouts update as T moves; on release, waveform realigns and resumes.
- **Horizontal T dragging:** whether waveform freezes is NOT yet established.

## Live acquisition and rendering — confirmed/inferred distinction
- Timebase, V/div, offset and other controls can change while running; no manual stop/restart needed. Observed response when changing timebase ~1 second or less.
- With acquisition STOPPED, changing time/div changes displayed numbers while old waveform remains static and slightly dimmed; does not visibly rescale captured waveform immediately.
- Dense waveforms remain inside analog plot; analog/digital regions remain separated. **Rendering implementation unknown:** do not infer multi-scan accumulation, sample count, or min/max envelopes solely from photographs.
- At 50 ms/div and 2 KSa/s, ~500 ms across 10 divisions implies ~1000 samples, potentially possible in one acquisition; this is an estimate, not proof.

## Proposed Linux GUI direction (NOT yet approved for coding)
- Compact left sidebar + minimal top toolbar; waveform gets full vertical height.
- Three mode buttons; draggable A/B/T lines and press-and-hold fine arrows; numeric readouts within plot.
- Distinguish live A/B dragging from temporary frozen/dim vertical-T dragging; preserve existing trigger/acquisition code.
- Keep fixed analog/digital divider initially to avoid drag conflict. Investigate renderer clipping and dense waveform fidelity before implementing changes.
- Preserve digital trigger, stabilization and settings persistence. Test before committing.

## Still to explore
1. Horizontal T drag effect on running display.
2. Digital trace rearrangement or fixed positions.
3. Toolbar modes/features: FFT, TDR, SPI, I²C, pattern generator, settings, save/capture.
4. Exact channel colors, digital trigger controls, holdoff behavior.
5. Cursor overlapping/selection and any extra menus/dialogs.
6. Review current GTK source and Git state only after Windows survey concludes.

## Photos
1. `01-original-oscilloscope.webp` — analog mode and left panel.
2. `02-combined-mso.webp` — combined view, analog top/digital bottom.
3. `03-instrument-and-leads.webp` — hardware and color-coded digital lead harness.
4. `04-running-triangle.webp` — live analog triangle and Ch0 digital.
5. `05-dense-waveform.webp` — dense analog waveform example.
6. `06-50ms-timebase.webp` — 50 ms/div, 2 KSa/s, displayed 250 Hz.
7. `07-digital-only.webp` — digital-only view and timing readouts.

**Checkpoint rule: no source changes until user completes the original Windows GUI walkthrough.**

---

## Original file: `mso19-handoff-v0.3.4.md`

# MSO-19 handoff, v0.3.4

Give the new chat this note, the current source zip and the earlier complete handoff zip
(GUI specification, original help file and photos). The current source is authoritative.

## Setup
- Debian 12, native C/GTK4. Project: ~/Documents/WebSites/gethub/mso19
- MSO-19.2, USB 3195:f190, /dev/ttyUSB0, 460800 baud, S/N 000799
- Test signals: PIC16F18446 generator (250 Hz triangle, sync square on D0). No reprogramming needed.
- Patches/zips are saved in the project folder. Stage commits with `git add --all`.

## Done in 0.3.4 (patches: layout, narrow, nocsv, probe, acdc, panel, fill)
- Left panel grouped as Horizontal / Trigger / Vertical; MSO, Scope, Digital views
- G, 0, F5 toggle Run/Stop; CSV button hidden
- 1x/10x and AC/DC switch while running (register 14 bit 7: set = DC, clear = AC)
- Choosing Time/div puts sample rate on Auto, so the trace fills the screen
- Owner reports the fill patch was a major improvement

## Not explicitly confirmed on hardware
- AC coupling readings, live probe switching, keyboard shortcuts
- 200 and 20 kS/s clock accuracy

## Earlier, working
Calibration, analog and digital pattern triggers, Auto/Normal/Single, trigger position
(20/50/80%, applies at next Run), A/B time cursors (click to place), frequency/period/duty,
settings persistence (coupling and view mode are NOT saved).

## Still to do, from the spec
Draggable A/B/T lines and horizontal cursors, vertical sliders, fine-move arrows,
real hardware offset (View center is display only), Setup dialog, full measurements,
holdoff, zoom, timebases slower than 10 ms/div (need the slow-mode bit), pulse-width
trigger, SPI and I2C trigger/decode, Autosetup.
Deferred: pattern generator, FFT, TDR, state list, calibration.

## Working notes from the owner
Look at the supplied photos, help and spec before designing anything. Behave like a real
oscilloscope and the original program. No print or file features.

## Technical reference
The Windows app is unobfuscated .NET (IL disassembly in mso19_extracted.zip).
The assistant could not compile GTK code; the owner's build is the only GUI check.

---

## Original file: `docs/v0.3.5-test-plan.md`

# MSO-19 v0.3.5 bench-test candidate
Baseline: owner's source archive commit 1e24cfcad606f5613b192709a06e4dfe19b9293b.
The ZIP is a flat overlay for that source, not a full checkout. No build
products or PIC firmware changes.

## Build
From the existing mso19 repository root:
```sh
unzip -o mso19-0.3.5-cursor-test.zip
make clean
make gui
./mso19
```
If the build fails, send the full compiler output. Do not commit yet.

## Bench sequence
Use the existing PIC16F18446 DAC generator and synced D0, physical 10x probe
with matching GUI setting, and existing safe low-voltage connections.
1. Run the familiar 250 Hz triangle in MSO mode; verify analog and D0 remain
   aligned. Toggle scope/digital/MSO while running.
2. Drag A and B time lines and then voltage lines. A/B must never freeze
   the trace. Readout is time relative to T and voltage at horizontal cursors
   (not the waveform amplitude at the selected time).
3. Select A/B and use arrows; hold arrows to test repeat. Check 1/100 division
   steps. When lines coincide select A/B or grab T at its label. Horizontal
   voltage cursors should stay at the same screen positions when V/div changes.
4. Drag vertical T; waveform should dim/freeze, A/B times should change, and
   A−B must not change. Release: old trace stays held until a matching frame
   arrives. Try the presets 20/50/80 and a custom in-range T. This new live
   register update is simulator-tested only; note any USB/protocol error,
   alignment jump or missing trigger. A forced capture has a nominal reference.
5. Drag horizontal T; threshold spin control follows the line, applying on
   release. T is not a physical voltmeter and a threshold outside the plot
   is parked at the plot edge. Check rising/falling square wave.
6. Stop, change time/div, and check previous waveform remains stationary/dim
   with old axis. Run to apply the new sample-rate/timebase.
7. Restart; check coupling, view, cursor positions, selected cursor, manual
   rate and custom trigger position persist. Acquisition must start stopped.
8. D0 pattern XXXXXXX1 and XXXXXXX0, Stabilize on/off: no analog realignment
   in digital-trigger captures. Source/pattern changes still require Stop/Run.
9. AC/DC and live probe changes still need independent physical checks.
   No input beyond the previously tested safe signal range.

## Host checks
Unit, waveform, settings and full PTY simulation pass (including new
position range, exact wire frame and idle/error paths). GTK4 development
headers are unavailable in the assistant workspace, so GUI compilation,
keyboard/mouse gestures, rendering and hardware operation are unverified.

Deferred: Setup dialog, vertical sliders, more measurements, holdoff,
hardware ADC offset, slower clocks, pulse width, SPI/I2C, Autosetup, remaining
approved/deferred features. No new speculative hardware register writes.

---

## Original file: `docs/v0.3.6-test-plan.md`

# v0.3.6 bench checklist (after v0.3.5)

- Build with make clean && make gui, run ./mso19. Check native dark GTK styling.
- In Scope and MSO view, check all three horizontal lines at both extremes;
  drag orange right-edge threshold handle. Check T line remains visible when
  other lines coincide, and its spin box tracks. Digital trigger must remain
  stable; inactive voltage threshold must not affect digital triggering.
- Drag vertical T as far left and right as the recorded samples allow.
  Position is now 3–1020, not 205–819. Presets remain unchanged.
  Near edges check capture stability and A/B measurements.
- Resize the window while acquiring; both readout rows must be fixed height.
  At small widths scroll horizontally to view remaining measurements.
- Use familiar fast sample rate first, then select 20 ms/div; verify actual
  waveform using a suitable slow signal. Try 100 ms, 500 ms and 1 s/div.
  At 1 s/div the record should take about ten seconds if estimated rate is
  correct. Do not assume the rate is calibrated; the usual 250 Hz triangle
  will alias at low rates. A low-frequency known signal is needed.
- At 2 s/div only the captured portion of the screen is expected to contain
  data. The program labels partial coverage. No sample stretching or
  speculative 50 S/s register writes.
- Stop during a slow acquisition, then switch back to a known fast setting
  and Run. Check normal capture and digital pattern trigger as before.
- GTK4 build and physical tests are not available in the assistant workspace.

---

## Original handoff: `GUI-SPECIFICATION.md`

# MSO-19 GTK4 oscilloscope and logic analyzer — approved functional specification
**Target:** v0.3.4 substantial GUI revision and prioritized follow-on features  
**Authority:** Duke's direct yay/nay interview, hands-on Windows 7 observations, original CHM help, and existing Linux v0.3.3 bench tests. This file supersedes earlier drafts.

## 1. Objective
Build a practical native Linux control application for the Link Instruments MSO-19.2. Retain the reliable existing instrument transport, acquisition, synchronized analog/digital samples, calibration reading, digital trigger, analog stabilization option, and automatic settings. Focus on the oscilloscope and logic analyzer, use the familiar workflow of the original with a distinct GTK4 visual design. No need to implement every historical feature. No PIC firmware changes.

**User design choices:** narrow left control panel, short top toolbar, large waveform viewport; no extra tabs or collapsible drawers for routinely adjusted main controls. Replace rotary dials with vertical sliders and readable values for time/div, V/div, offset, trigger voltage. Native widgets, independently designed icons and typography; use the original photos and help to establish behavior rather than copy artwork. All settings persist.

## 2. Approved toolbar decisions
Documented original order; omitted functions are not displayed as dead buttons. Preserve relative order of kept functions. The intended initial toolbar has seven useful functions (Setup, MSO, Oscilloscope, Digital, SPI, I²C, Autosetup). Hardware-dependent features may be staged as described below; never advertise a nonworking button as complete.

| Original # | Function | User decision | Requirement |
|---:|---|---|---|
| 1 | Clear Window | NAY | Omit; clearing during live acquisition repaints immediately anyway. |
| 2 | File Open | NAY | No MSD/MSS file reader or data-log navigation required. |
| 3 | File Save | NAY | No MSD/MSS save control; retain automatic settings. Existing CSV export may remain accessible outside the primary toolbar rather than deleting existing functionality without approval. |
| 4 | Setup | YAY | See setup specification below. |
| 5 | Pattern Generator Edit | DEFERRED YAY | Future hardware feature; includes PG GO in left panel. |
| 6 | Print | NAY | No print feature or setup tab. |
| 7 | MSO display | YAY | Combined analog + eight digital traces. |
| 8 | Oscilloscope display | YAY | Analog only. |
| 9 | Digital display | YAY | Digital only. |
| 10 | FFT | DEFERRED YAY | Future spectrum analysis. |
| 11 | TDR | DEFERRED YAY | Future reflection measurements. |
| 12 | State List | DEFERRED YAY | Future numeric digital sample/state view. |
| 13 | SPI | YAY | Approved decode view and serial trigger capability. |
| 14 | I²C | YAY | Approved decode view and serial trigger capability. |
| 15 | Autosetup | YAY | One-click recovery to useful settings for unknown signal. |
| 16 | Screen Capture | NAY | Linux desktop screenshot facility suffices. |
| 17 | Calibrate Probe | DEFERRED YAY | Future; do not modify calibration without verified procedure. |
| 18 | Memory | NAY | Do not implement reference-trace overlay or digital memory display. |

The photographed Help icon was not separately voted on; include a compact About/help entry if useful, not another large toolbar button. About is version and project information. Do not assume approval for any additional feature.

## 3. Main layout and display modes
- Compact one-row toolbar, narrow vertically grouped control column on the left. Reserve the rest of the screen and nearly its full height for waveforms. Keep controls continuously available, except context-specific trigger controls.
- Three adjacent view selectors in MSO / Oscilloscope / Digital order, clear selected indication, own recognizable waveform icons or short labels. Changing view never loses acquisition settings or forces manual stop/start.
- Oscilloscope: analog viewport fills available height. MSO: analog graph above all eight digital lanes with common time axis, fixed divider initially. Digital: eight channels, time readouts at top; original uses upper region but prioritize usable space without changing the measurement model.
- Digital trace colors match physical leads once mapped; exact mapping remains unverified. User can change colors in Setup. Default to clear distinguishable colors until mapping is confirmed.
- On-plot measurement readouts at left of analog/MSO graph, along top of digital-only mode; keep labels legible and waveform space large.
- Analog clipping must never spill into digital area. Horizontal analog cursors park at bottom edge of analog graph; fixed analog/digital divider avoids conflict with cursor drag. If adjustable later, use explicit independent control.
- Stopped, running, waiting for trigger, single complete, and temporarily frozen states should be visibly distinct; avoid misleading old-data scaling.

## 4. Main panel controls (all approved unless specifically deferred)
### Acquisition
- Single GO/STOP toggle, Auto/Normal/Single mutually exclusive mode buttons, trigger status/activity and capture count. Existing Linux Auto force logic already has bench precedent; verify original auto behavior against help, preserve useful triggered stable operation rather than replace it untested.
- Normal repeatedly captures on valid triggers; Single one valid triggered capture then stops; Auto captures continuously and does not hang waiting for absent signal.
- Keyboard GO/STOP: G/g, 0 and F5. Activate shortcuts only outside text/spin editing; make accessible with standard keyboard focus.
- Existing settings persistence: restore selections, not automatically start acquisition at launch unless user requests it.

### Horizontal
- Timebase vertical slider, visible discrete time/div value. Show actual physical sample rate (selectable display in setup), automatic rate selection. Preserve existing manual-rate access where supported.
- Holdoff and Zoom both approved. Original help defines holdoff as delay between trigger and start of acquisition, for later events beyond one buffer. Confirm actual register meaning before programming; do not silently substitute ordinary trigger re-arm holdoff.
- Zoom policies in original help: fit, 1:1, 1:2, 1:5, 1:10 with changing horizontal sample distribution/divisions. Confirm exact mapping from help and device data. Original documentation describes 1000 points; Linux API returns 1024 samples. Do not conflate these or manufacture extra data.
- Trigger position adjustable via T vertical line; preserve pre-trigger range and timebase relationship.

### Trigger
Four source choices, context-specific controls:
1. Analog/DSO: trigger threshold vertical slider with numeric volts, rising/falling edge, pulse-width triggering (approved). Review `dsotrigger.htm` for exact modes and thresholds. Use measured calibrated voltage conversion.
2. Logic Analyzer: eight-bit pattern D7..D0 consisting of 0, 1, X; GUI supports clear per-bit or entry controls. Specify match onset (False→True) or match end (True→False) rather than mislabeling as rising/falling of one wire. Existing D0 high/low pattern behavior stable; exact polarity semantics need independent bench test.
3. SPI: four eight-bit trigger words, don't-care bits, SPI mode, match onset/end, appropriate physical channel routing. Verify actual hardware mapping/registers from vendor protocol documentation and bench tests. Decode and hardware trigger are separate deliverables.
4. I²C: four eight-bit trigger words, don't-care bits, match onset/end. Verify hardware mapping/registers and address/data semantics separately from decoding.
- Changes apply while acquisition runs whenever supported, without user's Stop/Run cycle. Serialize device accesses in worker between captures. For operations needing reconfiguration, handle internally and keep prior trace visible; reflect pending settings until active.
- Keep digital triggering bypassing analog-edge stabilization. Analog triggering on clean square wave was rock solid; slight triangle jitter observed with and without Stabilize; don't rewrite analog trigger unnecessarily.
- Trigger voltage and position T cursors described below.

### Vertical
- V/div and Offset vertical sliders; readable values, scale correctly with actual physical probe factor (1×/10×). Original manual specifies 8 vertical divisions; check Linux rendering and hardware range. Offset is originally a physical acquisition zero/range control, not just display pan. Existing Linux offset/view center may be display-only; implement real hardware offset only after protocol verification. Do not claim false input range or software gain changing ADC range.
- 1×/10× selector matches physical attenuation; never treat software attenuation as physical protection.
- Hardware AC/DC coupling approved; AC removes DC component, DC retains it. Verify register control and hardware capability before claiming AC operation; don't substitute a digital high-pass filter unlabelled.
- Preserve clear clipping information, probe calibration, and supported scale settings.
- A/B directional fine-movement arrows (press-and-hold repeat). PG GO deferred with pattern generator; omit until functional.

## 5. Interactive waveform controls
- Six independent lines: A and B vertical timing and horizontal voltage lines; T vertical trigger-time and horizontal analog trigger-voltage lines. Digital mode only timing lines, analog threshold line unavailable when irrelevant.
- Hover cursor changes to horizontal/vertical resize cursor. Single press, hold, drag; release commits. No double-click. Usable hit zones with deterministic handling of overlapping lines (priority or explicit selection); no ambiguous resize divider.
- A and B time measured relative to T by default, optional buffer-relative mode. When all three vertical lines coincide, A and B read 0 ns. Moving T alone changes A and B times but not A−B. A−B sign convention consistent.
- Horizontal A/B lines store viewport positions; changing V/div changes reported voltages but not their screen positions. Moving horizontal line changes voltage difference. Optional signal voltage at vertical A/B sampling positions is a separate measurement, not the horizontal cursor voltage.
- Horizontal T moves trigger threshold and updates slider/readout; slider moves T. Confine horizontal lines to analog plot or bottom parking edge. Vertical T controls trigger sample position; verify actual hardware offset/pipeline and range.
- A/B dragging leaves live waveform updating. **Vertical T drag** freezes the visible waveform and dims it immediately in all modes; numerical readouts update as T moves; release applies new trigger position, realigns and resumes. Worker may continue acquisition during gesture if safe, but frozen visible buffer must not be overwritten. Horizontal T drag freeze behavior was not directly tested; propose same pattern only if useful and document choice; do not claim as original observation.
- Arrow repeat: observed horizontal step 0.1 ms at 10 ms/div (1/100 division); vertical original increments were irregular. Use predictable consistent fine movement proportional to current divisions. Support movement when lines overlap.
- When stopped and time/div changed, requested setting changes while previous displayed trace is stationary and dims; on GO new data aligns using updated settings. Never label frozen trace with misleading new time scale.

## 6. Setup dialog (approved tabs)
All user settings persist on normal close and restart; sensible defaults, validation, migrate existing config. No Print or File tab. Settings change should be live when sensible; close/done doesn't discard. Retain original functionality, visually distinct GTK design.

### Colors and Lines — YAY
Customize analog trace, each digital channel, graph background, grid, text and cursor colors/line styles as supported. Choose contrast-safe defaults; no need to implement FFT-specific color until FFT approved phase. Keep reset-to-default option as proposed convenience.

### Logic Analyzer — YAY, all photographed controls approved
- Name each physical D0–D7; editable display aliases; reset names.
- Independently invert each channel display. Explicitly define whether decoding/trigger interpretation follows logical inverted signal or raw electrical state; do not silently change hardware trigger pattern. Test.
- Logic Family threshold dropdown. Original help lists 1.2, 1.5, 1.8, 2.4, 3.0, 3.3 V threshold-family descriptions; photograph shows **3.3V/5.0V Logic** family label. Do not equate family name, operating supply and actual thresholds; establish board-supported voltage mapping.
- Pulse width/Frequency display dropdown: Normal display, Pulse width, Frequency (high/low), Frequency (low/high). Exact interval annotation and edge interpretation to verify from hardware/behavior; preserve meaningful units and distinguish pulse width from full period. See photo 08.

### Cursors — YAY
Choose visible cursor lines. Keep their positions when hidden. Measurements independently selectable.

### Measurements — YAY
Select displayed maximum, minimum, peak-to-peak, mean, median, frequency, period, cycle count, pulse count, rise and fall time, voltage at vertical A/B. User-selected measurement region: entire buffer, A–B, A–T, or B–T. Scope measurements require correct calibration, timebase and meaningful edge detection; mark unavailable where incomplete/noisy/insufficient signal. Document thresholds and use true period, not pulse width even where old help is imprecise. Place selected results with required units beside waveform; avoid clipping in small windows.

### Miscellaneous — selected options YAY
- Cursor reference: trigger relative or raw buffer position.
- Time versus sample index display.
- Show/hide sample rate.
- Sliders only; no rotary knobs toggle needed.
- Output connector modes (trigger output, white noise, function generator) deferred with Pattern Generator; no output register programming during GUI pass.
### About
Show version, project info, device identity as useful. No Print/File tab.

## 7. Approved protocol and autosetup features
SPI and I²C windows and autosetup are YAY, not deferred. They may require careful separate hardware verification while retaining unified GUI delivery. Decode synchronized samples already acquired. SPI needs clock edge/mode, word size/bit order, CS handling and signal selection; I²C needs start/stop, repeated start, address, R/W, ACK/NACK and data. Avoid asserting complete decoding when capture interval or sample rate cannot resolve transitions. Distinguish decoder settings from hardware trigger settings and record truncation. Consult original CHM pages. Autosetup should use a finite safe search based on measured signal, choose suitable available V/div, offset, timebase, threshold and mode; report failure/no signal without indefinite hang. Never silently change physical probe attenuation. Preserve previous settings if autosetup cannot find a suitable trace.

## 8. Scope of one coordinated delivery
Phase A: native layout, three modes, live acquisition control, cursors, rendering, existing persistence, Setup configuration UI and measurements. Preserve known-good transport and digital trigger.
Phase B: approved but not yet validated hardware-dependent settings/trigger/holdoff/coupling and SPI/I²C decode/trigger/autosetup. Include with the coordinated update where demonstrably correct; otherwise mark unavailable with a clear reason and test deliberately. No speculative register writes. Prefer fewer substantial test ZIPs rather than small cosmetic churn.
Deferred: pattern generation (including outputs/PG GO), FFT, TDR, State List, calibration. No Print, File Open/Save, clear, screenshot, or Memory. User can revisit later, not in current requirements.

## 9. Sources and photos
Original supplied help: reference/mso19.chm, with 78 extracted HTML topics and assets under reference/help/. Start at frontpanelcontrols.htm then toolbarcontrols.htm, setupmenu.htm, capture.htm, horizontal.htm, triggercontrols.htm, vertical.htm, measurements.htm, cursors.htm, logicanalyzer.htm, misc_.htm; SPI/I²C topics as needed. Help is reference only; some UI revisions differ from CHM (see photo 08). No original icon art required in new application.
Photos:
01 original analog idle / compact left panel; 02 combined MSO; 03 physical instrument and lead harness; 04 running triangle; 05 dense waveform; 06 long 50 ms/div timebase; 07 digital only; 08 Logic Analyzer setup and pulse/frequency dropdown.
Historical notes in history/ document hands-on observations and earlier code work. User's current yay/nay decisions above supersede earlier drafts.

---

## Original handoff: `VALIDATION.md`

# Verification and engineering handoff

## Known working baseline
- Linux Debian 12 i5: standalone GTK4 C program `mso19`, native library and CLI `mso19ctl`; no Wine, independent of JAC.
- USB MSO-19.2 gray label, VID:PID 3195:f190, /dev/ttyUSB0, board model 6 revision 0, serial 000799 (USB serial 4296334450360000799). CLI status and 1024 synchronized samples proven.
- Calibration and clock estimates: existing library source and docs/protocol.md are authoritative for tested values. Do not extrapolate from old documentation without checking. Analog DC range/probe handling already matters for 0–3.3 V signals; use matched physical 10× probe when appropriate; no high-voltage testing.
- v0.3.3 digital pattern trigger via vendor reference registers: 5 pattern, 6 ignore mask (1 = don't care); 3/4 trigger word; vendor logic trigger mode 0xe000, bit 10 polarity. Existing implementation bench tested D0 patterns `XXXXXXX1` and `XXXXXXX0`; source not full proof of every pattern/edge setting. Initially D0=0 jumped half-screen while Stabilize enabled; bypassing analog alignment in digital source fixed it. Preserve fix. Known-good digital remained rock solid.
- Analog triangle slight jitter with Stabilize on or off. Clean square wave stable. Noise/slope likely contributor, not proven hardware defect. Do not rewrite stable trigger path unnecessarily.
- Settings persistence confirmed after user restarted application. Last explicitly observed commit before persistence update: `1637b67` (v0.3.3: digital pattern triggering, stabilization and documentation). User reported persistence commit/push done; exact hash unavailable. Compact layout patch applied, improved height a little, may not be committed. Obtain current source before modifying.
- PIC16F18446 test generator restored to `dacgen.hex`, pin 19 DAC triangle/sine, pin 14 synchronized digital square wave, pin 17 open triangle / grounded via 4.7k sine, VSS pin 20. Move probe between existing outputs; NO reprogramming necessary. Nominal DAC period 4 ms (250 Hz); standalone 1 kHz testgen alternative exists but not needed. Power down to move connections; physical 10× attenuation and matching GUI setting. Use existing scope and test generator; no firmware changes.
- Original previous C unit, waveform, settings tests passed; PTY simulation timed out in assistant environment and GTK4 headers were missing there. User confirmed GUI build and physical operation. No newer compilation/test was performed during specification interview.

## Acceptance checklist
1. Compile cleanly on Debian GTK4, no unrelated source changes. Run host unit, waveform, settings, transport/PTY tests to completion or report exact limitation. Review thread/GTK worker ownership and GTK calls only on main thread.
2. Same-size window gives visibly more plot height. Controls grouped left; readable numerics, vertical sliders, no wasted top rows. No decorative imitation of vendor graphics. Resize and maximize without clipping controls or plot.
3. Select three views while running; selected view visibly indicated; synchronized samples align; analog-only fills viewport; digital lanes individually colored and labeled; no plot bleed.
4. GO/STOP, Auto/Normal/Single, shortcuts and trigger count tested with signal and no signal. Single ends after actual trigger. Pending state displayed, device accessible after close/reopen.
5. Hover and single-drag each of six lines, including overlapping and parked lines. Live A/B dragging never freezes trace. Vertical T freezes/dims and live readouts change; release resumes aligned acquisition across all modes.
6. Align A/B/T: both time zero; move T and delta unchanged. Move A/B vertical/horizontal independently; change V/div and check voltage values change while lines remain in same locations. Numeric slider / horizontal T track one another; fine arrows repeat with sensible steps.
7. While running, adjust timebase, scale, offset, trigger threshold/source/pattern/mode and pretrigger. Worker applies latest requests safely without GUI freeze or manual cycle. Test failed config paths; no unsupported output writes.
8. Stop then change timebase: frozen trace stationary/dim and original sample metadata honest. Resume and new settings apply. Manual rate incompatible with viewport: show real coverage or choose documented Auto rate; never create missing samples.
9. Dense waveform, extreme timebases, plot edges, clipping checks; compare plotted pulse timing with sample rate, no vertical spill, no random half-screen phase jump. Verify D0 high/low patterns with Stabilize on; square analog stable with on/off; compare triangle behavior.
10. Restart and verify all visible settings persist: view mode, geometry, pan, timebase, sample rate, probe, scale, offset, trigger source/mode/edge/pattern/position, stabilization, colors, channel names/inversions/logic family, pulse/frequency, cursor visibility/positions, measurements/range and misc. Invalid older config gracefully falls back. Check immediate close after last edit.
11. Verify setup controls: customize/reset names and colors; contrast, inversion semantics, threshold family mapping; all three pulse/frequency annotation modes using known square wave; cursor visibility and each measurement with synthetic known data.
12. Validate holdoff and hardware coupling/offset/threshold/pulse-width on actual hardware with verified protocol semantics. Keep unsupported ones clearly identified and never claim untested behavior. Test threshold values and both trigger match transitions.
13. SPI/I²C: known PIC/AVR bus test captures with independent expected bytes; SPI modes, CS, bit order; I²C start/restart/stop, address, read/write, ACK/NACK; truncated/undersampled data visibly uncertain. Hardware serial triggering separately validated. Do not change existing test generator just to run baseline checks.
14. Autosetup: clean square/triangle, DC/no signal, unfamiliar amplitude within safe range. Finite completion, preserves physical probe setting, clear no-signal result, reasonable stable trigger/scale/timebase.
15. Audit approved toolbar decisions and omitted/deferred controls. No file/print/screenshots/memory additions. README documents actual implemented/tested status and remaining hardware verification, not aspirational claims.
16. User tests ZIP before commit. Keep exact build/run commands copy/paste ready and provide rollback path via Git; never automatically reset user changes. Use `git add --all` only when the user authorizes commit/push.

## Remaining uncertainties (not reasons to repeat design questions)
- Actual latest local commit/tree; exact digital lead color mapping.
- Whether horizontal T freezing matches original; exact behavior of cursor overlap selection, digital trace order.
- Exact model/revision-specific register mappings, threshold/coupling/offset/rates, serial/pulse-width trigger, holdoff and zoom.
- Original sample count discrepancies (1000 shown/documented vs 1024 captured), render behavior at long timebase, and precise pulse/frequency readout semantics. Resolve with source/help and targeted tests.
- No proprietary GUI artwork or binary required for implementation. Original help/reference photos are privately provided evidence.
