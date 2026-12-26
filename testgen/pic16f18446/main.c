/*
 * MSO-19 for Linux
 * testgen/pic16f18446/main.c - Hardware square-wave test generator
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

/* mso19 standalone test generator: PIC16F18446, 32 MHz HFINTOSC.
 * Timer0 hardware square wave, nominal 1 kHz on RC2 (PDIP pin 14).
 * No JAC dependencies. No other GPIO pins driven.
 */
#include <xc.h>

#pragma config FEXTOSC = OFF
#pragma config RSTOSC = HFINT1
#pragma config WDTE = OFF
#pragma config LVP = ON
#pragma config CP = OFF

void main(void)
{
    /* Use the established 32 MHz HFINTOSC clock configuration. */
    OSCFRQ = 0x06;
    OSCCON1 = 0x60;

    /* RC2 stays high impedance during PPS setup. */
    TRISC |= 0x04;
    ANSELC &= (unsigned char)~0x04;
    WPUC &= (unsigned char)~0x04;
    LATC &= (unsigned char)~0x04;

    /* Fosc/4 = 8 MHz; prescale 16 => 500 kHz.
     * 250 ticks per toggle => 500 us half period.
     * 8-bit mode, output postscaler 1:1.
     */
    T0CON0 = 0x00;
    T0CON1 = 0x44;
    TMR0H = 249;
    TMR0L = 0;

    /* Datasheet DS40001985B table 16-3: TMR0OUT = 0x17. */
    PPSLOCK = 0x55;
    PPSLOCK = 0xaa;
    PPSLOCKbits.PPSLOCKED = 0;
    RC2PPS = 0x17;
    PPSLOCK = 0x55;
    PPSLOCK = 0xaa;
    PPSLOCKbits.PPSLOCKED = 1;

    TRISC &= (unsigned char)~0x04;
    T0CON0 = 0x80;

    /* No interrupts, software delays or sleep needed. */
    for (;;) {}
}
