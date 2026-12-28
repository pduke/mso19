# MSO-19.2 for Linux — User guide

## Getting started

See the [README](../README.md) for build and installation instructions. Connect the MSO-19.2 by USB, close other instrument applications, and launch the installed application from the menu (or run `mso19`). For a source build, run `./mso19`.

**Scan** refreshes the device list. Choose the instrument, connect a known low-voltage signal and circuit ground, select the matching physical probe factor (1× or 10×), choose Auto trigger and Auto sample rate, and press **Run**. **Stop** holds the displayed record.

Use the manufacturer's electrical input ratings. A displayed voltage range or software probe factor does **not** provide electrical protection. Do not connect hazardous or unknown voltages.

For a known 0–3.3 V, 250 Hz test waveform:

| Control | Starting value |
|---|---|
| Display | MSO |
| Physical/software probe | 10× |
| Coupling | DC |
| V/div | 500 mV or 1 V |
| View center | +1.6 V |
| Time/div | 1 ms/div |
| Sample rate | Auto |
| Trigger | Analog edge, Rising, +1.6 V |
| Mode / position | Auto / Pre 50% |

Expect about 2.5 periods across the 10 ms plot. Individual ADC steps may be visible.

## Display and acquisition

| View | Display |
|---|---|
| MSO | Analog waveform and eight synchronized digital inputs |
| Scope | Analog waveform only |
| Digital | Eight digital inputs only |

Change views without stopping acquisition. G/g, 0 (including keypad 0) and F5 toggle Run/Stop when not editing a field.

Drag the vertical divider to change the width of the control column. Scroll the control column or the two measurement rows when needed; the overlay scrollbars expand on hover.

The status line reports the frame number, sample rate, frame rate, trigger type and pending changes. A held record may remain visible while the next configuration takes effect. A forced capture is not evidence of a real external trigger.

## Horizontal controls

**Time/div** sets the time per one of ten divisions. A standard setting selects Auto sample rate; **Full record** instead displays the entire captured interval at the selected rate. Auto selects the fastest available compatible rate. A manual rate too fast for the current timebase switches to Full record rather than inventing missing samples.

The **Position** slider pans within the captured samples when the selected window is shorter than the record. It does not change the hardware trigger position.

| Time/div | Display span | Notes |
|---|---:|---|
| 5 ms | 50 ms | Auto selects nominal 20 kS/s |
| 10 ms | 100 ms | Fast-mode clock |
| 20–500 ms | 0.2–5 s | Experimental slow clocks |
| 1 s | 10 s | Nominal 100 S/s, approximately 10.23 s record |

The display uses the rate of the actual held record until the next capture arrives. Only the 500 kS/s setting has an independent frequency measurement; other rates are nominal or provisional. Use adequately sampled signals and beware of aliasing. No samples are repeated or extrapolated.

The vertical Time/div slider follows the dropdown; up selects longer intervals, down selects shorter intervals, and the bottom detent selects Full record.

## Vertical controls

- **V/div:** Volts per division at the probe tip, with eight vertical analog divisions. The vertical slider increases V/div upward and sensitivity downward.
- **View center (V):** Software adjustment of the voltage at screen center. **Zero** returns it to 0 V.
- **Probe:** Match the actual physical 1×/10× attenuation.
- **Coupling:** Requests the hardware AC/DC setting. DC is bench-tested; AC behavior still requires physical verification.

**ADC CLIP** indicates that samples have reached the acquisition rails. Changing V/div or View center cannot recover clipped samples or alter the physical input range. Stop acquisition before changing physical probe settings.

## Triggering

| Mode | Operation |
|---|---|
| Auto | Waits briefly for a trigger; forces a capture if needed |
| Normal | Waits for a hardware trigger, displays a record, then re-arms |
| Single | Waits for a hardware trigger, captures once, and holds the record |

Normal and Single do not force a capture. Stop or a change to acquisition settings can cancel a wait; transport and post-trigger fill errors retain timeouts.

**Analog edge** selects Rising or Falling and a level within the waveform's amplitude. The numerical level, vertical Trigger slider and horizontal orange T line adjust the same voltage. **Stabilize** aligns the traces to a detected threshold crossing within the captured record; turn it off if alignment jumps. Digital triggering bypasses analog stabilization.

**Digital pattern** uses eight characters from D7 through D0:

| Character | Meaning |
|---|---|
| 0 | Low |
| 1 | High |
| X | Don't care |

At least one bit must be constrained. Examples: `XXXXXXX1` matches D0 high; `XXXXXXX0` matches D0 low; `XXXXXX10` matches D1 high and D0 low. The analog trigger level is inactive in Digital pattern mode. D0 patterns have been checked on hardware; other combinations and match-edge semantics need further testing.

**Trigger position:** Pre 20%, Pre 50%, Pre 80%, or drag the vertical T line for a custom position (raw hardware request 3–1020). 

Acquisition settings can be adjusted while running. Invalid digital-pattern edits retain the last valid pattern. Changes cancel an active record if necessary, check for idle, then re-arm. The last complete frame may be dimmed pending a fresh record. Device selection and Scan are locked while acquisition owns the port.

To capture an intermittent clock, use Digital view, D0, pattern `XXXXXXX1`, Rising, Single and a short enough timebase to resolve the clock. Wait for the trigger-wait status before generating the burst.

## Autosetup

Press **Autosetup** while stopped or running. It searches supported sample clocks and verifies a periodic signal with a fresh record.

- Scope searches analog only; Digital searches raw D0–D7; MSO prefers analog and can fall back to digital.
- Selects Auto sample rate, a Time/div showing about four periods, Auto trigger, Rising, Pre 50%, centered pan and Stabilize off.
- For analog, selects suitable V/div, View center and midpoint trigger level. In MSO with a digital trigger, it also fits usable analog samples. Digital-only preserves analog settings.

The probe factor, coupling, view mode, cursors and Setup preferences are preserved. Acquisition continues after a successful setup. Acquisition controls are temporarily locked during the search. Cancel, no suitable signal or timeout retains prior settings and trace; Stop cancels and stops. The search has a 60-second deadline (an ongoing transport transaction may take additional time to finish).

DC, clipping, insufficient amplitude, noise, irregular pulses and poorly resolved signals may not qualify. A trigger not observed during verification is reported rather than claimed as confirmed.

## Cursors and measurements

| Marker | Function |
|---|---|
| Vertical A/B | Time positions relative to the trigger or buffer start |
| Horizontal A/B | Voltage at the marker's screen position |
| Vertical T | Trigger-time reference and requested position |
| Horizontal T | Analog trigger voltage |

Drag near a line. A/B can move during acquisition; choose A or B and use arrows for fine adjustment (1/100 division per step, hold to repeat). T temporarily dims/freezes the trace while dragging and applies the request on release. The voltage markers stay within the analog area; Digital view shows time markers only.

A−B gives the difference between cursor times and voltage positions. Horizontal A/B readings are not the waveform voltage at the vertical A/B positions; use V@A and V@B for that measurement.

The first row defaults to mean, min, max, Vpp, frequency, period and duty across the entire record. Setup can select additional metrics and sample regions. Timing values are estimates based on sampled crossings. Unavailable measurements show `--`.

## Setup and preferences

Open **Setup** in the toolbar. Changes apply immediately and are saved automatically.

| Tab | Options |
|---|---|
| Colors and Lines | Trace/grid/background/text/cursor colors, line styles and widths |
| Logic Analyzer | D0–D7 aliases (1–12 printable ASCII characters), display inversion, pulse width and high-to-high/low-to-low frequency annotations |
| Cursors | Individual line visibility and readout groups |
| Measurements | Select metrics and entire buffer, A–B, A–T or B–T regions |
| Miscellaneous | Trigger-relative/buffer-relative time, time/sample index, sample-rate display |
| About | Version, license, project link and selected instrument |

Inversion and aliases affect the display, not trigger patterns or raw decoder data. Logic thresholds are fixed to the vendor default pending verification. Hidden cursors retain their positions. Incomplete intervals, clipping, undersampling and out-of-record points can make measurements unavailable.

Median uses the middle calibrated sample value(s). Analog timing uses 40%/60% Schmitt crossings; cycle count includes complete rising-to-rising cycles, and pulse count complete high pulses. Rise/fall times use complete 10%–90% transitions with linear interpolation. V@A/B interpolates the waveform at the time cursor independently of region. None of these is a traceably calibrated timing measurement.

Preferences are stored in `~/.config/mso19/settings.conf` (or `$XDG_CONFIG_HOME/mso19/settings.conf`). Device selection, display, acquisition settings, cursors, Setup, decoder selections, window geometry and control-column width persist. The application starts stopped.

## SPI decoder

Open **SPI** in the toolbar. The separate decoder uses the complete 1024-sample raw digital record, whether live or held, in any display mode. It does not modify acquisition. Set distinct channels matching the wiring:

| Wire | Default |
|---|---|
| SCLK | D0 |
| MOSI | D1 |
| MISO | D2 |
| CS | D3, active low |

Choose None for unused data wires (at least one data wire is required) or CS when absent. Select word length (1–32 bits), MSB/LSB first, CS polarity and SPI mode:

| Mode | Clock idle | Sampling edge |
|---|---|---|
| 0 | Low | Rising |
| 1 | Low | Falling |
| 2 | High | Falling |
| 3 | High | Rising |

Rows report transaction number, first sampling-edge time/index, bit count and hexadecimal data. **OK** means complete and framed with no observed timing risk. **partial** means an incomplete word; **unaligned** means a missing or ambiguous CS boundary; **timing?** identifies inadequate observed edge separation or coincident data/clock/CS changes. The summary reports active CS at capture boundaries. No missing bits are invented.

Use at least ten samples per clock cycle, preferably more for narrow pulses. A lack of warning does not prove adequate resolution. Hardware SPI pattern triggering is not implemented.

## I²C decoder

Open **I²C** in the toolbar. It uses the complete actual raw record, live or held, without changing acquisition. Defaults are D0=SCL and D1=SDA; select distinct channels with proper bus pull-ups and common ground.

The table reports transaction, sample/time, START, repeated START, STOP, 7-bit address, direction, data and ACK/NACK. For example, raw addresses 0xD0/0xD1 are displayed as 0x68 Write/Read. A final NACK during a read can be normal. A 10-bit address prefix is shown raw; the complete 10-bit address is not reconstructed.

Clocks before an observed START are ignored for byte assembly. Missing STOP, partial data/ACK and unframed events are flagged. Coincident rising SCL/SDA changes and one-sample clock phases are timing warnings; coincident falling SCL/SDA changes are counted separately as a data-setup advisory. Ten samples per clock cycle is the recommended minimum; fewer is flagged as low margin. OK cannot rule out missed edges or aliasing.

For a known slow bus, use Digital view, Auto rate, 100 µs/div (nominal 1 MS/s), and Single. With D0=SCL and D1=SDA, `XXXXXX01` with rising pattern match can capture SDA low while SCL is high. This is raw digital triggering, not dedicated START detection. Arm while idle, then initiate a short transaction. Use a 100 kHz or slower clock (50 kHz gives more margin). Longer transfers may be truncated.

SPI and I²C settings persist across sessions; channel changes re-decode the held record.

## Command-line diagnostics and capture

Close the GUI before using the same device with the CLI. For an installed package, use `mso19ctl` instead of `./mso19ctl`.

```sh
./mso19ctl list
./mso19ctl info
./mso19ctl status
./mso19ctl --device /dev/ttyUSB0 status
./mso19ctl capture > capture.csv
./mso19ctl --stats capture
./mso19ctl --count 20 stream
./mso19ctl buffer > capture.csv
```

`capture` forces a 1024-sample raw CSV record at nominal 500 kS/s; `--stats capture` produces a one-line summary. `stream` repeatedly captures and reports statistics. `buffer` reads already-ready samples without starting a new capture. `--dac` overrides the raw DAC code (0–1023) for experimental capture/stream diagnostics, not calibrated vertical offset. Leave the factory-derived default for normal use.

## Troubleshooting

| Symptom | Check |
|---|---|
| Device missing / cannot open | USB, Scan, permissions and competing programs |
| No trace | Acquisition mode, trigger level/pattern, signal, probe and timebase |
| Protocol error | Stop, close the GUI, power-cycle instrument, reconnect; record the status byte |
| Trace clipped or off-screen | Check physical attenuation and input rating, adjust View center/V/div; clipping requires changing the actual input |
| Analog trigger jumps | Check level/edge, compare Stabilize off |
| Digital pattern unstable | Check wiring, pattern and electrical levels |
| Decoder partial/unaligned/timing warning | Adjust CS/framing and trigger position; select adequate rate or slow the bus |
| Readout/control clipped | Widen the divider or use the overlay scrollbars |

For bug reports, include model/revision, version, signal and probe details, acquisition settings, screenshot and terminal output:

```sh
./mso19 2>&1 | tee mso19-ui.log
```

See the [protocol reference](protocol.md) for instrument details.
