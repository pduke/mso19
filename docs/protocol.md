# Protocol notes — initial release

Reference for packet/register descriptions:
https://www.sigrok.org/wiki/Link_Instruments_MSO-19

Historical driver reference:
https://sourceforge.net/p/sigrok/mailman/sigrok-devel/?limit=250&page=18

Vendor's Raspberry Pi implementation and reference documentation:
https://www.linkinstruments.com/wiki/index.php/PiMSO19
https://github.com/tkrmnz/mso19fcgi

The implementation is written independently from protocol descriptions; no
third-party driver source has been included.

## Hardware observation

On Debian 12, an MSO-19.2 identified as 3195:f190, device revision 3.20,
bound to cp210x as /dev/ttyUSB0. A manual 460800 8N1 XON/XOFF status command
returned 0x21. Version 0.1.0 was then physically verified: list, info and status returned the expected identity and 0x21.

Default acquisition-bank status query: 40 4C 44 53 7E 22 40 7E.
The observed status word 0x2240 differs from the historical encoding for
register 2, value 0 (0x4240). The exact working frame is retained; it decodes
as value 0x80 by the historical formula. Do not assume that variant for
other registers.
Sample buffer request (documented encoding, not hardware-tested):
40 4C 44 53 7E 41 40 7E.
A status nibble 6 denotes data ready, nibble 1 idle; extended status bit
interpretations are not yet confirmed for revision 3.20.

Protocol reports 1024 records (3072 bytes). Each record contains a raw
10-bit analog code and eight simultaneous digital bits. Bit 6 is a data marker
in each byte, bit 7 ignored. Raw codes are not calibrated voltage values.
The USB serial encodes calibration and model/revision metadata; field splitting
is supported, but the physical conversion and revision-specific interpretation
remain to be verified.

## Roadmap
1. Confirm physical library status and identification.
2. Verify acquisition-control registers, safe defaults and capture timing for MSO-19.2.
3. Implement a software-triggered capture with inputs disconnected, validate data
   against known signals, then verify calibration and sample rates.
4. GTK4 waveform display: analog and eight logic channels.
5. I2C, SPI, UART decoding; triggering; pattern generator and TDR after validation.
6. Packaging and public release.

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
