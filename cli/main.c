/*
 * MSO-19 for Linux
 * cli/main.c - Command-line instrument diagnostics and capture
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

#define _POSIX_C_SOURCE 200809L
#include "mso19.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void usage(FILE *f)
{
    fprintf(f, "mso19ctl " MSO19_VERSION "\n"
        "Usage: mso19ctl [--device PORT] [--dac N] [--stats] [--count N] COMMAND\n"
        "  list      Discover connected MSO-19 devices\n"
        "  info      Show USB identity and raw calibration fields\n"
        "  status    Read instrument trigger status\n"
        "  buffer    Output CSV of an already-ready capture (does not arm)\n"
        "  capture   Experimental forced capture at nominal 500 kS/s on MSO-19.2 (CSV)\n"
        "  stream    Persistent auto-trigger capture (statistics)\n"
        "  --count N Number of stream captures (1-10000; default 20)\n"
        "  --dac N   Override raw DAC setting (0-1023, capture/stream)\n"
        "  --stats   One-line statistics instead of sample CSV (capture only)\n"
        "  --help    Show help\n"
        "  --version Show version\n");
}

static void print_info(const mso19_info *i)
{
    printf("Device:      %s\nUSB ID:      3195:f190\nUSB serial:  %s\n",
           i->port, i->usb_serial[0] ? i->usb_serial : "(unavailable)");
    if (i->calibration_valid) {
        printf("Board model: %u\nRevision:    %u\nSerial:      %06u\n"
               "vbit raw:    %u (scaled %.4f; units unverified)\n"
               "DAC offset:  %u\nOffset range: %u\n",
               i->model, i->revision, i->serial_number, i->vbit_raw,
               i->vbit_raw / 10000.0, i->dac_offset, i->offset_range);
    } else {
        puts("Calibration: unknown serial format or missing USB serial");
    }
}

static int parse_number(const char *s, unsigned *value, unsigned max)
{
    if (!s || !*s) return -1;
    for (const char *p = s; *p; ++p)
        if (*p < '0' || *p > '9') return -1;
    errno = 0;
    char *end;
    unsigned long v = strtoul(s, &end, 10);
    if (errno || *end || v > max) return -1;
    *value = (unsigned)v;
    return 0;
}

static void print_stats(const mso19_sample samples[MSO19_SAMPLES], unsigned dac)
{
    unsigned min = 1023, max = 0, sum = 0, bits_or = 0, bits_and = 255;
    unsigned histogram[1024] = {0};
    for (size_t i = 0; i < MSO19_SAMPLES; i++) {
        unsigned a = samples[i].analog_raw;
        if (a < min) min = a;
        if (a > max) max = a;
        sum += a;
        histogram[a]++;
        bits_or |= samples[i].digital;
        bits_and &= samples[i].digital;
    }
    unsigned cumulative = 0, middle_low = 0, middle_high = 0;
    int low_found = 0;
    for (unsigned a = 0; a < 1024; a++) {
        cumulative += histogram[a];
        if (!low_found && cumulative >= MSO19_SAMPLES / 2) {
            middle_low = a; low_found = 1;
        }
        if (cumulative > MSO19_SAMPLES / 2) { middle_high = a; break; }
    }
    printf("DAC=%u n=%u min=%u max=%u mean=%.3f median=%.1f first=%u mean_skip_first=%.3f digital_or=0x%02X digital_and=0x%02X\n",
           dac, MSO19_SAMPLES, min, max, (double)sum / MSO19_SAMPLES,
           (middle_low + middle_high) / 2.0, (unsigned)samples[0].analog_raw,
           (double)(sum - samples[0].analog_raw) / (MSO19_SAMPLES - 1),
           bits_or, bits_and);
}

int main(int argc, char **argv)
{
    const char *port = NULL, *cmd = NULL;
    unsigned dac = 0, count = 20;
    int dac_set = 0, stats = 0, count_set = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--device") && i + 1 < argc && !port)
            port = argv[++i];
        else if (!strcmp(argv[i], "--dac")) {
            if (dac_set || i + 1 >= argc || parse_number(argv[++i], &dac, 1023) < 0) {
                fprintf(stderr, "--dac requires one decimal integer from 0 to 1023.\n");
                return 2;
            }
            dac_set = 1;
        }
        else if (!strcmp(argv[i], "--count")) {
            if (count_set || i + 1 >= argc || parse_number(argv[++i], &count, 10000) < 0 || !count) {
                fprintf(stderr, "--count requires one integer from 1 to 10000.\n"); return 2;
            }
            count_set = 1;
        }
        else if (!strcmp(argv[i], "--stats") && !stats) stats = 1;
        else if (!strcmp(argv[i], "--help")) { usage(stdout); return 0; }
        else if (!strcmp(argv[i], "--version")) { puts(MSO19_VERSION); return 0; }
        else if (!cmd) cmd = argv[i];
        else { usage(stderr); return 2; }
    }
    if (!cmd) { usage(stderr); return 2; }
    if (strcmp(cmd, "list") && strcmp(cmd, "info") &&
        strcmp(cmd, "status") && strcmp(cmd, "buffer") && strcmp(cmd, "capture") && strcmp(cmd, "stream")) {
        usage(stderr); return 2;
    }
    if ((dac_set || stats) && strcmp(cmd, "capture") && strcmp(cmd, "stream")) {
        fprintf(stderr, "--dac and --stats apply only to capture/stream.\n"); return 2;
    }
    if (count_set && strcmp(cmd, "stream")) {
        fprintf(stderr, "--count applies only to stream.\n"); return 2;
    }
    mso19_info info, found[16];
    if (port) {
        if (mso19_identify(port, &info) < 0) {
            fprintf(stderr, "%s: not an identified MSO-19: %s\n", port, strerror(errno));
            return 1;
        }
        if (!strcmp(cmd, "list")) { print_info(&info); return 0; }
    } else {
        int n = mso19_discover(found, sizeof found / sizeof found[0]);
        if (n < 0) { perror("discover"); return 1; }
        if (!strcmp(cmd, "list")) {
            if (!n) puts("No MSO-19 devices found.");
            for (int i = 0; i < n && i < 16; i++)
                printf("%s  %s\n", found[i].port, found[i].usb_serial);
            if (n > 16) printf("... %d more\n", n - 16);
            return 0;
        }
        if (n != 1) {
            fprintf(stderr, "%s\n", n ? "Multiple MSO-19s; use --device PORT." :
                                             "No MSO-19 found. Plug it in and retry.");
            return 1;
        }
        info = found[0];
    }
    if (!strcmp(cmd, "info")) { print_info(&info); return 0; }

    mso19_device d = {.fd = -1};
    if (mso19_open(&d, info.port, 2000) < 0) {
        perror(info.port); return 1;
    }
    int rc = 0;
    if (!strcmp(cmd, "status")) {
        uint8_t s;
        if (mso19_status(&d, &s) < 0) { perror("status"); rc = 1; }
        else printf("%s: 0x%02X (%s)\n", info.port, (unsigned)s, mso19_status_name(s));
    } else if (!strcmp(cmd, "stream")) {
        if (!dac_set && (!info.calibration_valid || !info.dac_offset || info.dac_offset > 1023)) {
            fprintf(stderr, "Stream requires a recognized nonzero DAC calibration field.\n");
            mso19_close(&d); return 1;
        }
        if (!dac_set) dac = info.dac_offset;
        mso19_capture_report r = {0};
        fprintf(stderr, "Preparing auto capture: DAC=%u, nominal 500 kS/s on MSO-19.2, position=503, DC, initial settle=2000 ms\n", dac);
        if (mso19_prepare_auto(&d, dac, &r) < 0) {
            fprintf(stderr, "Failed at %s: %s\n", r.stage ? r.stage : "validation", strerror(errno));
            mso19_close(&d); return 1;
        }
        fprintf(stderr, "Configured once; starting %u acquisitions.\n", count);
        unsigned completed = 0;
        struct timespec start, end;
        const int timed = clock_gettime(CLOCK_MONOTONIC, &start) == 0;
        for (unsigned i = 0; i < count; i++) {
            mso19_sample samples[MSO19_SAMPLES];
            if (mso19_auto_capture(&d, samples, &r) < 0) {
                int saved = errno;
                fprintf(stderr, "Frame %u failed at %s: %s; last status=0x%02X polls=%u\n",
                        i+1, r.stage ? r.stage : "validation", strerror(saved),
                        (unsigned)r.last_status, r.polls);
                rc = 1; break;
            }
            printf("frame=%u trigger=%s polls=%u ", i+1, r.forced ? "forced" : "normal", r.polls);
            print_stats(samples, dac);
            completed++;
            if (fflush(stdout) == EOF) { perror("statistics output"); rc = 1; break; }
        }
        if (timed && clock_gettime(CLOCK_MONOTONIC, &end) == 0) {
            double seconds = (end.tv_sec-start.tv_sec) + (end.tv_nsec-start.tv_nsec)/1e9;
            fprintf(stderr, "Completed %u/%u frames in %.3f s (%.2f frames/s), excluding initial setup.\n",
                    completed, count, seconds, seconds > 0 ? completed/seconds : 0.0);
        }
    } else {
        mso19_sample samples[MSO19_SAMPLES];
        int forced = !strcmp(cmd, "capture");
        int result;
        if (forced) {
            if (!dac_set && (!info.calibration_valid || !info.dac_offset || info.dac_offset > 1023)) {
                fprintf(stderr, "Capture requires a recognized nonzero DAC calibration field.\n");
                mso19_close(&d); return 1;
            }
            if (!dac_set) dac = info.dac_offset;
            mso19_capture_report r = {0};
            if (!stats) fprintf(stderr, "Experimental 500 kS/s capture on %s, DAC offset %u\n",
                    info.port, dac);
            result = mso19_capture_1mhz(&d, dac, samples, &r);
            int saved = errno;
            if ((!stats || result < 0) && r.initial_valid) fprintf(stderr, "Initial status: 0x%02X (%s)\n", (unsigned)r.initial_status, mso19_status_name(r.initial_status));
            if ((!stats || result < 0) && r.reset_valid) fprintf(stderr, "Post-reset status: 0x%02X (%s)\n", (unsigned)r.reset_status, mso19_status_name(r.reset_status));
            if ((!stats || result < 0) && r.polls) fprintf(stderr, "Last capture status: 0x%02X (%s), polls: %u\n", (unsigned)r.last_status, mso19_status_name(r.last_status), r.polls);
            if (result < 0) fprintf(stderr, "Failed at %s: %s; power-cycle before retry.\n", r.stage ? r.stage : "validation", strerror(saved));
            else if (!stats) {
                unsigned min = 1023, max = 0, bits_or = 0, bits_and = 255;
                for (size_t i = 0; i < MSO19_SAMPLES; i++) {
                    unsigned a = samples[i].analog_raw;
                    if (a < min) min = a;
                    if (a > max) max = a;
                    bits_or |= samples[i].digital;
                    bits_and &= samples[i].digital;
                }
                fprintf(stderr, "Captured 1024 samples (3072 bytes); ADC min=%u max=%u; digital OR=0x%02X AND=0x%02X\n", min, max, bits_or, bits_and);
            }
        } else {
            result = mso19_read_capture(&d, samples);
            if (result < 0) {
                if (errno == EAGAIN) fprintf(stderr, "No capture ready; use capture to initiate an experimental acquisition.\n");
                else perror("buffer");
            }
        }
        if (result < 0) { rc = 1; }
        else if (stats) {
            print_stats(samples, dac);
            if (fflush(stdout) == EOF) { perror("statistics output"); rc = 1; }
        }
        else {
            puts("index,analog_raw,digital_hex,D0,D1,D2,D3,D4,D5,D6,D7");
            for (size_t i = 0; i < MSO19_SAMPLES; i++) {
                unsigned digital = samples[i].digital;
                printf("%zu,%u,0x%02X", i, (unsigned)samples[i].analog_raw, digital);
                for (unsigned b = 0; b < 8; b++) printf(",%u", (digital >> b) & 1u);
                putchar('\n');
            }
            if (fflush(stdout) == EOF) { perror("CSV output"); rc = 1; }
        }
    }
    mso19_close(&d);
    return rc;
}
