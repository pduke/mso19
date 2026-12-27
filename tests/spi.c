/*
 * MSO-19 for Linux
 * tests/spi.c - Sampled SPI regression tests
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */
#include "spi.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static mso19_sample samples[MSO19_SAMPLES];
static spi_result result;
static size_t n;
static unsigned signal;
static spi_config c={0,1,2,3,0,8,0,0};

static void wire(int pin,unsigned value)
{
    if (pin==SPI_UNUSED) return;
    signal=(signal&~(1u<<pin))|(value<<pin);
}
static void hold(unsigned ticks)
{
    while (ticks--) {
        assert(n<MSO19_SAMPLES);
        samples[n++].digital=(uint8_t)signal;
    }
}
static void reset(void)
{
    n=0;signal=0;
    wire(c.clock,(unsigned)c.mode>>1);
    wire(c.cs,!c.cs_high);
    hold(5);
}
static void select_bus(void)
{
    wire(c.cs,c.cs_high); hold(5);
}
static void deselect_bus(void)
{
    wire(c.cs,!c.cs_high); hold(5);
}
static void send(uint32_t mo,uint32_t mi,unsigned count,unsigned half)
{
    unsigned idle=(unsigned)c.mode>>1;
    for (unsigned i=0;i<count;i++) {
        unsigned shift=c.lsb_first?i:count-1-i;
        if (!(c.mode&1)) {
            wire(c.mosi,(mo>>shift)&1u); wire(c.miso,(mi>>shift)&1u);
            hold(half);
        }
        wire(c.clock,!idle);
        if (c.mode&1) {
            wire(c.mosi,(mo>>shift)&1u); wire(c.miso,(mi>>shift)&1u);
        }
        hold(half);
        wire(c.clock,idle);hold(half);
    }
}
static void decode(void)
{
    assert(spi_decode(samples,n,&c,&result)==0);
}
int main(void)
{
    /* All four modes, both bit orders, both polarities, both data directions.
     * Deliberately asymmetric values catch bit-order mistakes. */
    for (int mode=0;mode<4;mode++)
        for (int lsb=0;lsb<2;lsb++)
            for (int high=0;high<2;high++) {
                c=(spi_config){0,1,2,3,mode,8,lsb,high};
                reset();select_bus();send(0x96,0x53,8,3);
                send(0xA7,0x2D,8,3);deselect_bus();
                select_bus();send(0x61,0xD3,8,3);deselect_bus();
                decode();
                assert(result.count==3 && result.transactions==2);
                assert(result.words[0].mosi==0x96 && result.words[0].miso==0x53);
                assert(result.words[1].mosi==0xA7 && result.words[1].miso==0x2D);
                assert(result.words[2].mosi==0x61 && result.words[2].miso==0xD3);
                assert(result.words[0].transaction==1 && result.words[2].transaction==2);
                for (size_t i=0;i<3;i++) {
                    assert(result.words[i].bits==8 && !result.words[i].flags);
                    assert(result.words[i].last>result.words[i].first);
                }
                assert(!result.start_open && !result.end_open && result.min_half_samples>=3);
            }
    /* Maximum length and arbitrary channel mappings; no MISO. */
    c=(spi_config){7,4,SPI_UNUSED,2,3,32,1,1};
    reset();select_bus();send(UINT32_C(0xdeadbeef),0,32,2);deselect_bus();decode();
    assert(result.count==1 && !result.words[0].flags && result.words[0].mosi==UINT32_C(0xdeadbeef));
    c=(spi_config){4,SPI_UNUSED,7,2,0,1,0,0};
    reset();select_bus();send(0,1,1,4);deselect_bus();decode();
    assert(result.count==1 && result.words[0].bits==1 && result.words[0].miso==1 && !result.words[0].flags);

    c=(spi_config){0,1,2,3,0,8,0,0};
    reset();select_bus();send(0x15,0x6,5,3);deselect_bus();
    select_bus();send(0xA5,0xBB,8,3);send(0x3,0x1,2,3);decode();
    assert(result.count==3 && result.end_open);
    assert(result.words[0].bits==5 && result.words[0].flags==SPI_PARTIAL);
    assert(result.words[0].mosi==0x15 && result.words[0].miso==6);
    assert(!result.words[1].flags && result.words[1].mosi==0xA5);
    assert(result.words[2].bits==2 && result.words[2].flags==SPI_PARTIAL);

    /* Truncated start: do not trust even a full-length group before next CS. */
    reset();select_bus();size_t first=n;
    send(0xCC,0x33,8,3);deselect_bus();select_bus();send(0x42,0x88,8,3);deselect_bus();
    assert(spi_decode(samples+first,n-first,&c,&result)==0);
    assert(result.start_open && result.count==2);
    assert(result.words[0].flags==SPI_UNALIGNED && !result.words[1].flags);

    /* No CS gives tentative grouping; no hidden claim of byte synchronization. */
    c.cs=SPI_UNUSED;
    reset();send(0xA5,0x5A,8,3);decode();
    assert(result.count==1 && result.words[0].mosi==0xA5 && result.words[0].flags==SPI_UNALIGNED);

    c.cs=3;
    reset();select_bus();send(0x96,0x53,8,1);deselect_bus();decode();
    assert(result.count==1 && result.min_half_samples==1 && (result.words[0].flags&SPI_TIMING));
    /* SCLK and data changed within same sample interval. */
    reset();select_bus();wire(c.clock,1);wire(c.mosi,1);hold(4);
    wire(c.clock,0);hold(4);deselect_bus();decode();
    assert(result.count==1 && result.words[0].flags==(SPI_TIMING|SPI_PARTIAL));
    /* Simultaneous CS assert and clock edge: unknown order/alignment. */
    reset();wire(c.cs,0);wire(c.clock,1);hold(4);wire(c.clock,0);hold(4);
    send(0xA5,0x5A,8,3);deselect_bus();decode();
    assert(result.count==1 && result.words[0].flags==(SPI_TIMING|SPI_UNALIGNED));

    reset();send(0xCC,0x33,8,3);decode(); /* Ignore clock while deselected. */
    assert(!result.count && !result.transactions && !result.clock_edges);
    select_bus();decode();assert(!result.count && result.transactions==1 && result.end_open);
    c.mosi=c.clock;assert(spi_decode(samples,n,&c,&result)<0);
    c.mosi=c.miso=SPI_UNUSED;assert(spi_decode(samples,n,&c,&result)<0);
    c.mosi=1;c.bits=33;assert(spi_decode(samples,n,&c,&result)<0);
    c.bits=8;assert(spi_decode(samples,MSO19_SAMPLES+1,&c,&result)<0);
    puts("PASS: SPI modes 0–3, bit order, CS polarity, 1–32 bits, channels, framing, partial words and timing checks");
}
