/*
 * MSO-19 for Linux
 * testgen/pic16f18446/dac_test.c - DAC waveform host tests
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

#include "dac_wave.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    unsigned seen[2]={0,0};
    for (unsigned shape=0; shape<2; shape++) {
        for (unsigned i=0;i<64;i++) {
            unsigned code=dac_code(i,shape);
            assert(code<=31);
            seen[shape] |= 1ul<<code;
            assert(dac_code(i+64,shape)==code);
            if (i>0 && i<32) assert(code>=dac_code(i-1,shape));
            if (i>32) assert(code<=dac_code(i-1,shape));
        }
        assert(dac_code(0,shape)==0);
        assert(dac_code(31,shape)==31);
        assert(dac_code(32,shape)==31);
    }
    assert(seen[0]==0xffffffffu);
    assert(dac_code(16,1)==15 || dac_code(16,1)==16);
    assert(dac_code(48,1)==15 || dac_code(48,1)==16);
    puts("PASS: both DAC shapes, 64 phases, 5-bit range, triangle all codes, monotonic halves");
    return 0;
}
