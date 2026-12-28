/*
 * MSO-19 for Linux
 * lib/mso19.h - Public instrument library interface
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

#ifndef MSO19_H
#define MSO19_H

#include <stddef.h>
#include <stdint.h>

#define MSO19_VERSION "0.3.25"
#define MSO19_SAMPLES 1024u
/* Bench-checked on model 6/rev 0. Other supported rates are provisional. */
#define MSO19_DEFAULT_RATE 500000u
#define MSO19_BUFFER_BYTES (3u * MSO19_SAMPLES)
#define MSO19_PATH_SIZE 4096u

typedef struct {
    char port[MSO19_PATH_SIZE];
    char usb_serial[64];
    unsigned vbit_raw, dac_offset, offset_range;
    unsigned model, revision, serial_number;
    int calibration_valid;
} mso19_info;

typedef struct {
    uint16_t analog_raw;
    uint8_t digital;
} mso19_sample;

typedef struct {
    int fd;
    int ac_coupling; /* nonzero clears the DC bit in register 14 */
    unsigned trigger_position; /* raw acquisition position; 0 = 503 */
    unsigned sample_rate; /* requested clock estimate */
    int (*cancel_capture)(void *); /* cooperative cancel; idle verified before ECANCELED */
    void *cancel_data;
    int timeout_ms;
    int auto_configured;
} mso19_device;

/* Return 0 for success, -1 with errno on error (except encode and discover).
 * discover returns total matches, even if capacity is too small. */
int mso19_parse_serial(const char *serial, mso19_info *info);
int mso19_identify(const char *port, mso19_info *info);
int mso19_discover(mso19_info *devices, size_t capacity);
uint16_t mso19_encode_register(uint8_t address, uint8_t value);
int mso19_decode_samples(const uint8_t *raw, size_t length,
                         mso19_sample samples[MSO19_SAMPLES]);
/* Initialize with {.fd = -1}. The caller supplies a verified port.
 * After a failed transaction, close/reopen before trying again. */
int mso19_open(mso19_device *device, const char *port, int timeout_ms);
void mso19_close(mso19_device *device);
int mso19_status(mso19_device *device, uint8_t *status);
const char *mso19_status_name(uint8_t status);
/* Only reads an existing capture if status reports data ready. Does not arm. */
int mso19_read_capture(mso19_device *device,
                       mso19_sample samples[MSO19_SAMPLES]);
/* Legacy function name; default clock measures about 500 kS/s on MSO-19.2. Power-cycle
 * and disconnect all leads before first hardware validation. */
typedef struct {
    const char *stage;
    uint8_t initial_status, reset_status, last_status;
    unsigned initial_valid, reset_valid, polls, forced;
    unsigned discarded_ready; /* old ready buffers discarded before configuration */
} mso19_capture_report;
int mso19_capture_1mhz(mso19_device *device, unsigned dac_offset,
                       mso19_sample samples[MSO19_SAMPLES],
                       mso19_capture_report *report);
/* Prepare once, then acquire repeatedly without ADC/DAC reinitialization.
 * Uses a centered hardware trigger position and DC coupling. */
int mso19_prepare_auto(mso19_device *device, unsigned dac_offset,
                       mso19_capture_report *report);
/* Optional analog edge trigger: raw threshold 0..1023; falling 0 or 1.
 * Existing prepare_auto remains zero volts / rising edge. */
int mso19_prepare_auto_edge(mso19_device *device, unsigned dac_offset,
                             unsigned raw_threshold, int falling,
                             mso19_capture_report *report);
/* Rate estimates for this MSO-19.2: 10000, 25000, 50000, 100000,
 * 250000, 500000, 1000000. Only 500000 has an exact external bench check;
 * 100000, 250000 and 1000000 have been visually checked; 10-50 kS/s provisional. */
int mso19_prepare_auto_rate(mso19_device *device, unsigned dac_offset,
                             unsigned raw_threshold, int falling,
                             unsigned sample_rate, mso19_capture_report *report);
/* Experimental clock-only change between completed auto acquisitions.
 * Requires an idle instrument and a successful prepare_auto call.
 * No ADC/DAC reset. On communication or state failure, close/reopen.
 * The caller owns serial access; never call concurrently with capture. */
int mso19_auto_set_rate(mso19_device *device, unsigned sample_rate,
                        mso19_capture_report *report);
/* Change analog threshold and edge only, between completed auto captures.
 * Same idle checks and failure recovery as mso19_auto_set_rate. */
/* Change only the verified acquisition position registers while idle.
 * Live range 3–1020 reserves a few samples for hardware latency. */
int mso19_auto_set_position(mso19_device *device, unsigned position,
                            mso19_capture_report *report);
int mso19_auto_set_trigger(mso19_device *device, unsigned raw_threshold, int falling,
                           mso19_capture_report *report);
/* Digital pattern: pattern bit i corresponds to D(i); ignore_mask bit i=1
 * means don't care. slope_rising selects the vendor LA edge polarity.
 * Call only while idle between captures. Hardware behavior requires bench validation. */
int mso19_auto_set_digital_trigger(mso19_device *device, uint8_t pattern,
                                   uint8_t ignore_mask, int slope_rising,
                                   mso19_capture_report *report);
/* ECANCELED after confirmed idle leaves the persistent configuration usable.
 * Any other acquisition error invalidates the configuration. */
int mso19_auto_capture(mso19_device *device, mso19_sample samples[MSO19_SAMPLES],
                       mso19_capture_report *report);
/* Wait indefinitely for a hardware trigger, without forcing. Once triggered,
 * acquisition fill is bounded; cancellation and I/O errors remain active. */
int mso19_triggered_capture(mso19_device *device,
                           mso19_sample samples[MSO19_SAMPLES],
                           mso19_capture_report *report);
#endif
