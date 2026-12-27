/*
 * MSO-19 for Linux
 * gui/i2c_window.h - Modeless I2C decoder window
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */
#ifndef MSO19_I2C_WINDOW_H
#define MSO19_I2C_WINDOW_H
#include <gtk/gtk.h>
#include "settings.h"
#include "mso19.h"
GtkWindow *scope_i2c_new(GtkWindow *parent,scope_settings *settings,
                         void (*changed)(void *),void *data);
void scope_i2c_record(GtkWindow *win,const mso19_sample *samples,unsigned rate,
                       guint64 sequence);
#endif
