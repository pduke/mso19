/*
 * MSO-19 for Linux
 * gui/i2c.c - Decode I2C transactions from simultaneous digital samples
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */
#include "i2c.h"
#include <string.h>

const char *i2c_config_error(const i2c_config *c)
{
    if (!c || c->scl<0 || c->scl>7 || c->sda<0 || c->sda>7)
        return "Invalid I²C channel assignment";
    if (c->scl==c->sda) return "Choose distinct SCL and SDA channels";
    return NULL;
}

typedef struct {
    i2c_result *r;
    unsigned active, expect_address, flags, bits, ten_bit;
    uint8_t value;
    size_t txn_begin, first, last, pending_at, previous_edge, previous_rise;
    unsigned pending, pending_value;
    int failed;
} Decoder;

static void emit(Decoder *d,enum i2c_kind kind,size_t first,size_t last,
                 unsigned bits,uint8_t value,int ack,unsigned flags)
{
    i2c_result *r=d->r;
    if (r->count>=sizeof r->events/sizeof r->events[0]) {
        d->failed=1;
        return;
    }
    r->events[r->count++]=(i2c_event){
        kind,first,last,d->active?r->transactions:0,flags|d->flags,bits,value,ack
    };
}
static void warning(Decoder *d)
{
    d->r->timing_warnings++;
    if (!d->active) return;
    d->flags|=I2C_TIMING;
    /* A sampling ambiguity can invalidate framing for the entire observed
     * transaction. Do not leave earlier bytes marked clean. */
    for (size_t i=d->txn_begin;i<d->r->count;i++)
        d->r->events[i].flags|=I2C_TIMING;
}
static void clear_word(Decoder *d)
{
    d->bits=0; d->value=0; d->pending=0;
}
static void commit_bit(Decoder *d)
{
    if (!d->pending) return;
    if (d->bits==0) d->first=d->pending_at;
    d->last=d->pending_at;
    if (d->bits<8) {
        d->value=(uint8_t)((d->value<<1)|d->pending_value);
        d->bits++;
        d->pending=0;
        return;
    }
    enum i2c_kind kind=I2C_DATA;
    unsigned f=0;
    if (d->expect_address) {
        d->ten_bit=(d->value&0xf8u)==0xf0u;
        kind=d->ten_bit?I2C_ADDR10_PREFIX:I2C_ADDRESS;
        d->expect_address=0;
    }
    if (d->ten_bit) f|=I2C_ADDR10;
    emit(d,kind,d->first,d->last,8,d->value,(int)d->pending_value,f);
    clear_word(d);
}
static void partial_word(Decoder *d,int boundary)
{
    /* At a real START/STOP the uncompleted high phase was the boundary
     * setup, not another data bit. At record end we may have observed
     * a tentative bit but not the falling edge that confirms the phase. */
    if (boundary && d->pending && d->bits<8) {
        if (!d->bits) d->first=d->pending_at;
        d->last=d->pending_at;
        d->value=(uint8_t)((d->value<<1)|d->pending_value);
        d->bits++;
    }
    if (d->bits)
        emit(d,I2C_PARTIAL,d->first,d->last,d->bits,d->value,-1,
             I2C_TRUNCATED|(d->ten_bit?I2C_ADDR10:0));
    clear_word(d);
}
static void start(Decoder *d,size_t i)
{
    if (d->active) {
        partial_word(d,0);
        d->r->restarts++;
        emit(d,I2C_RESTART,i,i,0,0,-1,0);
    } else {
        d->active=1;
        d->flags=0;
        d->txn_begin=d->r->count;
        d->r->transactions++;
        emit(d,I2C_START,i,i,0,0,-1,0);
    }
    clear_word(d);
    d->previous_edge=0;
    d->previous_rise=0;
    d->expect_address=1;
    d->ten_bit=0;
}
static void stop(Decoder *d,size_t i)
{
    if (d->active) {
        partial_word(d,0);
        emit(d,I2C_STOP,i,i,0,0,-1,0);
        d->r->stops++;
        d->active=0;
        d->flags=0;
    } else {
        emit(d,I2C_STOP,i,i,0,0,-1,I2C_UNFRAMED);
    }
    d->previous_edge=0;
    d->previous_rise=0;
    clear_word(d);
}
static unsigned level(const mso19_sample *s,size_t i,int pin)
{
    return (s[i].digital>>pin)&1u;
}
int i2c_decode(const mso19_sample *s,size_t n,const i2c_config *c,i2c_result *r)
{
    if (!r) return -1;
    memset(r,0,sizeof *r);
    if (!s || !n || n>MSO19_SAMPLES || i2c_config_error(c)) return -1;
    Decoder d={.r=r};
    r->initial_not_idle=!(level(s,0,c->scl)&&level(s,0,c->sda));
    for (size_t i=1;i<n;i++) {
        unsigned prev_clk=level(s,i-1,c->scl),clk=level(s,i,c->scl);
        unsigned prev_data=level(s,i-1,c->sda),data=level(s,i,c->sda);
        if (prev_clk==clk && clk && prev_data!=data) {
            /* START and STOP require SCL observed high on both sides of
             * the SDA transition. Coincident transitions are ambiguous. */
            if (!data) start(&d,i);
            else stop(&d,i);
            continue;
        }
        if (prev_clk==clk) continue;
        if (prev_data!=data) {
            if (clk) {
                /* SDA changed in the actual sampling interval; the sampled
                 * bit or framing may be ambiguous. */
                r->rising_changes++;
                warning(&d);
            } else {
                /* SDA commonly changes as SCL enters its low phase. We
                 * cannot order transitions within a sample, so count an
                 * advisory, but don't taint every decoded byte for it. */
                r->falling_changes++;
            }
        }
        if (!d.active) {
            if (clk) r->unframed_edges++;
            continue;
        }
        if (d.previous_edge) {
            size_t half=i-d.previous_edge;
            if (!r->min_half_samples || half<r->min_half_samples)
                r->min_half_samples=half;
            if (half<2) {
                r->short_half_cycles++;
                warning(&d);
            }
        }
        d.previous_edge=i;
        if (clk) {
            if (d.previous_rise) {
                size_t cycle=i-d.previous_rise;
                if (!r->min_cycle_samples || cycle<r->min_cycle_samples)
                    r->min_cycle_samples=cycle;
            }
            d.previous_rise=i;
            d.pending=1;
            d.pending_value=data;
            d.pending_at=i;
        } else {
            /* Complete a data/ACK bit only after its high phase ends
             * without an intervening START/STOP. Clock stretching is fine. */
            commit_bit(&d);
        }
    }
    if (d.active) {
        r->end_open=1;
        partial_word(&d,1);
    }
    return d.failed?-1:0;
}
