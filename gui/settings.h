/*
 * MSO-19 for Linux
 * gui/settings.h - Application settings interface
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

#ifndef MSO19_SETTINGS_H
#define MSO19_SETTINGS_H

/* Stable, versioned UI choices. Voltages stored as centivolts (0.01 V)
 * so config files are independent of locale. Never stores capture samples. */
enum { COLOR_ANALOG, COLOR_D0, COLOR_D1, COLOR_D2, COLOR_D3,
       COLOR_D4, COLOR_D5, COLOR_D6, COLOR_D7, COLOR_BACKGROUND,
       COLOR_GRID, COLOR_TEXT, COLOR_A, COLOR_B, COLOR_T_TIME,
       COLOR_T_VOLT, COLOR_COUNT };
enum { MEAS_MEAN, MEAS_MIN, MEAS_MAX, MEAS_PP, MEAS_FREQ, MEAS_PERIOD,
       MEAS_DUTY, MEAS_MEDIAN, MEAS_CYCLES, MEAS_PULSES, MEAS_RISE,
       MEAS_FALL, MEAS_AT_A, MEAS_AT_B, MEAS_COUNT };
#define SCOPE_NAME_SIZE 13
typedef struct {
    int probe, scale, edge, timebase, rate;
    int trigger_cv, center_cv, position, stabilize;
    int width, height, maximized;
    int control_width; /* 0 = initial natural width, otherwise logical pixels. */
    int trigger_source, trigger_mode, trigger_pre;
    int coupling, view_mode, trigger_sample, dc_trigger_cv;
    int cursor_ax, cursor_bx, cursor_ay, cursor_by, cursor_pick;
    int color[COLOR_COUNT], style[COLOR_COUNT], width_px[COLOR_COUNT];
    int invert_mask, digital_annotation, cursor_lines, cursor_readouts;
    int measurements, measurement_region, buffer_reference, sample_axis, show_rate;
    int spi_clock, spi_mosi, spi_miso, spi_cs, spi_mode, spi_bits, spi_lsb, spi_cs_high;
    int i2c_scl, i2c_sda;
    char channel_name[8][SCOPE_NAME_SIZE];
    char digital_pattern[9];
    char serial[20];
} scope_settings;

int scope_channel_name_valid(const char *name);
void scope_settings_defaults(scope_settings *s);
/* Missing file: -1 with ENOENT and defaults. Invalid individual values
 * are ignored; valid values and unknown future keys are handled separately. */
int scope_settings_load(const char *path, scope_settings *s);
/* Atomically replaces the config using a private temporary file. */
int scope_settings_save(const char *path, const scope_settings *s);

#endif
