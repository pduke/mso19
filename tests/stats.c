/*
 * MSO-19 for Linux
 * tests/stats.c - CLI statistics tests
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

/* Include CLI implementation so the private statistics formatter can be
 * exercised with deterministic synthetic input, without instrument access. */
#define main mso19_cli_main
#include "../cli/main.c"
#undef main

int main(void)
{
    mso19_sample samples[MSO19_SAMPLES] = {0};
    for (unsigned i = 0; i < MSO19_SAMPLES; i++) {
        samples[i].analog_raw = (uint16_t)i;
        samples[i].digital = (uint8_t)i;
    }
    print_stats(samples, 512);
    return 0;
}
