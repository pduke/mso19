/*
 * MSO-19 for Linux
 * testgen/pic16f18446/dac_wave.h - DAC waveform sample tables
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

#ifndef DAC_WAVE_H
#define DAC_WAVE_H
#include <stdint.h>

/* 64 equally spaced phase samples, positive-only 5-bit DAC codes.
 * Phase zero is the bottom of either waveform. */
static const uint8_t sine_codes[64] = {
     0,  0,  0,  1,  1,  2,  3,  4,
     5,  6,  7,  8, 10, 11, 12, 14,
    15, 17, 19, 20, 21, 23, 24, 25,
    26, 27, 28, 29, 30, 30, 31, 31,
    31, 31, 31, 30, 30, 29, 28, 27,
    26, 25, 24, 23, 21, 20, 19, 17,
    16, 14, 12, 11, 10,  8,  7,  6,
     5,  4,  3,  2,  1,  1,  0,  0
};

static inline uint8_t dac_code(uint8_t phase, uint8_t sine)
{
    phase &= 63u;
    if (sine) return sine_codes[phase];
    return phase < 32u ? phase : 63u-phase;
}
#endif
