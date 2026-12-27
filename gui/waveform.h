/*
 * MSO-19 for Linux
 * gui/waveform.h - Waveform processing interface
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

#ifndef MSO19_WAVEFORM_H
#define MSO19_WAVEFORM_H
#include "mso19.h"

typedef struct {
    double min_v, max_v, mean_v, pp_v;
    uint8_t logic_or, logic_and;
    unsigned clipped_positive, clipped_negative; /* Raw codes 0 and 1023. */
} waveform_stats;

/* Factory center and calibration. Time uses the selected rate estimate. */
double waveform_voltage(unsigned raw, unsigned vbit_raw, unsigned probe);
int waveform_trigger_raw(double volts, unsigned vbit_raw, unsigned probe, unsigned *raw);
double waveform_time_us(size_t index, unsigned sample_rate);
/* Eight display divisions centered on center_volts; no ADC gain/offset change. */
double waveform_y_fraction(double volts, double center_volts, double volts_per_div);
double waveform_axis_voltage(unsigned division, double center_volts, double volts_per_div);
/* Fixed ten horizontal divisions. 0 time/div means entire capture.
 * A request wider than a record displays that full record at its true scale. */
typedef struct {
    double start_us, span_us, record_us;
} waveform_view;
unsigned waveform_auto_rate(double time_div_us);
/* Auto stabilization favors a record >= twice the visible time. */
unsigned waveform_auto_rate_stable(double time_div_us);
int waveform_timebase_fits(unsigned sample_rate, double time_div_us);
waveform_view waveform_viewport(unsigned sample_rate, double time_div_us, double position_pct);
/* Keep fixed pre/post-trigger margins while panning a stabilized view. */
double waveform_guarded_pan_span(waveform_view view);
waveform_view waveform_guarded_viewport(unsigned rate, double time_div_us, double position_pct);
int waveform_view_has_data(waveform_view view);
double waveform_x_fraction(size_t index, unsigned sample_rate, waveform_view view);
/* Search for a confirmed, direction-specific crossing near the preferred
 * sample index. Hysteresis is in raw ADC counts, not display volts.
 * Index is fractional (linear interpolation between real samples). */
typedef struct {
    int found;
    double index;
} waveform_edge;
waveform_edge waveform_find_edge(const mso19_sample samples[MSO19_SAMPLES],
                                 unsigned threshold, int falling,
                                 unsigned hysteresis, double preferred_index);
/* Translate the viewport only; never rotate, repeat or invent samples. */
waveform_view waveform_align_view(waveform_view view, unsigned sample_rate,
                                  waveform_edge edge);
/* Cursor geometry: normalized plot locations, actual record time/voltage. */
double waveform_cursor_time(waveform_view view, double fraction, double trigger_us);
double waveform_cursor_voltage(double fraction, double center_volts, double volts_per_div);
unsigned waveform_cursor_position(waveform_view view, unsigned rate, double fraction);
waveform_view waveform_align_position(waveform_view view, unsigned rate,
                                      waveform_edge edge, double target);
void waveform_measure(const mso19_sample samples[MSO19_SAMPLES],
                      unsigned vbit_raw, unsigned probe, waveform_stats *stats);
/* 1 if at least one full period was found. */
int waveform_frequency(const mso19_sample samples[MSO19_SAMPLES], unsigned rate,
                       double *hz, double *duty_pct);
/* Region statistics: inclusive sample bounds; NAN for unavailable timing.
 * Counts refer to complete cycles and complete high pulses in this region. */
typedef struct {
    double mean, min, max, pp, median, hz, period_ms, duty, rise_ms, fall_ms;
    unsigned cycles, pulses;
    int counts_valid;
} waveform_report;
int waveform_region(const mso19_sample samples[MSO19_SAMPLES], unsigned rate,
                    unsigned vbit, unsigned probe, double start_us, double end_us,
                    waveform_report *r);
double waveform_voltage_at(const mso19_sample samples[MSO19_SAMPLES], unsigned rate,
                           unsigned vbit, unsigned probe, double time_us);
/* Display-only inversion. A complete interval is bounded by two recorded
 * transitions; a full period needs a third transition. */
typedef struct { unsigned first, end, next; int high; } waveform_interval;
size_t waveform_intervals(const mso19_sample samples[MSO19_SAMPLES], unsigned bit,
                          int inverted, waveform_interval out[MSO19_SAMPLES]);
#endif
