/*
 * MSO-19 for Linux
 * gui/i2c.h - Raw sampled I2C decoder interface
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */
#ifndef MSO19_I2C_H
#define MSO19_I2C_H
#include "mso19.h"
#include <stddef.h>
#include <stdint.h>

typedef struct { int scl,sda; } i2c_config;
enum i2c_kind {
    I2C_START, I2C_RESTART, I2C_STOP, I2C_ADDRESS,
    I2C_ADDR10_PREFIX, I2C_DATA, I2C_PARTIAL
};
enum { I2C_TIMING=1, I2C_UNFRAMED=2, I2C_TRUNCATED=4, I2C_ADDR10=8 };
typedef struct {
    enum i2c_kind kind;
    size_t first,last;  /* observed transition/sample indices */
    unsigned transaction, flags, bits;
    uint8_t value;      /* raw byte or observed MSB-first prefix */
    int ack;            /* 0=ACK, 1=NACK, -1=not observed/NA */
} i2c_event;
typedef struct {
    size_t count, unframed_edges, min_half_samples, min_cycle_samples;
    size_t timing_warnings, rising_changes, falling_changes, short_half_cycles;
    unsigned transactions, restarts, stops, end_open, initial_not_idle;
    i2c_event events[MSO19_SAMPLES+1];
} i2c_result;

const char *i2c_config_error(const i2c_config *c);
/* Decode only from observed START/repeated START; never stitch captures.
 * 7-bit addresses; 10-bit prefixes identified explicitly, subsequent bytes raw. */
int i2c_decode(const mso19_sample *samples,size_t n,const i2c_config *c,
               i2c_result *out);
#endif
