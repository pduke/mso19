/*
 * MSO-19 for Linux
 * gui/setup.h - Live setup window interface
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */
#ifndef MSO19_SETUP_H
#define MSO19_SETUP_H
#include <gtk/gtk.h>
#include "settings.h"

GtkWindow *scope_setup_new(GtkWindow *parent, scope_settings *settings,
                           const char *device_info, void (*changed)(void *), void *data);
#endif
