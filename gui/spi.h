/*
 * MSO-19 for Linux
 * gui/spi.h - Raw sampled SPI decoder interface
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */
#ifndef MSO19_SPI_H
#define MSO19_SPI_H
#include "mso19.h"
#include <stddef.h>
#include <stdint.h>

enum { SPI_UNUSED = 8 };
enum { SPI_PARTIAL = 1, SPI_UNALIGNED = 2, SPI_TIMING = 4 };
typedef struct {
    int clock, mosi, miso, cs; /* D0..D7; SPI_UNUSED allowed except clock */
    int mode, bits, lsb_first, cs_high;
} spi_config;
typedef struct {
    size_t first, last; /* actual sampling edge indices */
    unsigned transaction, bits, flags;
    uint32_t mosi, miso;
} spi_word;
typedef struct {
    size_t count, clock_edges, min_half_samples;
    unsigned transactions, start_open, end_open, timing_transactions;
    spi_word words[MSO19_SAMPLES];
} spi_result;

/* Return NULL for a valid configuration; otherwise an explanation. */
const char *spi_config_error(const spi_config *c);
/* Independent transactions in one real capture; no invented samples or
 * stitching across records. Return -1 for invalid input/configuration. */
int spi_decode(const mso19_sample *samples, size_t n, const spi_config *c,
               spi_result *out);
#endif
