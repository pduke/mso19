# mso19

Standalone native Linux software for the Link Instruments MSO-19 mixed-signal instrument. Independent of JAC, Wine, Sigrok and Windows.

Current tested release: 0.3.3 (digital pattern triggering). First target: MSO-19.2 (USB 3195:f190).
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
