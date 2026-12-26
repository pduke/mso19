/*
 * MSO-19 for Linux
 * tests/unit.c - Instrument library unit tests
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

#include "mso19.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    assert(mso19_encode_register(2, 0) == 0x4240);
    assert(mso19_encode_register(1, 0) == 0x4140);
    for (unsigned a = 0; a < 16; a++) {
        for (unsigned v = 0; v < 256; v++) {
            uint16_t w = mso19_encode_register(a, v);
            assert(((w >> 8) & 15) == a);
            assert(((w & 63) | ((w >> 6) & 192)) == v);
            assert(((w >> 6) & 1) != ((v >> 5) & 1));
            assert(((w >> 14) & 1) != ((v >> 7) & 1));
        }
    }
    mso19_info i = {0};
    assert(!mso19_parse_serial("4296334450360000799", &i));
    assert(i.calibration_valid && i.vbit_raw == 42963 && i.dac_offset == 344);
    assert(i.offset_range == 503 && i.model == 6 && i.revision == 0 && i.serial_number == 799);
    assert(mso19_parse_serial("123", &i) < 0 && !i.calibration_valid);
    assert(mso19_parse_serial("42963344503600007x9", &i) < 0);
    uint8_t raw[MSO19_BUFFER_BYTES];
    mso19_sample samples[MSO19_SAMPLES];
    for (unsigned j = 0; j < MSO19_SAMPLES; j++) {
        unsigned d = (j * 17u) & 255u;
        raw[3*j] = 0x40 | (j & 63);
        raw[3*j+1] = 0x40 | (d & 3u) << 4 | (j >> 6);
        raw[3*j+2] = 0x40 | (d >> 2);
        if (j & 1) raw[3*j] |= 0x80;
    }
    assert(!mso19_decode_samples(raw, sizeof raw, samples));
    for (unsigned j = 0; j < MSO19_SAMPLES; j++) {
        assert(samples[j].analog_raw == j);
        assert(samples[j].digital == ((j * 17u) & 255u));
    }
    assert(mso19_decode_samples(raw, sizeof raw - 1, samples) < 0);
    raw[100] &= ~0x40;
    assert(mso19_decode_samples(raw, sizeof raw, samples) < 0 && errno == EPROTO);
    assert(!strcmp(mso19_status_name(0x21), "idle"));
    assert(!strcmp(mso19_status_name(0x36), "data ready"));
    puts("PASS: 4096 register encodings, serial fields, all ADC codes, digital bytes, malformed data");
}
