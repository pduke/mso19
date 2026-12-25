#ifndef MSO19_SETTINGS_H
#define MSO19_SETTINGS_H

/* Stable, versioned UI choices. Voltages stored as centivolts (0.01 V)
 * so config files are independent of locale. Never stores capture samples. */
typedef struct {
    int probe, scale, edge, timebase, rate;
    int trigger_cv, center_cv, position, stabilize;
    int width, height, maximized;
    int trigger_source, trigger_mode, trigger_pre;
    char digital_pattern[9];
    char serial[20];
} scope_settings;

void scope_settings_defaults(scope_settings *s);
/* Missing file: -1 with ENOENT and defaults. Invalid individual values
 * are ignored; valid values and unknown future keys are handled separately. */
int scope_settings_load(const char *path, scope_settings *s);
/* Atomically replaces the config using a private temporary file. */
int scope_settings_save(const char *path, const scope_settings *s);

#endif
