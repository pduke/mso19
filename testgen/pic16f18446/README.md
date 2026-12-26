# MSO-19 test generator — PIC16F18446

Standalone firmware for the 20-pin DIP PIC16F18446 at 3.3 V.
Independent of JAC, with no library dependencies. XC8 and device pack
paths default to the established installation on the i5.

## Build from the mso19 repository root

    make -C testgen/pic16f18446

Result: testgen/pic16f18446/.build/testgen.hex.

## Program

Leave the existing JRLC source and HEX intact so it can be restored later.
Programming this image replaces the PIC's existing application. Erase may
also affect data EEPROM; preserve needed data before programming.

    ../JAC/examples/jpic/.build/host/jpicdude -p pic16f18446 -P /dev/ttyACM0 -w testgen/pic16f18446/.build/testgen.hex --erase

Use the existing PIC programmer; no JAC software dependency. Verify the
programmer port if it has changed.

## Wiring and test

With the board off, verify that RC2 (pin 14) is unused and not connected to
another output. Connect the MSO-19 logic input D0 directly to RC2 and the
analog probe to the same pin. Connect both instrument grounds to actual
circuit ground (VSS, pin 20); never a GPIO used as ground. Use the existing
isolated low-voltage 3.3 V supply. Other signal pins are not actively driven
by this firmware. Leave the JRLC measurement circuit disconnected from
the signal output.

For the analog input, use physical 10x attenuation and select 10x in mso19;
our current centered ADC range is only about +/-2.2 V at 1x. Select
1 V/div (the current GUI expresses V/div at the probe tip). Do not just
select software 10x without matching physical attenuation. If a 10x probe
is unavailable, test digital only first.

Run mso19. At the measured 500 kS/s setting, expect approximately 250 samples per
half-cycle, 500 samples per period for a 1 kHz square wave. Expect D0 to be high during the
analog high plateau and low during its low plateau. The internal HFINTOSC
has tolerance, so this is a functional timing check, not a traceable
frequency calibration. D0 triggering has been observed on the bench; other channels and threshold settings still need validation.

Timer0 uses Fosc/4 divided by 16 with 250 counts per output toggle.
The CPU does not generate the signal in software.
Reference: Microchip DS40001985B, sections 16 and 18,
https://ww1.microchip.com/downloads/en/DeviceDoc/40001985B.pdf

The owner compiled and ran the square generator on the i5; the reference frequency measured 1002 Hz on a Fluke 179.

## DAC triangle / sine test (dacgen)

The regular square-wave target is unchanged. Build the additional firmware:

    make -C testgen/pic16f18446 test
    make -C testgen/pic16f18446 dac
    ../JAC/examples/jpic/.build/host/jpicdude -p pic16f18446 -P /dev/ttyACM0 -w testgen/pic16f18446/.build/dacgen.hex --erase

As before, programming replaces the current PIC application. Verify the
programmer port and use the existing JAC-built programmer executable (not a copied installation).

With the board powered off, isolate the previous JRLC circuit and verify
the following PIC pins are free of other signals. Program before attaching
the DAC probe. Disconnect the programmer (particularly ICSPDAT) after
programming, before powering the board for measurement. Keep the PIC's
normal 3.3 V supply and actual VSS ground connected.

* RA0 (pin 19), DAC1OUT1: analog probe, actual 10x attenuation.
* RC2 (pin 14): optional MSO-19 D0 phase marker.
* RA2 (pin 17): waveform selection input. Leave open for triangle;
  connect to VSS through 4.7 kΩ for sine. Internal weak pull-up enabled.
  Select on the fly, no reflash needed; the form changes at the next period.
* VSS (pin 20): common analog and digital instrument ground.

The DAC uses VDD/VSS references; it has 32 levels and an ideal maximum
31/32 * VDD (3.197 V at 3.3 V supply). The output is unbuffered and high
impedance. Use only a high-impedance 10x scope probe for the exploratory
test, and no other load. A suitable unity-gain buffer is recommended for
accurate measurements or driving other circuitry (datasheet section 33.3).
RA0 shares ICSP **data**, not clock, on the 20-pin device (Table 3).

Start at 500 mV/div, view center +1.60 V, time 1 ms/div, Auto sample rate,
rising trigger +1.60 V. Both waveforms use a nominal 250 Hz clock (64
points spaced 62.5 us). D0 is high during the increasing half-cycle and
low during the decreasing half-cycle. Visible quantization steps are
expected. This is an electrical instrumentation signal, not an audio output.

The host test validates both waveform tables, code range and phase sequence.
The owner has built and operated the DAC generator on the real PIC. The exact DAC settling and voltage accuracy still require characterization. See
Microchip DS40001985B, Table 3 and sections 7.7.11, 18, 33, and 40.4.10:
https://ww1.microchip.com/downloads/en/DeviceDoc/40001985B.pdf
