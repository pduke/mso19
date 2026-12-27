/*
 * MSO-19 for Linux
 * tests/i2c.c - Sampled I2C decoder regression tests
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */
#include "i2c.h"
#include <assert.h>
#include <stdio.h>

static mso19_sample samples[MSO19_SAMPLES];
static i2c_result r;
static i2c_config c={0,1};
static size_t n;
static unsigned sig;

static void wire(int pin,unsigned value)
{
    sig=(sig&~(1u<<pin))|(value<<pin);
}
static void hold(unsigned ticks)
{
    while (ticks--) {
        assert(n<MSO19_SAMPLES);
        samples[n++].digital=(uint8_t)sig;
    }
}
static void reset(void)
{
    n=0;sig=0;
    wire(c.scl,1);wire(c.sda,1);hold(5);
}
static void start(void)
{
    /* Used both for first START and repeated START after a byte. */
    wire(c.sda,1);hold(3);
    wire(c.scl,1);hold(3);
    wire(c.sda,0);hold(3);
    wire(c.scl,0);hold(3);
}
static void bit(unsigned value,unsigned half)
{
    wire(c.sda,value);hold(half);
    wire(c.scl,1);hold(half);
    wire(c.scl,0);hold(half);
}
static void byte(unsigned value,unsigned ack)
{
    for (int i=7;i>=0;i--) bit((value>>i)&1,3);
    bit(ack,3);
}
/* Clock nominally five samples per cycle, data updated during the
 * same observed interval as falling SCL (normal data setup). */
static void fast_byte(unsigned value,unsigned ack)
{
    unsigned stream=(value<<1)|ack;
    wire(c.sda,(stream>>8)&1);hold(3);
    for (int i=8;i>=0;i--) {
        wire(c.scl,1);hold(2);
        wire(c.scl,0);
        if (i) wire(c.sda,(stream>>(i-1))&1);
        hold(3);
    }
}
static void stop(void)
{
    wire(c.sda,0);hold(3);
    wire(c.scl,1);hold(3);
    wire(c.sda,1);hold(3);
}
static void decode(void)
{
    assert(i2c_decode(samples,n,&c,&r)==0);
}
static void event(size_t i,enum i2c_kind kind,unsigned value,int ack,unsigned flags,unsigned txn)
{
    assert(i<r.count);
    const i2c_event *e=&r.events[i];
    assert(e->kind==kind && e->value==value && e->ack==ack && e->flags==flags && e->transaction==txn);
    assert(e->last>=e->first);
    if (ack>=0) assert(e->bits==8);
}

int main(void)
{
    /* Typical register read: 0x68 write, register 0x11, repeated START,
     * 0x68 read, bytes 0x96 ACK / 0x53 NACK, STOP. STOP and restart
     * setup clocks must not create phantom bits. */
    reset();start();byte(0xd0,0);byte(0x11,0);
    start();byte(0xd1,0);byte(0x96,0);byte(0x53,1);stop();decode();
    assert(r.count==8 && r.transactions==1 && r.restarts==1 && r.stops==1);
    assert(!r.end_open && !r.unframed_edges && !r.timing_warnings);
    event(0,I2C_START,0,-1,0,1);
    event(1,I2C_ADDRESS,0xd0,0,0,1);
    event(2,I2C_DATA,0x11,0,0,1);
    event(3,I2C_RESTART,0,-1,0,1);
    event(4,I2C_ADDRESS,0xd1,0,0,1);
    event(5,I2C_DATA,0x96,0,0,1);
    event(6,I2C_DATA,0x53,1,0,1);
    event(7,I2C_STOP,0,-1,0,1);
    for (size_t i=1;i<r.count;i++) assert(r.events[i].first>r.events[i-1].last);

    /* Address NACK and another independent transaction. */
    reset();start();byte(0xa1,1);stop();start();byte(0x44,0);byte(0x7e,0);stop();decode();
    assert(r.count==7 && r.transactions==2 && r.stops==2 && !r.restarts);
    event(1,I2C_ADDRESS,0xa1,1,0,1);
    event(4,I2C_ADDRESS,0x44,0,0,2);
    event(5,I2C_DATA,0x7e,0,0,2);

    /* Capture enters an existing transaction: no invented address; next
     * actual START resynchronizes. */
    reset();start();size_t cut=n;
    byte(0xA3,0);stop();start();byte(0x52,1);stop();
    assert(i2c_decode(samples+cut,n-cut,&c,&r)==0);
    assert(r.initial_not_idle && r.unframed_edges==10 && r.count==4);
    event(0,I2C_STOP,0,-1,I2C_UNFRAMED,0);
    event(1,I2C_START,0,-1,0,1);
    event(2,I2C_ADDRESS,0x52,1,0,1);

    /* Partial address, and partial data before an actual STOP. */
    reset();start();bit(1,3);bit(0,3);bit(1,3);decode();
    assert(r.count==2 && r.end_open && r.events[1].bits==3);
    event(1,I2C_PARTIAL,5,-1,I2C_TRUNCATED,1);
    reset();start();byte(0x42,0);bit(1,3);bit(0,3);stop();decode();
    assert(r.count==4 && r.events[2].bits==2 && !r.end_open);
    event(2,I2C_PARTIAL,2,-1,I2C_TRUNCATED,1);
    event(3,I2C_STOP,0,-1,0,1);

    /* Eight data bits without a confirmed ninth ACK clock: partial. */
    reset();start();for (int i=7;i>=0;i--) bit((0xa5u>>i)&1,3);
    wire(c.sda,0);hold(3);wire(c.scl,1);hold(3);decode();
    assert(r.count==2 && r.events[1].bits==8 && r.end_open);
    event(1,I2C_PARTIAL,0xa5,-1,I2C_TRUNCATED,1);

    /* Complete byte, no STOP in the record. No fabricated partial. */
    reset();start();byte(0x70,0);decode();
    assert(r.count==2 && r.end_open);
    event(1,I2C_ADDRESS,0x70,0,0,1);

    /* 10-bit header explicitly marked raw rather than mislabelled 7-bit. */
    reset();start();byte(0xf4,0);byte(0xcc,0);stop();decode();
    event(1,I2C_ADDR10_PREFIX,0xf4,0,I2C_ADDR10,1);
    event(2,I2C_DATA,0xcc,0,I2C_ADDR10,1);

    /* Clock stretching and alternate physical channel selection. */
    c=(i2c_config){7,4};reset();start();
    for (int i=7;i>=0;i--) { hold(15);bit((0x96u>>i)&1,3); }
    bit(1,3);stop();decode();
    assert(r.count==3 && !r.timing_warnings);
    event(1,I2C_ADDRESS,0x96,1,0,1);

    /* Simultaneous SDA/SCL changes: no guessed START; flag questionable
     * data clock edges and visible one-sample clock phases. */
    c=(i2c_config){0,1};reset();
    wire(c.scl,0);wire(c.sda,0);hold(3);
    wire(c.scl,1);wire(c.sda,1);hold(3);decode();
    assert(!r.transactions && r.timing_warnings==1 && r.unframed_edges==1);
    assert(r.rising_changes==1 && r.falling_changes==1);
    reset();start();byte(0x42,0);
    wire(c.sda,1);wire(c.scl,1);hold(3);
    wire(c.scl,0);hold(3);
    for (unsigned i=0;i<7;i++) bit(0,1);
    bit(0,1);stop();decode();
    assert(r.timing_warnings && r.min_half_samples==1);
    event(1,I2C_ADDRESS,0x42,0,I2C_TIMING,1);
    event(2,I2C_DATA,0x80,0,I2C_TIMING,1);

    /* Reproduce the owner's complete RTC-style 19-byte transaction with
     * only falling-edge data changes and ~5 samples per clock cycle.
     * Do not mark valid bits uncertain just because SDA begins setup
     * within the same sample interval as falling SCL. */
    reset();start();fast_byte(0xd0,0);fast_byte(0x00,0);
    start();fast_byte(0xd1,0);
    const unsigned data[]={0x01,0x41,0x12,0x07,0x27,0x12,0x26,0x00,
                           0x00,0x00,0x00,0x00,0x00,0x1c,0x00,0x00};
    for (size_t i=0;i<sizeof data/sizeof data[0];i++)
        fast_byte(data[i],i==15);
    stop();decode();
    assert(r.count==22 && r.transactions==1 && r.restarts==1 && r.stops==1);
    assert(!r.end_open && !r.timing_warnings && !r.rising_changes && !r.short_half_cycles);
    assert(r.falling_changes>0 && r.min_cycle_samples==5 && r.min_half_samples==2);
    event(1,I2C_ADDRESS,0xd0,0,0,1);
    event(2,I2C_DATA,0,0,0,1);
    event(4,I2C_ADDRESS,0xd1,0,0,1);
    for (size_t i=0;i<16;i++) event(5+i,I2C_DATA,data[i],i==15,0,1);
    event(21,I2C_STOP,0,-1,0,1);

    /* A coincident rising data transition remains a warning even when
     * every observed clock half-cycle is well resolved. */
    reset();start();wire(c.sda,1);wire(c.scl,1);hold(5);
    wire(c.scl,0);hold(5);
    for (int i=0;i<7;i++) bit(0,3);
    bit(1,3);stop();decode();
    assert(r.rising_changes==1 && r.timing_warnings==1 && !r.short_half_cycles);
    event(1,I2C_ADDRESS,0x80,1,I2C_TIMING,1);

    reset();decode();assert(!r.count && !r.transactions && !r.timing_warnings);
    /* Worst-case repeated SDA transitions at high SCL stay bounded. */
    n=0;sig=1;hold(1);
    for (size_t i=1;i<MSO19_SAMPLES;i++) {
        wire(c.sda,(unsigned)(i&1));hold(1);
    }
    decode();assert(r.count==MSO19_SAMPLES-1);
    c.sda=c.scl;assert(i2c_decode(samples,n,&c,&r)<0);
    c.sda=8;assert(i2c_decode(samples,n,&c,&r)<0);
    c.sda=1;assert(i2c_decode(samples,MSO19_SAMPLES+1,&c,&r)<0);
    puts("PASS: I2C START/restart/STOP, address R/W, ACK/NACK, data, truncation, resync, 10-bit raw, stretching, separate falling/rising diagnostics, complete RTC read, timing and bounds");
}
