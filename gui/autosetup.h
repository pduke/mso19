/*
 * MSO-19 for Linux
 * gui/autosetup.h - Finite signal-search planning, independent of GTK
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */
#ifndef MSO19_AUTOSETUP_H
#define MSO19_AUTOSETUP_H
#include "mso19.h"

/* Same stable choice indices as the main-window dropdowns. */
#define AUTOSETUP_TIMEBASE_COUNT 17u
#define AUTOSETUP_SCALE_COUNT 12u
extern const double autosetup_timebase_us[AUTOSETUP_TIMEBASE_COUNT];
extern const double autosetup_scale_v[AUTOSETUP_SCALE_COUNT];
extern const unsigned autosetup_search_rates[];
extern const size_t autosetup_search_count;

typedef enum { AUTOSETUP_ANALOG, AUTOSETUP_MSO, AUTOSETUP_DIGITAL } autosetup_view;
typedef struct {
    unsigned timebase, scale, rate, raw_trigger, channel;
    int digital, adjust_vertical;
    double hz, center_v, level_v, min_v, max_v;
} autosetup_plan;

/* Analog is preferred in MSO view, logic is a fallback. Digital uses only
 * raw digital input bits. Results describe actual samples, never hardware
 * range or gain adjustments. One independent fresh frame must verify a plan. */
int autosetup_analyze(const mso19_sample samples[MSO19_SAMPLES],unsigned rate,
                      unsigned vbit,unsigned probe,autosetup_view view,autosetup_plan *plan);
int autosetup_verify(const mso19_sample samples[MSO19_SAMPLES],unsigned rate,
                     unsigned vbit,unsigned probe,const autosetup_plan *plan);
/* In a view with analog, fit the actual accepted record independently of
 * trigger source. Update only display fields; preserve trigger and timing.
 * A flat, insufficiently resolved or clipped record leaves the plan alone. */
int autosetup_fit_analog_display(const mso19_sample samples[MSO19_SAMPLES],
                                unsigned vbit,unsigned probe,autosetup_plan *plan);
#endif
