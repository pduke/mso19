/*
 * MSO-19 for Linux
 * gui/spi_window.h - Modeless SPI decoder window
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */
#ifndef MSO19_SPI_WINDOW_H
#define MSO19_SPI_WINDOW_H
#include <gtk/gtk.h>
#include "settings.h"
#include "mso19.h"
GtkWindow *scope_spi_new(GtkWindow *parent,scope_settings *settings,
                        void (*changed)(void *),void *data);
void scope_spi_record(GtkWindow *win,const mso19_sample *s,unsigned rate,
                      guint64 sequence);
#endif
