/*
 * MSO-19 for Linux
 * testgen/pic16f18446/dac.c - DAC triangle and sine test generator
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

/* MSO-19 electrical waveform test generator, PIC16F18446 at 3.3 V.
 * RA0 (PDIP pin 19) = 5-bit DAC1OUT1; RC2 (pin 14) = phase sync.
 * RA2 (pin 17) = input with weak pull-up: open triangle, ground sine.
 * Disconnect ICSP data/programmer after flashing before measuring DAC.
 */
#include <xc.h>
#include <stdint.h>
#include "dac_wave.h"

#pragma config FEXTOSC = OFF
#pragma config RSTOSC = HFINT1
#pragma config WDTE = OFF
#pragma config LVP = ON
#pragma config CP = OFF

void main(void)
{
    OSCFRQ = 0x06;
    OSCCON1 = 0x60;

    /* RA0 dedicated analog DAC output, RA2 high impedance mode input. */
    TRISA |= 0x05;
    ANSELA |= 0x01;
    ANSELA &= (uint8_t)~0x04;
    WPUA &= (uint8_t)~0x01;
    WPUA |= 0x04;

    /* RC2 software phase marker: high on increasing half-cycle. */
    TRISC |= 0x04;
    ANSELC &= (uint8_t)~0x04;
    WPUC &= (uint8_t)~0x04;
    LATC &= (uint8_t)~0x04;
    TRISC &= (uint8_t)~0x04;

    /* DAC with VDD/VSS references, output enabled at RA0.
     * Data sheet DS40001985B sections 33.7.1/.2. */
    DAC1CON1 = 0;
    DAC1CON0 = 0xa0;

    /* Fosc/4=8 MHz; prescale 2, 250 counts per match = 62.5 us.
     * Each full waveform is 64 ticks = 4 ms, nominal 250 Hz.
     * Poll hardware match flag (Timer0 8-bit periodic mode).
     * No interrupts, software delays or extra libraries required. */
    T0CON0 = 0;
    T0CON1 = 0x41;
    TMR0H = 249;
    TMR0L = 0;
    PIR0bits.TMR0IF = 0;

    uint8_t phase = 0;
    uint8_t sine = (PORTA & 0x04u) == 0;
    DAC1CON1 = dac_code(phase,sine);
    LATC |= 0x04;
    T0CON0 = 0x80;

    for (;;) {
        while (!PIR0bits.TMR0IF) {}
        PIR0bits.TMR0IF = 0;
        phase = (phase + 1u) & 63u;
        /* Change shape only at a full-period boundary. */
        if (phase == 0) sine = (PORTA & 0x04u) == 0;
        DAC1CON1 = dac_code(phase,sine);
        if (phase < 32u) LATC |= 0x04;
        else LATC &= (uint8_t)~0x04;
    }
}
