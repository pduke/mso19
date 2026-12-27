# MSO-19.2 protocol reference

This reference describes the implementation for the tested MSO-19.2 (model 6/revision 0, USB ID `3195:f190`). Historical sources may refer to other MSO-19 models. Their inclusion does not establish compatibility with the original MSO-19 or MSO-19.3.

Reference for packet/register descriptions:
https://www.sigrok.org/wiki/Link_Instruments_MSO-19

Historical driver reference:
https://sourceforge.net/p/sigrok/mailman/sigrok-devel/?limit=250&page=18

Vendor's Raspberry Pi implementation and reference documentation:
https://www.linkinstruments.com/wiki/index.php/PiMSO19
https://github.com/tkrmnz/mso19fcgi

The implementation is written independently from protocol descriptions; no
third-party driver source has been included.

## Current implementation (v0.3.10)

The tested MSO-19.2 identifies as USB 3195:f190, model 6/revision 0, serial 000799. On Debian 12 the cp210x driver exposes it as a serial device. The library configures 460800 baud, 8N1, software flow control disabled.

- Status request: `40 4C 44 53 7E 42 40 7E` (register 2, zero data).
- Sample buffer request: `40 4C 44 53 7E 41 40 7E` (register 1, zero data).
- A low status nibble 1 denotes idle; 6 denotes data ready. Persistent acquisition also examines the low five bits for normal-trigger ready.
- A capture consists of 1024 simultaneous records (3072 bytes) containing a raw 10-bit analog code and eight digital bits. Bit 6 is a data marker in each byte, bit 7 ignored. Analog code decreases as input voltage increases. USB serial metadata contains calibration and board identification.

### Acquisition bank registers used

| Register | Current use |
|---|---|
| 1 | Sample buffer request |
| 2 | Status request |
| 3–4 | Trigger configuration word, low then high byte |
| 5–6 | Logic pattern and ignore mask |
| 7–8 | Raw trigger position, low then high byte (3–1020) |
| 9–10 | Sample clock word, high then low byte |
| 11 | Initial pulse-width value 4 (not user-adjustable) |
| 12–13 | DAC command, high then low byte |
| 14 | Acquisition control, reset, DAC load and arm/force operations |
| 15 | Bank selection; bit 5 enables experimental slow mode in bank 0 |

Live clock, analog trigger and raw position writes are serialized between records and check idle before and after each change. The v0.3.9 candidate allows live source, pattern and edge changes after the acquisition FSM is idle. Cooperative cancellation issues the existing reset/enable sequence, verifies an idle status before allowing reuse, and returns ECANCELED; any other error invalidates the configuration. The digital trigger uses registers 5/6 and the trigger word; 1 bits in the ignore mask indicate don't-care inputs. The driver does not program output modes or persistent calibration.

### Current clock table

Effective rates refer to the tested MSO-19.2 implementation, not universal rates for all revisions.

| Mode | S/s | Clock word | Evidence |
|---|---:|---|---|
| Fast | 1000000 | 0362 | Visually checked |
| Fast | 500000 | 03c6 | Measured ~499497 S/s |
| Fast | 250000 | 078e | Visually checked |
| Fast | 200000 | 07f2 | Provisional |
| Fast | 100000 | 0fe6 | Visually checked |
| Fast | 50000 | 1fce | Provisional |
| Fast | 25000 | 3f9e | Provisional |
| Fast | 20000 | 4f86 | Provisional |
| Fast | 10000 | 9f0e | Provisional |
| Slow | 5000 | 03c6 | Provisional |
| Slow | 2500 | 078e | Provisional |
| Slow | 1000 | 0fe6 | Provisional |
| Slow | 500 | 1fce | Provisional |
| Slow | 250 | 3f9e | Provisional |
| Slow | 100 | 9f0e | Provisional |

See [Testing](TESTING.md) for the verification procedure and [Roadmap](ROADMAP.md) for planned protocol work.

## Historical investigation notes

The following sections describe the evolving work, not necessarily current code. The first manual serial communication used XON/XOFF and returned 0x21 with status frame `40 4C 44 53 7E 22 40 7E`. The 0x2240 word encodes register 2/value 0x80 under the historical formula. That variant was superseded by the zero-data request in v0.1.3.

## Version 0.1.1: experimental capture
The historical clock table maps 0x0362 to nominal 1 MS/s with slow mode off.
We select acquisition bank 0, pulse reset, check idle, set clock registers 9/10,
DAC offset registers 12/13, trigger midpoint registers 3/4 and initial trigger
parameters. Control register 14 uses ADC enable (0x10), controller reset (0x01),
arm (0x02), and forced trigger (0x08) with return to enable-only state.
The sample request follows the data-ready status. All configuration values and
timing remain experimental on model 6/revision 0; no pattern outputs configured.
The original verified status packet is retained throughout.

## Version 0.1.2: DAC characterization

0.1.1 hardware test succeeded with 1024 records and status 0x36.
At raw DAC setting 344, probe REF had median 34, average 33.884 ADC
counts and range 30..36. A previous grounded capture had median 34.
We expose manual raw DAC codes without changing the USB calibration field,
capture sequence, sampling rate, or bit decoder. The goal is to empirically
find the reference midpoint; the mapping may be nonlinear or clipped.

## Version 0.1.3 corrections

Vendor MIT-licensed PiMSO19 reference: https://github.com/tkrmnz/mso19fcgi/blob/master/main.c
The earlier reverse-engineered acquisition procedure omitted the DAC load
strobe. The vendor references show control register 14 values 0x50 followed
by 0x10 for ADC reset, 0x30 for DAC load, 0x03c6 clock code at 1 MS/s,
DC coupling bit 0x80, logic threshold word 0x8fff for 3.3 V logic family,
and status register 2 with zero data (0x4240). We now use those documented
operations, with separate bounded writes, explicit settling delays and an
experimental force-trigger pulse. Register 7/8 position remains zero pending
verification. Changes are based on protocol facts and independently implemented.
Prior exact working status frame 0x2240 (value 0x80) remains historical only.
Software flow control disabled as in vendor source. DAC override range unchanged.
No user calibration fields are written persistently.

## Version 0.1.4: persistent acquisition

Complete vendor main.c provided by owner confirms register 7 is trigger
position low byte and register 8 high byte; at 1 us the default position
is 500 + 3. The vendor decoder independently confirms our sample layout.
Persistent stream configures once and waits 2 seconds after setting DC coupling.
It accepts ready status only if low 5 bits equal 0x16, per vendor implementation.
The trigger force is still experimental: vendor PiMSO19 does not implement it.
The existing one-shot behavior is retained as a comparison.

## Physical validation of persistent acquisition

At factory DAC 344, REF yielded 20/20 normal-trigger frames (13.48 fps)
with frame mean around 511.32 counts. With a 1.686 V AA cell and a 1x
probe, the two polarities gave means of 120.568 and 903.551 counts,
all ten acquisitions successful with auto force (~7.5 fps). The measured
slope magnitude of 4.3066 mV/count agrees within 0.24% with the factory
4.2963 mV/count. The signal polarity is inverted in the ADC data.
The initial GUI uses volts = (512 - raw) * vbit_raw / 10000000 * probe.
The sample clock remains nominal, and the digital channels await testing
with an applied logic signal.

## MSO-19.2 sample-rate measurement (0.2.2)

PIC16F18446 Timer0 square wave measured 1002 Hz on a Fluke 179.
At clock word 0x03c6, consecutive rising edges in captured samples
were separated by 498 and 499 samples. Estimated sample frequency
1002 * 498.5 = 499497 samples/sec, consistent with 500 kS/s (0.10%
difference). The older reference labels this setting 1 MS/s; our
physical MSO-19.2 differs by a factor of two. This is the measured
effective sample rate, not a universal correction for all revisions.

Clock word    Legacy label     MSO-19.2 rate
0x078e        500 kS/s         250 kS/s (provisional)
0x03c6        1 MS/s           500 kS/s (bench checked)
0x0362        2 MS/s           1 MS/s (provisional)

No other setup register changes between these settings. Test each rate
against the known-frequency signal before treating it as calibrated.

## 0.3.5 live position candidate

The existing documented acquisition-position registers 7 (low byte) and
8 (high byte) are now changed only between complete records. The setter
checks idle status, writes just both position bytes, pauses 10 ms, and
checks idle status again. At that version, unsupported positions outside 205–819 were rejected (superseded by 3–1020 in 0.3.6)
without I/O; uncertain controller state invalidates the current configuration.
PTY simulation verifies exact bytes for sample 650 (0x028a), no extra reset
or DAC traffic, busy/final status rejection and range validation.
At that checkpoint this sequence was not yet physically verified; no newly inferred registers
or output settings are used.

## 0.3.6 slow mode (experimental)

The owner's previously supplied mso19-vendor-main.c, CalcRateMSBLSB(),
provides six active slow settings. It selects bank 0 with register 15
bit 5 set. The vendor sample intervals are 0.1, 0.2, 0.5, 1, 2, and
5 milliseconds, with clock words 03c6, 078e, 0fe6, 1fce, 3f9e, and 9f0e
respectively. Applying the existing board's measured factor-of-two yields
estimated effective rates of 5000, 2500, 1000, 500, 250, and 100 S/s.
The slow divisor itself and all slow timing values remain bench unverified.
The vendor's 10 ms setting is commented out; we do not program it.
The older sigrok notes also identify R15 bit 5 as the likely slow-mode bit:
https://sigrok.org/wiki/Link_Instruments_MSO-19

Live clock writes include R15 when crossing the slow/fast boundary. Startup
reset selects bank 0, then the slow clock configuration sets R15=0x20 if
needed. Register 15 bank bits stay zero. The capture-level deadline allows
two nominal buffers plus the ordinary transaction timeout; the serial
transaction deadline is unchanged. Cancellation writes the existing
reset-FSM and enable-ADC sequence, and returns ECANCELED. Hardware validation
of cancellation, rates and slow normal/auto triggers remains necessary.

Expanded raw trigger position range 3–1020 preserves a small pipeline margin.
The vendor ConfigureTriggerPosition adds 3 to normal-rate positions; the
driver retains the existing raw-position convention and does not try to
apply a second undocumented offset. All writes still use the idle checks.


## 0.3.20 Normal/Single wait and reset diagnostics

Normal/Single call the prepared triggered-capture API. This uses the existing
arm sequence and status/buffer requests, without a force pulse. States 3/4
are treated as waiting for the hardware trigger, 5 as triggered and filling,
and 6 as ready (with ADC-enabled bit required). Each serial transaction
retains its deadline; the post-trigger fill deadline is measured from the
first observed state 5. A slow clock retains the existing extra buffer-fill
allowance. A cooperative Stop or reconfiguration still requires verified idle
after the existing cancellation sequence. Auto and legacy forced capture use
their original policies.

After startup reset (existing register sequence), recognizable non-idle
states 3–6 may be polled for a nominal 500 ms settling interval, subject
to the per-request timeout. No configuration or arm writes proceed until
a valid idle state is observed. Malformed/unknown states and persistent
non-idle status remain fatal. The last actual reset reply is retained for
diagnostics. This is a conservative recovery candidate, not proof of
the cause of the owner's intermittent reset failure.


## 0.3.21 pending-ready recovery

Owner observed repeatable post-reset status 0x36 (data ready, ADC enabled).
The ADC reset sequence need not acknowledge or clear a completed acquisition.
Before further configuration, a valid ready state (low five bits 0x16) at
initial status or after ADC reset permits exactly one complete buffer request.
Validate all 3072 bytes with the existing decoder and discard the old samples.
If the subsequent status is idle, proceed. If it still indicates ready, issue
the same FSM reset and ADC enable writes as cooperative cancellation
(R14=0x91, then 0x90, with existing AC/DC handling). Require verified idle
after bounded settling; do not repeatedly read stale buffers or reconfigure
an uncertain controller. Other initial busy states are still rejected.
Malformed replies, transport errors and persistent non-idle are errors.
This uses only existing verified protocol operations; the recovery sequence
has host simulation coverage. Owner subsequently demonstrated repeated successful Single captures in v0.3.21; recovery specifically without a power-cycle has not been explicitly confirmed. See TESTING.md for the observed SPI result.
