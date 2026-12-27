/*
 * MSO-19 for Linux
 * gui/spi.c - Decode SPI words from simultaneous digital samples
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */
#include "spi.h"
#include <string.h>

const char *spi_config_error(const spi_config *c)
{
    if (!c || c->clock<0 || c->clock>7 || c->mosi<0 || c->mosi>8 ||
        c->miso<0 || c->miso>8 || c->cs<0 || c->cs>8 ||
        c->mode<0 || c->mode>3 || c->bits<1 || c->bits>32 ||
        c->lsb_first<0 || c->lsb_first>1 || c->cs_high<0 || c->cs_high>1)
        return "Invalid SPI configuration";
    if (c->mosi==SPI_UNUSED && c->miso==SPI_UNUSED)
        return "Select at least one data wire (MOSI or MISO)";
    int pins[]={c->clock,c->mosi,c->miso,c->cs};
    for (unsigned i=0;i<4;i++)
        for (unsigned j=i+1;j<4;j++)
            if (pins[i]!=SPI_UNUSED && pins[i]==pins[j])
                return "Choose distinct digital channels for each connected wire";
    return NULL;
}
static unsigned bit(const mso19_sample *s,size_t i,int pin)
{
    return pin==SPI_UNUSED?0u:(s[i].digital>>pin)&1u;
}
static int active(const mso19_sample *s,size_t i,const spi_config *c)
{
    return c->cs==SPI_UNUSED || bit(s,i,c->cs)==(unsigned)c->cs_high;
}
static void append(spi_result *r,spi_word *w,const spi_config *c,unsigned flags)
{
    if (!w->bits) return;
    w->flags=flags | (w->bits!=(unsigned)c->bits?SPI_PARTIAL:0);
    r->words[r->count++]=*w;
    w->bits=0;
    w->mosi=w->miso=0;
}

static void transaction(const mso19_sample *s,size_t begin,size_t end,size_t n,
                        const spi_config *c,spi_result *r)
{
    unsigned flags=0, cpol=(unsigned)c->mode>>1, cpha=(unsigned)c->mode&1;
    unsigned sample_level=cpol^1u^cpha;
    if (begin==0 || c->cs==SPI_UNUSED) flags|=SPI_UNALIGNED;
    /* Neither CS nor data/clock ordering inside one sampling interval is known.
     * Mark the entire transaction if the framing or clock resolution is suspect. */
    if (begin && (bit(s,begin,c->clock)!=cpol ||
                  bit(s,begin-1,c->clock)!=bit(s,begin,c->clock)))
        flags|=SPI_TIMING|SPI_UNALIGNED;
    if (end<n && bit(s,end-1,c->clock)!=bit(s,end,c->clock))
        flags|=SPI_TIMING;
    size_t previous=0;
    for (size_t i=begin+1;i<end;i++) {
        unsigned clk=bit(s,i,c->clock);
        if (clk==bit(s,i-1,c->clock)) continue;
        r->clock_edges++;
        if (previous) {
            size_t half=i-previous;
            if (!r->min_half_samples || half<r->min_half_samples)
                r->min_half_samples=half;
            if (half<2) flags|=SPI_TIMING;
        }
        previous=i;
        if (clk==sample_level &&
            (bit(s,i,c->mosi)!=bit(s,i-1,c->mosi) ||
             bit(s,i,c->miso)!=bit(s,i-1,c->miso)))
            flags|=SPI_TIMING;
    }
    if (flags&SPI_TIMING) r->timing_transactions++;
    spi_word w={.transaction=++r->transactions};
    for (size_t i=begin+1;i<end;i++) {
        unsigned clk=bit(s,i,c->clock);
        if (clk!=sample_level || clk==bit(s,i-1,c->clock)) continue;
        if (!w.bits) w.first=i;
        w.last=i;
        uint32_t mo=bit(s,i,c->mosi),mi=bit(s,i,c->miso);
        if (c->lsb_first) {
            w.mosi|=mo<<w.bits;
            w.miso|=mi<<w.bits;
        } else {
            w.mosi=(w.mosi<<1)|mo;
            w.miso=(w.miso<<1)|mi;
        }
        w.bits++;
        if (w.bits==(unsigned)c->bits) append(r,&w,c,flags);
    }
    append(r,&w,c,flags);
}
int spi_decode(const mso19_sample *s,size_t n,const spi_config *c,spi_result *r)
{
    if (!r) return -1;
    memset(r,0,sizeof *r);
    if (!s || !n || n>MSO19_SAMPLES || spi_config_error(c)) return -1;
    if (c->cs!=SPI_UNUSED) {
        r->start_open=active(s,0,c);
        r->end_open=active(s,n-1,c);
    }
    for (size_t i=0;i<n;) {
        if (!active(s,i,c)) { i++; continue; }
        size_t begin=i++;
        while (i<n && active(s,i,c)) i++;
        transaction(s,begin,i,n,c,r);
    }
    return 0;
}
