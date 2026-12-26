/*
 * MSO-19 for Linux
 * gui/main.c - GTK4 mixed-signal instrument interface
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

#include <gtk/gtk.h>
#include <math.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "mso19.h"
#include "waveform.h"
#include "settings.h"

#define MAX_DEVICES 16u

typedef struct {
    mso19_sample samples[MSO19_SAMPLES];
    guint64 sequence;
    unsigned sample_rate, trigger_word;
    double fps;
    gboolean forced, digital;
    gint ac;
    double position;
    waveform_edge matching_edge, opposite_edge;
} Frame;

typedef struct {
    GtkApplication *application;
    GtkWidget *window, *device, *probe, *scale, *run, *stop, *scan, *save;
    GtkWidget *coupling, *cursor_readout, *cursor_pick;
    gint requested_ac;
    double dc_trigger;
    int view_mode; /* 0 MSO, 1 analog, 2 digital */
    GtkWidget *status, *metrics, *plot, *save_feedback, *trigger, *edge, *trigger_source, *digital_pattern, *rate, *timebase, *position, *rate_hint, *vertical, *clip, *range_hint, *stabilize, *mode, *position_before;
    unsigned trigger_position;
    gint requested_position;
    gboolean digital_active;
    uint8_t digital_bits, digital_ignore;
    gint requested_mode; /* 0 auto, 1 normal, 2 single */
    double cursor[2], voltage_cursor[2]; /* plot fractions */
    double visible_div, visible_pan, drag_start_x, drag_start_y;
    gboolean visible_stabilize, position_pending, threshold_pending;
    unsigned drag_position;
    int drag_line; /* 0 none, 1/2 A/B time, 3/4 A/B volts, 5/6 T time/volts */
    guint arrow_timer;
    int arrow_dx, arrow_dy;
    gboolean arrow_repeated;
    mso19_info devices[MAX_DEVICES], active;
    unsigned device_count;
    GThread *thread;
    GMutex mutex;
    gint stop_requested, requested_rate, requested_trigger;
    gboolean working;
    char worker_message[256];
    Frame shared, visible;
    unsigned visible_vbit, visible_rate, active_rate, visible_probe, initial_trigger;
    guint tick, settings_timer;
    scope_settings settings;
    char *settings_path;
    gboolean restoring, scanning;
    gboolean draw_reported, draw_frame_reported;
} App;

/* Pattern is D7..D0, using 0, 1, X (don't care). */
static gboolean parse_digital_pattern(const char *s, uint8_t *bits, uint8_t *ignore)
{
    if (!s || strlen(s)!=8) return FALSE;
    unsigned b=0, m=0;
    for (unsigned i=0;i<8;i++) {
        char c=s[i]; unsigned bit=7-i;
        if (c=='1') b|=1u<<bit;
        else if (c=='x' || c=='X') m|=1u<<bit;
        else if (c!='0') return FALSE;
    }
    if (m==255) return FALSE; /* A trigger with no constrained bits is meaningless. */
    *bits=(uint8_t)b; *ignore=(uint8_t)m;
    return TRUE;
}

static unsigned probe_factor(App *a)
{
    return gtk_drop_down_get_selected(GTK_DROP_DOWN(a->probe)) == 1 ? 10u : 1u;
}

static double time_per_div(App *a)
{
    static const double values[] = {0, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000, 100000, 200000, 500000, 1000000, 2000000};
    guint i = gtk_drop_down_get_selected(GTK_DROP_DOWN(a->timebase));
    return i < G_N_ELEMENTS(values) ? values[i] : 200;
}

static unsigned sample_rate(App *a)
{
    static const unsigned rates[] = {0, 10000, 25000, 50000, 100000, 250000, 500000, 1000000, 5000, 2500, 1000, 500, 250, 100};
    guint i = gtk_drop_down_get_selected(GTK_DROP_DOWN(a->rate));
    if (i<G_N_ELEMENTS(rates) && rates[i]) return rates[i];
    return gtk_check_button_get_active(GTK_CHECK_BUTTON(a->stabilize))?
           waveform_auto_rate_stable(time_per_div(a)):waveform_auto_rate(time_per_div(a));
}

/* Avoid triggering GTK measurement and layout for unchanged text. */
static void set_label(GtkWidget *widget, const char *text)
{
    GtkLabel *label = GTK_LABEL(widget);
    if (g_strcmp0(gtk_label_get_text(label), text) != 0)
        gtk_label_set_text(label, text);
}

static gboolean stabilize_enabled(App *a)
{
    return gtk_check_button_get_active(GTK_CHECK_BUTTON(a->stabilize));
}

static waveform_view display_view(App *a,unsigned rate)
{
    gboolean frozen=a->visible.sequence && (!a->thread || a->drag_line==5 ||
        a->drag_line==6 || a->position_pending || a->threshold_pending || rate!=sample_rate(a));
    double div=frozen?a->visible_div:time_per_div(a);
    double pos=frozen?a->visible_pan:gtk_range_get_value(GTK_RANGE(a->position));
    gboolean stable=frozen?a->visible_stabilize:stabilize_enabled(a);
    return stable?waveform_guarded_viewport(rate,div,pos):waveform_viewport(rate,div,pos);
}

/* One coordinate model for drawing, hit testing and cursor math. */
typedef struct { double x,right,top,bottom,end,w,h; } PlotGeometry;
static PlotGeometry plot_geometry(App *a,int width,int height)
{
    PlotGeometry g={.x=82,.right=width-22,.top=35};
    g.w=g.right-g.x;
    g.h=a->view_mode==2?0:a->view_mode==1?height-g.top-34:(height-95)*.60;
    g.bottom=g.top+g.h;
    g.end=a->view_mode==1?g.bottom:height-34;
    return g;
}
static double fraction(double f) { return CLAMP(f,0.0,1.0); }
static double cursor_x(PlotGeometry g,double f) { return g.x+2+(g.w-4)*fraction(f); }
static double cursor_y(PlotGeometry g,double f) { return g.top+2+(g.h-4)*fraction(f); }
static double cursor_fraction_x(PlotGeometry g,double x) { return fraction((x-g.x-2)/(g.w-4)); }
static double cursor_fraction_y(PlotGeometry g,double y) { return fraction((y-g.top-2)/(g.h-4)); }
static unsigned shown_rate(App *a)
{
    return a->visible.sequence?a->visible_rate:a->thread?a->active_rate:sample_rate(a);
}
static gboolean analog_frame(App *a)
{
    return a->visible.sequence?!a->visible.digital:
        gtk_drop_down_get_selected(GTK_DROP_DOWN(a->trigger_source))==0;
}
static waveform_view plot_view(App *a,double *trigger_us)
{
    unsigned rate=shown_rate(a);
    waveform_view v=display_view(a,rate);
    double position=a->visible.sequence?a->visible.position:g_atomic_int_get(&a->requested_position);
    gboolean stable=a->visible.sequence && (!a->thread || a->drag_line>=5 ||
        a->position_pending || a->threshold_pending || rate!=sample_rate(a))?a->visible_stabilize:stabilize_enabled(a);
    gboolean aligned=a->visible.sequence && analog_frame(a) && stable &&
        a->visible.matching_edge.found;
    if (aligned) {
        v=waveform_align_position(v,rate,a->visible.matching_edge,position==503?511.5:position);
        position=a->visible.matching_edge.index;
    }
    *trigger_us=position*1000000.0/rate;
    return v;
}

static double cursor_reference(App *a,waveform_view v,double actual)
{
    (void)v;
    if (a->drag_line==5) return a->drag_position*1000000.0/shown_rate(a);
    if (a->visible.sequence && g_atomic_int_get(&a->requested_position)!=(gint)a->visible.position)
        return g_atomic_int_get(&a->requested_position)*1000000.0/shown_rate(a);
    return actual;
}

static void refresh_time_controls(App *a)
{
    unsigned requested = sample_rate(a);
    unsigned actual = a->visible.sequence ? a->visible_rate : (a->thread ? a->active_rate : requested);
    double div = time_per_div(a);
    waveform_view v = waveform_viewport(actual, div, 50);
    gboolean pan_enabled = stabilize_enabled(a)?waveform_guarded_pan_span(v)>0.000001:
                                               v.span_us<v.record_us;
    if (gtk_widget_get_sensitive(a->position) != pan_enabled)
        gtk_widget_set_sensitive(a->position, pan_enabled);
    char msg[192];
    if (a->thread && requested != actual)
        g_snprintf(msg,sizeof msg,"Changing %g → %g kS/s",actual/1000.0,requested/1000.0);
    else if (a->visible.sequence && requested != actual)
        g_snprintf(msg,sizeof msg,"Viewing %g kS/s record; next Run %g kS/s",actual/1000.0,requested/1000.0);
    else
        g_snprintf(msg,sizeof msg,"%g kS/s%s • %g ms record%s",actual/1000.0,
                   actual==500000?"":actual>=100000?" (approx.)":" (est.)",v.record_us/1000.0,
                   stabilize_enabled(a) && v.record_us<2*v.span_us?" • limited margin":"");
    set_label(a->rate_hint,msg);
}

static double volts_per_div(App *a)
{
    static const double values[] = {0.005, 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 20};
    guint i = gtk_drop_down_get_selected(GTK_DROP_DOWN(a->scale));
    return values[i < G_N_ELEMENTS(values) ? i : 6];
}

static unsigned record_probe(App *a)
{
    return a->visible.sequence ? a->visible_probe : probe_factor(a);
}

static double vertical_center(App *a)
{
    return gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->vertical));
}

/* Save controls after a short debounce, and synchronously on window close. */
static int centivolts(double volts)
{
    return (int)(volts*100.0+(volts>=0?0.5:-0.5));
}

static gboolean save_settings_now(gpointer data)
{
    App *a=data;
    a->settings_timer=0;
    if (!a->window || !a->settings_path || a->restoring) return G_SOURCE_REMOVE;
    scope_settings *s=&a->settings;
    s->probe=(int)gtk_drop_down_get_selected(GTK_DROP_DOWN(a->probe));
    s->scale=(int)gtk_drop_down_get_selected(GTK_DROP_DOWN(a->scale));
    s->edge=(int)gtk_drop_down_get_selected(GTK_DROP_DOWN(a->edge));
    s->timebase=(int)gtk_drop_down_get_selected(GTK_DROP_DOWN(a->timebase));
    s->rate=(int)gtk_drop_down_get_selected(GTK_DROP_DOWN(a->rate));
    s->trigger_source=(int)gtk_drop_down_get_selected(GTK_DROP_DOWN(a->trigger_source));
    s->trigger_mode=(int)gtk_drop_down_get_selected(GTK_DROP_DOWN(a->mode));
    s->trigger_pre=(int)gtk_drop_down_get_selected(GTK_DROP_DOWN(a->position_before));
    const char *pattern=gtk_editable_get_text(GTK_EDITABLE(a->digital_pattern));
    uint8_t bits,ignore;
    if (parse_digital_pattern(pattern,&bits,&ignore))
        memcpy(s->digital_pattern,pattern,9);
    s->trigger_cv=centivolts(gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->trigger)));
    s->center_cv=centivolts(vertical_center(a));
    s->position=(int)gtk_range_get_value(GTK_RANGE(a->position));
    s->stabilize=gtk_check_button_get_active(GTK_CHECK_BUTTON(a->stabilize));
    s->coupling=g_atomic_int_get(&a->requested_ac);
    s->dc_trigger_cv=centivolts(s->coupling?a->dc_trigger:gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->trigger)));
    s->view_mode=a->view_mode;
    s->trigger_sample=g_atomic_int_get(&a->requested_position);
    s->cursor_pick=(int)gtk_drop_down_get_selected(GTK_DROP_DOWN(a->cursor_pick));
    s->cursor_ax=(int)(a->cursor[0]*10000+0.5);
    s->cursor_bx=(int)(a->cursor[1]*10000+0.5);
    s->cursor_ay=(int)(a->voltage_cursor[0]*10000+0.5);
    s->cursor_by=(int)(a->voltage_cursor[1]*10000+0.5);
    s->maximized=gtk_window_is_maximized(GTK_WINDOW(a->window));
    int w=0,h=0;
    if (s->maximized) gtk_window_get_default_size(GTK_WINDOW(a->window),&w,&h);
    else { w=gtk_widget_get_width(a->window); h=gtk_widget_get_height(a->window); }
    if (w>=500 && w<=10000) s->width=w;
    if (h>=320 && h<=10000) s->height=h;
    if (scope_settings_save(a->settings_path,s)<0)
        g_printerr("Settings save failed: %s: %s\n",a->settings_path,g_strerror(errno));
    return G_SOURCE_REMOVE;
}

static void queue_settings_save(App *a)
{
    if (a->restoring || a->scanning || !a->settings_path) return;
    if (a->settings_timer) g_source_remove(a->settings_timer);
    a->settings_timer=g_timeout_add(350,save_settings_now,a);
}

static void remember_device(App *a)
{
    guint i=gtk_drop_down_get_selected(GTK_DROP_DOWN(a->device));
    if (i<a->device_count && a->devices[i].calibration_valid)
        g_strlcpy(a->settings.serial,a->devices[i].usb_serial,sizeof a->settings.serial);
}

static void refresh_voltage_controls(App *a)
{
    unsigned i = gtk_drop_down_get_selected(GTK_DROP_DOWN(a->device));
    unsigned cal = a->visible.sequence ? a->visible_vbit :
                   i < a->device_count && a->devices[i].vbit_raw ? a->devices[i].vbit_raw : 42963;
    unsigned probe = record_probe(a);
    double lo = waveform_voltage(1023,cal,probe);
    double hi = waveform_voltage(0,cal,probe);
    char msg[128];
    g_snprintf(msg,sizeof msg,"ADC %+.2f to %+.2f V (%u×)",lo,hi,probe);
    set_label(a->range_hint,msg);
    gtk_spin_button_set_range(GTK_SPIN_BUTTON(a->vertical),lo,hi);
}

static void worker_state(App *a, gboolean working, const char *message)
{
    g_mutex_lock(&a->mutex);
    a->working = working;
    g_strlcpy(a->worker_message, message, sizeof a->worker_message);
    g_mutex_unlock(&a->mutex);
}

/* The programmed trigger position is 503; the exact hardware pipeline
 * delay is not yet characterized at every clock setting. Report distances
 * rather than assuming a hardware trigger is a particular crossing. */
static gboolean opposite_closer(const Frame *f)
{
    double m=f->matching_edge.index-f->position, o=f->opposite_edge.index-f->position;
    if (m<0) m=-m;
    if (o<0) o=-o;
    return f->opposite_edge.found && (!f->matching_edge.found || o<m);
}

static int acquisition_cancelled(void *data)
{
    App *a=data;
    return g_atomic_int_get(&a->stop_requested)!=0;
}

static gpointer acquisition_worker(gpointer data)
{
    App *a = data;
    mso19_device d = {.fd = -1};
    mso19_capture_report report = {0};
    char message[256];
    unsigned rate = a->active_rate; /* Worker-owned actual clock setting. */
    unsigned trigger = a->initial_trigger;
    unsigned position=a->trigger_position;
    g_printerr("Acquisition: opening %s, %u S/s, trigger ADC %u (%s edge)\n",
               a->active.port, a->active_rate, trigger & 1023u,
               trigger & 0x400u ? "falling" : "rising");
    if (mso19_open(&d, a->active.port, 2000) < 0) {
        g_snprintf(message, sizeof message, "Open failed: %s", g_strerror(errno));
        g_printerr("%s\n",message);
        worker_state(a, FALSE, message);
        return NULL;
    }
    d.trigger_position = position;
    d.cancel_capture=acquisition_cancelled;
    d.cancel_data=a;
    d.ac_coupling = g_atomic_int_get(&a->requested_ac);
    if (mso19_prepare_auto_rate(&d, a->active.dac_offset, trigger & 1023u, (trigger >> 10) & 1u, rate, &report) < 0) {
        g_snprintf(message, sizeof message, "%s: %s",
                   report.stage ? report.stage : "Setup", g_strerror(errno));
        if (report.initial_valid) g_printerr("Initial status: 0x%02X\n",(unsigned)report.initial_status);
        if (report.reset_valid) g_printerr("Post-reset status: 0x%02X\n",(unsigned)report.reset_status);
        mso19_close(&d);
        g_printerr("%s\n",message);
        worker_state(a, FALSE, message);
        return NULL;
    }
    if (a->digital_active) {
        if (mso19_auto_set_digital_trigger(&d,a->digital_bits,a->digital_ignore,
                !(trigger&0x400u),&report)<0) {
            g_snprintf(message,sizeof message,"Digital trigger setup: %s (%s)",
                       report.stage?report.stage:"unknown",g_strerror(errno));
            mso19_close(&d);
            worker_state(a,FALSE,message);
            return NULL;
        }
        g_printerr("Digital trigger armed: pattern=0x%02x ignore=0x%02x\n",
                   a->digital_bits,a->digital_ignore);
    }
    g_printerr("Acquisition: configuration complete\n");
    worker_state(a, TRUE, "Acquiring");
    gint64 start = g_get_monotonic_time();
    guint64 count = 0;
    unsigned rejected = 0;
    while (!g_atomic_int_get(&a->stop_requested)) {
        unsigned requested = (unsigned)g_atomic_int_get(&a->requested_rate);
        if (requested != rate) {
            g_snprintf(message,sizeof message,"Changing sample rate to %g kS/s",requested/1000.0);
            worker_state(a, TRUE, message);
            g_printerr("Acquisition: changing clock %u -> %u S/s\n",rate,requested);
            if (mso19_auto_set_rate(&d,requested,&report) < 0) {
                g_snprintf(message,sizeof message,"%s: %s — Stop/Run or power-cycle",
                           report.stage ? report.stage : "Clock change",g_strerror(errno));
                if (report.initial_valid) g_printerr("Clock change initial status: 0x%02X\n",(unsigned)report.initial_status);
                if (report.polls) g_printerr("Clock change final status: 0x%02X\n",(unsigned)report.last_status);
                g_printerr("%s\n",message);
                mso19_close(&d);
                worker_state(a,FALSE,message);
                return NULL;
            }
            rate = requested;
            worker_state(a,TRUE,"Acquiring");
            g_printerr("Acquisition: clock changed to %u S/s\n",rate);
            /* Coalesce further clicks before arming the next capture. */
            continue;
        }
        unsigned next_position=(unsigned)g_atomic_int_get(&a->requested_position);
        if (next_position!=position) {
            worker_state(a,TRUE,"Changing trigger position");
            if (mso19_auto_set_position(&d,next_position,&report)<0) {
                g_snprintf(message,sizeof message,"%s: %s — Stop/Run or power-cycle",
                           report.stage?report.stage:"Position change",g_strerror(errno));
                mso19_close(&d);
                worker_state(a,FALSE,message);
                return NULL;
            }
            position=next_position;
            continue;
        }
        d.ac_coupling = g_atomic_int_get(&a->requested_ac); /* next arm applies it */
        unsigned requested_trigger=(unsigned)g_atomic_int_get(&a->requested_trigger);
        if (!a->digital_active && requested_trigger != trigger) {
            worker_state(a,TRUE,"Changing trigger");
            if (mso19_auto_set_trigger(&d,requested_trigger & 1023u,
                                       (requested_trigger >> 10) & 1u,&report)<0) {
                g_snprintf(message,sizeof message,"%s: %s — Stop/Run or power-cycle",
                           report.stage?report.stage:"Trigger change",g_strerror(errno));
                g_printerr("%s\n",message);
                mso19_close(&d);
                worker_state(a,FALSE,message);
                return NULL;
            }
            trigger=requested_trigger;
            worker_state(a,TRUE,"Acquiring");
            /* Coalesce further knob changes before arming. */
            continue;
        }
        Frame f = {0};
        f.sample_rate = rate;
        f.trigger_word = trigger;
        f.digital=a->digital_active;
        f.ac=d.ac_coupling;
        if (mso19_auto_capture(&d, f.samples, &report) < 0) {
            if (errno==ECANCELED && g_atomic_int_get(&a->stop_requested)) break;
            g_snprintf(message, sizeof message, "%s: %s — power-cycle before retry",
                       report.stage ? report.stage : "Acquisition", g_strerror(errno));
            mso19_close(&d);
            g_printerr("%s\n",message);
            worker_state(a, FALSE, message);
            return NULL;
        }
        f.sequence = ++count;
        if (count == 1) g_printerr("Acquisition: first complete frame (%u samples)\n",(unsigned)MSO19_SAMPLES);
        f.forced = report.forced != 0;
        f.position = position;
        unsigned threshold=trigger&1023u;
        int falling=(trigger>>10)&1u;
        f.matching_edge=waveform_find_edge(f.samples,threshold,falling,3,(double)position);
        f.opposite_edge=waveform_find_edge(f.samples,threshold,!falling,3,(double)position);
        if (count==1 || count%50==0) {
            char same[32]="none",other[32]="none";
            if (f.matching_edge.found) g_snprintf(same,sizeof same,"%.1f",f.matching_edge.index);
            if (f.opposite_edge.found) g_snprintf(other,sizeof other,"%.1f",f.opposite_edge.index);
            g_printerr("Trigger check: frame %" G_GUINT64_FORMAT " rate=%u hardware=%s wanted=%s @%u; matching=%s opposite=%s\n",
                       count,rate,f.forced?"forced":"normal",falling?"falling":"rising",threshold,same,other);
        }
        int mode = g_atomic_int_get(&a->requested_mode);
        /* The hardware can fire on noise on the wrong slope. Drop those,
         * but show one after 10 in a row so the screen cannot freeze. */
        double miss = f.matching_edge.index - f.position;
        if (rate>=10000 && !a->digital_active && !f.forced && (!f.matching_edge.found || miss > 40 || miss < -40) &&
            ++rejected < 10)
            continue;
        rejected = 0;
        if (mode && f.forced) { /* Normal/Single: show only real triggers. */
            worker_state(a, TRUE, "Waiting for trigger");
            continue;
        }
        double seconds = (g_get_monotonic_time()-start)/1000000.0;
        f.fps = seconds > 0 ? count/seconds : 0.0;
        g_mutex_lock(&a->mutex);
        a->shared = f;
        g_mutex_unlock(&a->mutex);
        if (mode == 2) break;
        if (mode) worker_state(a, TRUE, "Acquiring");
    }
    mso19_close(&d);
    worker_state(a, FALSE, "Stopped");
    g_printerr("Acquisition: stopped after %" G_GUINT64_FORMAT " frames\n", count);
    return NULL;
}

static void refresh_metrics(App *a)
{
    if (!a->visible.sequence) {
        char blank[256];
        g_snprintf(blank,sizeof blank,"Mean %9s V  Min %9s V  Max %9s V  Vpp %9s V  Freq %10s Hz  Period %12s ms  Duty %6s %%","--","--","--","--","--","--","--");
        set_label(a->metrics,blank);
        set_label(a->clip,"");
        gtk_widget_set_sensitive(a->save, FALSE);
        return;
    }
    waveform_stats s;
    waveform_measure(a->visible.samples, a->visible_vbit, record_probe(a), &s);
    char buf[256], hz_text[16],period_text[20], duty_text[16];
    double hz, duty;
    if (waveform_frequency(a->visible.samples, a->visible_rate, &hz, &duty)) {
        g_snprintf(hz_text,sizeof hz_text,"%10.1f",hz);
        g_snprintf(period_text,sizeof period_text,"%12.4f",1000.0/hz);
        g_snprintf(duty_text,sizeof duty_text,"%6.1f",duty);
    } else {
        g_snprintf(hz_text,sizeof hz_text,"%10s","--");
        g_snprintf(period_text,sizeof period_text,"%12s","--");
        g_snprintf(duty_text,sizeof duty_text,"%6s","--");
    }
    g_snprintf(buf,sizeof buf,
               "Mean %+9.4f V  Min %+9.4f V  Max %+9.4f V  Vpp %9.4f V  Freq %s Hz  Period %s ms  Duty %s %%",
               s.mean_v,s.min_v,s.max_v,s.pp_v,hz_text,period_text,duty_text);
    set_label(a->metrics,buf);
    if (s.clipped_positive || s.clipped_negative) {
        char clip[96];
        g_snprintf(clip,sizeof clip,"ADC CLIP%s%s (%u samples)",
                   s.clipped_positive?" +":"",s.clipped_negative?" −":"",
                   s.clipped_positive+s.clipped_negative);
        set_label(a->clip,clip);
    } else set_label(a->clip,"");
    gtk_widget_set_sensitive(a->save, TRUE);
}

static void select_device(App *a)
{
    guint i = gtk_drop_down_get_selected(GTK_DROP_DOWN(a->device));
    gboolean valid = i < a->device_count &&
        a->devices[i].calibration_valid && a->devices[i].vbit_raw &&
        a->devices[i].dac_offset && a->devices[i].dac_offset <= 1023;
    gtk_widget_set_sensitive(a->run, !a->thread && valid);
}

static void device_or_probe_changed(GObject *object, GParamSpec *pspec, gpointer data);

static void rescan(GtkButton *button, gpointer data)
{
    (void)button;
    App *a = data;
    if (a->thread) return;
    int n = mso19_discover(a->devices, MAX_DEVICES);
    a->device_count = n > 0 ? MIN((unsigned)n, MAX_DEVICES) : 0;
    g_printerr("Scan: %u matching instruments%s\n",a->device_count,n<0?" (discovery error)":"");
    GtkStringList *model = gtk_string_list_new(NULL);
    for (unsigned i = 0; i < a->device_count; ++i) {
        char b[MSO19_PATH_SIZE + 64];
        g_snprintf(b, sizeof b, "%s — S/N %06u", a->devices[i].port,
                   a->devices[i].serial_number);
        gtk_string_list_append(model, b);
    }
    if (!a->device_count) gtk_string_list_append(model, "No MSO-19 found");
    guint selected=0;
    for (unsigned i=0;i<a->device_count;i++)
        if (a->settings.serial[0] && !strcmp(a->settings.serial,a->devices[i].usb_serial)) {
            selected=i; break;
        }
    a->scanning=TRUE;
    gtk_drop_down_set_model(GTK_DROP_DOWN(a->device), G_LIST_MODEL(model));
    g_object_unref(model);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->device),selected);
    a->scanning=FALSE;
    if (!a->settings.serial[0]) remember_device(a);
    device_or_probe_changed(NULL,NULL,a);
    set_label(a->status, n < 0 ? "Discovery failed" :
                       a->device_count ? "Ready — select Run" :
                       "Connect the MSO-19 and select Scan");
}

static void run_clicked(GtkButton *button, gpointer data)
{
    (void)button;
    App *a = data;
    g_printerr("Run clicked\n");
    if (a->thread) return;
    guint i = gtk_drop_down_get_selected(GTK_DROP_DOWN(a->device));
    if (i >= a->device_count) return;
    mso19_info info;
    if (mso19_identify(a->devices[i].port, &info) < 0 ||
        !info.calibration_valid || !info.vbit_raw || !info.dac_offset ||
        info.dac_offset > 1023 ||
        strcmp(info.usb_serial, a->devices[i].usb_serial)) {
        set_label(a->status, "Device changed or calibration unavailable — Scan again");
        g_printerr("Run blocked: device changed or calibration unavailable\n");
        return;
    }
    gtk_spin_button_update(GTK_SPIN_BUTTON(a->trigger));
    unsigned raw;
    if (waveform_trigger_raw(gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->trigger)),
                             info.vbit_raw, probe_factor(a), &raw) < 0) {
        set_label(a->status, "Trigger level outside ADC range");
        g_printerr("Run blocked: trigger level outside ADC range\n");
        return;
    }
    a->digital_active=gtk_drop_down_get_selected(GTK_DROP_DOWN(a->trigger_source))==1;
    if (a->digital_active && !parse_digital_pattern(
            gtk_editable_get_text(GTK_EDITABLE(a->digital_pattern)),
            &a->digital_bits,&a->digital_ignore)) {
        set_label(a->status,"Digital pattern must be 8 characters (D7..D0: 0, 1, X), at least one 0/1");
        return;
    }
    a->initial_trigger=raw | (gtk_drop_down_get_selected(GTK_DROP_DOWN(a->edge))==1?0x400u:0u);
    g_atomic_int_set(&a->requested_trigger,(gint)a->initial_trigger);
    a->trigger_position=(unsigned)g_atomic_int_get(&a->requested_position);
    if (a->trigger_position<3 || a->trigger_position>1020) a->trigger_position=503;
    remember_device(a);
    queue_settings_save(a);
    a->active = info;
    a->active_rate = sample_rate(a);
    g_atomic_int_set(&a->requested_rate,(gint)a->active_rate);
    a->visible_rate = a->active_rate;
    a->visible_vbit = info.vbit_raw;
    a->visible_probe = probe_factor(a);
    memset(&a->visible, 0, sizeof a->visible);
    a->visible_div=time_per_div(a);
    a->visible_pan=gtk_range_get_value(GTK_RANGE(a->position));
    a->visible_stabilize=stabilize_enabled(a);
    a->position_pending=FALSE;
    a->threshold_pending=FALSE;
    a->draw_frame_reported = FALSE;
    g_mutex_lock(&a->mutex);
    memset(&a->shared, 0, sizeof a->shared);
    g_mutex_unlock(&a->mutex);
    g_atomic_int_set(&a->stop_requested, 0);
    worker_state(a, TRUE, "Configuring — 2-second initial settle");
    a->thread = g_thread_new("mso-acquisition", acquisition_worker, a);
    gtk_widget_set_sensitive(a->run, FALSE);
    gtk_widget_set_sensitive(a->stop, TRUE);
    gtk_widget_set_sensitive(a->scan, FALSE);
    gtk_widget_set_sensitive(a->device, FALSE);
    gtk_widget_set_sensitive(a->trigger_source,FALSE);
    gtk_widget_set_sensitive(a->digital_pattern,FALSE);
    if (a->digital_active) gtk_widget_set_sensitive(a->edge,FALSE);
    refresh_metrics(a);
    refresh_voltage_controls(a);
    refresh_time_controls(a);
    gtk_widget_queue_draw(a->plot);
}

static void stop_clicked(GtkButton *button, gpointer data)
{
    (void)button;
    App *a = data;
    g_atomic_int_set(&a->stop_requested, 1);
    gtk_widget_set_sensitive(a->stop, FALSE);
    set_label(a->status, "Stopping acquisition...");
}

static void refresh_cursor_readout(App *a)
{
    double trigger_us;
    waveform_view view=plot_view(a,&trigger_us);
    trigger_us=cursor_reference(a,view,trigger_us);
    double t[2],volts[2];
    for (int i=0;i<2;i++) {
        t[i]=waveform_cursor_time(view,a->cursor[i],trigger_us);
        if(fabs(t[i])<.05) t[i]=0;
        volts[i]=waveform_cursor_voltage(a->voltage_cursor[i],vertical_center(a),volts_per_div(a));
    }
    gboolean show_a=a->view_mode!=2;
    char readings[256];
    /* Fixed widths and decimal counts keep the fields stationary. At all
     * supported timebases these fields cover the entire display range. */
    if (show_a)
        g_snprintf(readings,sizeof readings,
            "A %+12.4f ms %+9.4f V  B %+12.4f ms %+9.4f V  A-B %+12.4f ms %+9.4f V  T %+9.4f V",
            t[0]/1000,volts[0],t[1]/1000,volts[1],(t[0]-t[1])/1000,volts[0]-volts[1],
            gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->trigger)));
    else
        g_snprintf(readings,sizeof readings,"A %+12.4f ms %9s V  B %+12.4f ms %9s V  A-B %+12.4f ms %9s V  T %9s V",
                   t[0]/1000,"--",t[1]/1000,"--",(t[0]-t[1])/1000,"--","--");
    set_label(a->cursor_readout,readings);
}

static gboolean update_ui(gpointer data)
{
    App *a = data;
    refresh_cursor_readout(a);
    if (!a->thread) return G_SOURCE_CONTINUE;
    Frame f;
    char state[256], message[320];
    gboolean working;
    g_mutex_lock(&a->mutex);
    f = a->shared;
    working = a->working;
    g_strlcpy(state, a->worker_message, sizeof state);
    g_mutex_unlock(&a->mutex);
    if (a->position_pending && f.sequence && f.position==g_atomic_int_get(&a->requested_position))
        a->position_pending=FALSE;
    if (a->threshold_pending && f.sequence && f.trigger_word==(unsigned)g_atomic_int_get(&a->requested_trigger))
        a->threshold_pending=FALSE;
    if (f.sequence && f.sequence != a->visible.sequence && a->drag_line<5 &&
        !a->position_pending && !a->threshold_pending &&
        (!working || !a->visible.sequence || f.sample_rate==sample_rate(a))) {
        if (!a->visible.sequence)
            g_printerr("Display: received first frame\n");
        gboolean rate_changed = !a->visible.sequence || a->visible_rate != f.sample_rate;
        if (!a->visible.sequence || f.sample_rate==sample_rate(a)) {
            a->visible_div=time_per_div(a);
            a->visible_pan=gtk_range_get_value(GTK_RANGE(a->position));
            a->visible_stabilize=stabilize_enabled(a);
        }
        a->visible = f;
        a->visible_rate = f.sample_rate;
        if (rate_changed) {
            refresh_time_controls(a);
            refresh_voltage_controls(a);
        }
        refresh_metrics(a);
        refresh_cursor_readout(a);
        gtk_widget_queue_draw(a->plot);
    }
    if (working && g_atomic_int_get(&a->stop_requested)) {
        set_label(a->status, "Stopping acquisition...");
    } else if (working && g_str_has_prefix(state,"Changing ")) {
        set_label(a->status,state);
    } else if (working && (a->position_pending || a->threshold_pending || a->drag_line>=5)) {
        set_label(a->status,a->drag_line>=5?"Trigger adjustment — display held":"Applying trigger adjustment…");
    } else if (working && g_str_has_prefix(state,"Waiting for trigger")) {
        set_label(a->status,state);
    } else if (working && f.sequence) {
        char check[112];
        if (a->digital_active) {
            g_snprintf(check,sizeof check,"Digital pattern D7..D0");
        } else if (f.matching_edge.found) {
            g_snprintf(check,sizeof check,"%s %s %.0f%s",
                       gtk_check_button_get_active(GTK_CHECK_BUTTON(a->stabilize))?"Aligned":"Found",
                       f.trigger_word&0x400u?"↓":"↑",f.matching_edge.index,
                       opposite_closer(&f)?" (opposite nearer center)":"");
        } else g_snprintf(check,sizeof check,"No matching edge%s",f.opposite_edge.found?" (opposite found)":"");
        waveform_view coverage=display_view(a,f.sample_rate);
        if (!a->digital_active && stabilize_enabled(a) && f.matching_edge.found)
            coverage=waveform_align_position(coverage,f.sample_rate,f.matching_edge,f.position==503?511.5:f.position);
        g_snprintf(message,sizeof message,"Frame %" G_GUINT64_FORMAT " • %g S/s%s • %.1f fps • %s • %s%s%s",
                   f.sequence,(double)f.sample_rate,f.sample_rate<10000?" (est.)":"",f.fps,f.forced?"Auto-forced":"HW normal",check,
                   waveform_view_has_data(coverage)?"":" • Partial record",
                   f.trigger_word!=(unsigned)g_atomic_int_get(&a->requested_trigger)?" • Trigger pending":"");
        set_label(a->status, message);
    } else {
        set_label(a->status, state);
    }
    if (!working) {
        g_thread_join(a->thread);
        a->thread = NULL;
        gtk_widget_set_sensitive(a->stop, FALSE);
        gtk_widget_set_sensitive(a->scan, TRUE);
        gtk_widget_set_sensitive(a->device, TRUE);
        gtk_widget_set_sensitive(a->probe, TRUE);
        gtk_widget_set_sensitive(a->trigger, TRUE);
        gtk_widget_set_sensitive(a->edge, TRUE);
        gtk_widget_set_sensitive(a->trigger_source,TRUE);
        gtk_widget_set_sensitive(a->digital_pattern,TRUE);
        a->position_pending=FALSE;
        a->threshold_pending=FALSE;
        gtk_widget_set_sensitive(a->rate, TRUE);
        select_device(a);
        refresh_time_controls(a);
        gtk_widget_queue_draw(a->plot);
    }
    return G_SOURCE_CONTINUE;
}

static void request_trigger(App *a);

static void device_or_probe_changed(GObject *object, GParamSpec *pspec, gpointer data)
{
    (void)pspec;
    App *a = data;
    if (a->scanning) return;
    if (a->thread) {
        /* Probe factor only rescales volts, so it can change while running. */
        if (object!=G_OBJECT(a->probe)) return;
        unsigned factor=probe_factor(a);
        double volts=gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->trigger));
        double lsb=a->active.vbit_raw/10000000.0*factor;
        a->visible_probe=factor;
        gtk_spin_button_set_range(GTK_SPIN_BUTTON(a->trigger),-510*lsb,511*lsb);
        gtk_spin_button_set_increments(GTK_SPIN_BUTTON(a->trigger),0.01*factor,0.1*factor);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->trigger),volts);
        request_trigger(a);
        refresh_metrics(a);
        refresh_voltage_controls(a);
        queue_settings_save(a);
        return;
    }
    if (object==G_OBJECT(a->device) && !a->restoring) remember_device(a);
    select_device(a);
    unsigned i = gtk_drop_down_get_selected(GTK_DROP_DOWN(a->device));
    unsigned cal = i < a->device_count && a->devices[i].vbit_raw ?
                   a->devices[i].vbit_raw : 42963;
    double step = cal / 10000000.0 * probe_factor(a);
    /* Conservative rounded limits keep typed values within ADC range. */
    gtk_spin_button_set_range(GTK_SPIN_BUTTON(a->trigger), -510*step, 511*step);
    gtk_spin_button_set_increments(GTK_SPIN_BUTTON(a->trigger), 0.01*probe_factor(a), 0.1*probe_factor(a));
    refresh_metrics(a);
    refresh_voltage_controls(a);
    refresh_time_controls(a);
    gtk_widget_queue_draw(a->plot);
    queue_settings_save(a);
}

/* Timebase, sample rate and display gain do not change calibration. */
static void display_changed(GObject *object, GParamSpec *pspec, gpointer data)
{
    (void)object; (void)pspec;
    App *a = data;
    if (a->thread)
        g_atomic_int_set(&a->requested_rate,(gint)sample_rate(a));
    refresh_time_controls(a);
    gtk_widget_queue_draw(a->plot);
    queue_settings_save(a);
}

static void vertical_changed(GtkSpinButton *spin, gpointer data)
{
    (void)spin;
    App *a = data;
    gtk_widget_queue_draw(a->plot);
    queue_settings_save(a);
}

static void vertical_reset(GtkButton *button, gpointer data)
{
    (void)button;
    App *a = data;
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->vertical),0);
}

static void position_changed(GtkRange *range, gpointer data)
{
    (void)range;
    App *a = data;
    gtk_widget_queue_draw(a->plot);
    queue_settings_save(a);
}

static void request_trigger(App *a)
{
    if (a->thread && !a->digital_active && a->drag_line!=6) {
        unsigned raw;
        if (waveform_trigger_raw(gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->trigger)),
                                 a->active.vbit_raw,a->visible_probe,&raw)==0) {
            unsigned word=raw | (gtk_drop_down_get_selected(GTK_DROP_DOWN(a->edge))==1?0x400u:0u);
            g_atomic_int_set(&a->requested_trigger,(gint)word);
        }
    }
    gtk_widget_queue_draw(a->plot);
    queue_settings_save(a);
}

static void stabilize_changed(GtkCheckButton *button, gpointer data)
{
    (void)button;
    App *a=data;
    /* Auto mode may need a different physical clock to leave margin. */
    if (a->thread) g_atomic_int_set(&a->requested_rate,(gint)sample_rate(a));
    refresh_time_controls(a);
    gtk_widget_queue_draw(a->plot);
    queue_settings_save(a);
}

static void trigger_changed(GtkSpinButton *spin, gpointer data)
{
    (void)spin;
    request_trigger(data);
}

static void edge_changed(GObject *object, GParamSpec *pspec, gpointer data)
{
    (void)object; (void)pspec;
    request_trigger(data);
}

static void rgb(cairo_t *cr, double r, double g, double b)
{
    cairo_set_source_rgb(cr, r, g, b);
}

static void plot_text(cairo_t *cr, double x, double y, const char *s)
{
    cairo_move_to(cr, x, y);
    cairo_show_text(cr, s);
}

static void line(cairo_t *cr, double x1, double y1, double x2, double y2)
{
    cairo_move_to(cr, x1, y1);
    cairo_line_to(cr, x2, y2);
    cairo_stroke(cr);
}

static void settings_selection_changed(GObject *object, GParamSpec *pspec, gpointer data)
{
    (void)object; (void)pspec;
    queue_settings_save(data);
}

static void settings_text_changed(GtkEditable *editable, gpointer data)
{
    (void)editable;
    queue_settings_save(data);
}

static void mode_changed(GObject *object, GParamSpec *pspec, gpointer data)
{
    (void)pspec;
    App *a = data;
    g_atomic_int_set(&a->requested_mode,(gint)gtk_drop_down_get_selected(GTK_DROP_DOWN(object)));
    queue_settings_save(a);
}

static double trigger_y_fraction(App *a)
{
    return fraction(waveform_y_fraction(gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->trigger)),
                                        vertical_center(a),volts_per_div(a)));
}

static int cursor_hit(App *a,double px,double py)
{
    PlotGeometry g=plot_geometry(a,gtk_widget_get_width(a->plot),gtk_widget_get_height(a->plot));
    if (g.w<=4 || py<g.top-8 || py>g.end+8 || px<g.x-8 || px>g.right+8) return 0;
    double t;
    waveform_view v=plot_view(a,&t);
    double tx=cursor_x(g,(cursor_reference(a,v,t)-v.start_us)/v.span_us);
    double xs[]={cursor_x(g,a->cursor[0]),cursor_x(g,a->cursor[1]),tx};
    double ys[]={cursor_y(g,a->voltage_cursor[0]),cursor_y(g,a->voltage_cursor[1]),
                 cursor_y(g,trigger_y_fraction(a))};
    /* The analog threshold has an exclusive handle at the right edge;
     * the time trigger has a separate top handle. */
    if(g.h>4 && fabs(px-(g.right-8))<=12 && fabs(py-ys[2])<=9) return 6;
    if (fabs(px-tx)<=8 && fabs(py-(g.top+10))<=8) return 5;
    int selected=a->cursor_pick && gtk_drop_down_get_selected(GTK_DROP_DOWN(a->cursor_pick))==1?1:0;
    int order[]={selected,1-selected,2}; /* Select A or B to disambiguate coincident lines. */
    double best=8.01;
    int hit=0;
    for (int j=0;j<3;j++) {
        int i=order[j];
        double dx=fabs(px-xs[i]);
        if (dx<best) {best=dx;hit=i==2?5:i+1;}
        if (g.h>4 && py<=g.bottom+2) {
            double dy=fabs(py-ys[i]);
            if (dy<best) {best=dy;hit=i==2?6:i+3;}
        }
    }
    return hit;
}

static void cursor_motion(GtkEventControllerMotion *c,double x,double y,gpointer data)
{
    (void)c;
    App *a=data;
    int line=a->drag_line?a->drag_line:cursor_hit(a,x,y);
    gtk_widget_set_cursor_from_name(a->plot,line==1||line==2||line==5?"ew-resize":
                                            line?"ns-resize":"default");
}

static void request_position(App *a,unsigned position)
{
    g_atomic_int_set(&a->requested_position,(gint)position);
    if (a->thread && a->visible.sequence && position!=(unsigned)a->visible.position)
        a->position_pending=TRUE;
    else a->position_pending=FALSE;
    queue_settings_save(a);
    gtk_widget_queue_draw(a->plot);
}

static void preset_changed(GObject *object,GParamSpec *pspec,gpointer data)
{
    (void)pspec;
    App *a=data;
    static const unsigned positions[]={205,503,819};
    guint i=gtk_drop_down_get_selected(GTK_DROP_DOWN(object));
    if (i<3) request_position(a,positions[i]);
}

static void drag_begin(GtkGestureDrag *gesture,double x,double y,gpointer data)
{
    App *a=data;
    int hit=cursor_hit(a,x,y);
    if (!hit) {
        gtk_gesture_set_state(GTK_GESTURE(gesture),GTK_EVENT_SEQUENCE_DENIED);
        return;
    }
    a->drag_start_x=x;a->drag_start_y=y;
    a->drag_position=(unsigned)g_atomic_int_get(&a->requested_position);
    a->drag_line=hit;
    if (a->drag_line==1 || a->drag_line==2)
        gtk_drop_down_set_selected(GTK_DROP_DOWN(a->cursor_pick),a->drag_line-1);
    if (a->drag_line==3 || a->drag_line==4)
        gtk_drop_down_set_selected(GTK_DROP_DOWN(a->cursor_pick),a->drag_line-3);
    gtk_widget_queue_draw(a->plot);
}

static void drag_update(GtkGestureDrag *gesture,double dx,double dy,gpointer data)
{
    (void)gesture;
    App *a=data;
    PlotGeometry g=plot_geometry(a,gtk_widget_get_width(a->plot),gtk_widget_get_height(a->plot));
    if (g.w<=0) return;
    double x=cursor_fraction_x(g,a->drag_start_x+dx);
    double y=g.h>4?cursor_fraction_y(g,a->drag_start_y+dy):0;
    switch(a->drag_line) {
    case 1:case 2:a->cursor[a->drag_line-1]=x;break;
    case 3:case 4:a->voltage_cursor[a->drag_line-3]=y;break;
    case 5: {
        double t; waveform_view v=plot_view(a,&t);
        a->drag_position=waveform_cursor_position(v,shown_rate(a),x);
        break;
    }
    case 6:gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->trigger),
              waveform_cursor_voltage(y,vertical_center(a),volts_per_div(a)));break;
    default:return;
    }
    gtk_widget_queue_draw(a->plot);
}
static void drag_end(GtkGestureDrag *gesture,double dx,double dy,gpointer data)
{
    App *a=data;
    drag_update(gesture,dx,dy,data);
    if (a->drag_line==5) {
        request_position(a,a->drag_position);
        /* Custom is a display-only selection; it does not reset the register. */
        gtk_drop_down_set_selected(GTK_DROP_DOWN(a->position_before),3);
    }
    int line=a->drag_line;
    a->drag_line=0;
    if (line==6) {
        request_trigger(a);
        a->threshold_pending=a->thread && !a->digital_active && a->visible.sequence &&
            a->visible.trigger_word!=(unsigned)g_atomic_int_get(&a->requested_trigger);
    }
    queue_settings_save(a);
    gtk_widget_queue_draw(a->plot);
}
static void drag_cancel(GtkGesture *gesture,GdkEventSequence *sequence,gpointer data)
{
    (void)gesture;(void)sequence;
    App *a=data;int line=a->drag_line;a->drag_line=0;
    if(line==6) request_trigger(a);
    gtk_widget_queue_draw(a->plot);
}

static void arrow_step(App *a)
{
    int i=gtk_drop_down_get_selected(GTK_DROP_DOWN(a->cursor_pick))==1;
    a->cursor[i]=fraction(a->cursor[i]+a->arrow_dx*.001); /* 1/100 horizontal division */
    if (a->view_mode!=2) a->voltage_cursor[i]=fraction(a->voltage_cursor[i]+a->arrow_dy*.00125);
    gtk_widget_queue_draw(a->plot);
    queue_settings_save(a);
}
static gboolean arrow_repeat(gpointer data)
{
    App *a=data;a->arrow_repeated=TRUE;arrow_step(a);return G_SOURCE_CONTINUE;
}
static gboolean arrow_delay(gpointer data)
{
    App *a=data;a->arrow_repeated=TRUE;arrow_step(a);
    a->arrow_timer=g_timeout_add(70,arrow_repeat,a);
    return G_SOURCE_REMOVE;
}
static void arrow_pressed(GtkGestureClick *c,int n,double x,double y,gpointer data)
{
    (void)n;(void)x;(void)y;
    App *a=data;GtkWidget *w=gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(c));
    a->arrow_dx=GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w),"dx"));
    a->arrow_dy=GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w),"dy"));
    if (a->arrow_timer) g_source_remove(a->arrow_timer);
    a->arrow_repeated=FALSE;
    a->arrow_timer=g_timeout_add(350,arrow_delay,a);
}
static void arrow_released(GtkGestureClick *c,int n,double x,double y,gpointer data)
{
    (void)c;(void)n;(void)x;(void)y;
    App *a=data;
    if (a->arrow_timer) {g_source_remove(a->arrow_timer);a->arrow_timer=0;}
}
static void arrow_cancel(GtkGesture *c,GdkEventSequence *seq,gpointer data)
{
    (void)c;(void)seq;
    App *a=data;
    if (a->arrow_timer) {g_source_remove(a->arrow_timer);a->arrow_timer=0;}
}
static void arrow_clicked(GtkButton *b,gpointer data)
{
    App *a=data;
    a->arrow_dx=GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b),"dx"));
    a->arrow_dy=GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b),"dy"));
    if (!a->arrow_repeated) arrow_step(a);
    a->arrow_repeated=FALSE;
}

static void view_toggled(GtkToggleButton *b, gpointer data)
{
    App *a=data;
    if (!gtk_toggle_button_get_active(b)) return;
    a->view_mode=GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b),"view"));
    if (a->plot) gtk_widget_queue_draw(a->plot);
    queue_settings_save(a);
}

/* G, 0 or F5 toggles Run/Stop, except while typing in a field. */
static gboolean key_pressed(GtkEventControllerKey *c, guint key, guint code,
                            GdkModifierType mods, gpointer data)
{
    (void)c; (void)code;
    App *a=data;
    GtkWidget *focus=gtk_window_get_focus(GTK_WINDOW(a->window));
    if ((focus && GTK_IS_EDITABLE(focus)) || (mods&(GDK_CONTROL_MASK|GDK_ALT_MASK)))
        return FALSE;
    if (key!=GDK_KEY_g && key!=GDK_KEY_G && key!=GDK_KEY_0 &&
        key!=GDK_KEY_KP_0 && key!=GDK_KEY_F5) return FALSE;
    if (gtk_widget_get_sensitive(a->run)) g_signal_emit_by_name(a->run,"clicked");
    else if (gtk_widget_get_sensitive(a->stop)) g_signal_emit_by_name(a->stop,"clicked");
    return TRUE;
}

static void coupling_changed(GObject *object, GParamSpec *pspec, gpointer data)
{
    (void)pspec;
    App *a=data;
    int ac=gtk_drop_down_get_selected(GTK_DROP_DOWN(object))==1;
    g_atomic_int_set(&a->requested_ac,ac);
    /* AC: zero in the middle. DC: zero one division above the bottom. */
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->vertical),ac?0:3*volts_per_div(a));
    if (ac) a->dc_trigger=gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->trigger));
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->trigger),ac?0:a->dc_trigger);
    gtk_widget_queue_draw(a->plot);
    queue_settings_save(a);
}

/* As on a bench scope, time/div picks the sample rate so the trace fills the screen. */
static void timebase_selected(GObject *object, GParamSpec *pspec, gpointer data)
{
    (void)object; (void)pspec;
    App *a=data;
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->rate),0);
}

static void draw_plot(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
    (void)area;
    App *a = data;
    rgb(cr, .055, .078, .10);
    cairo_paint(cr);
    if (!a->draw_reported) {
        g_printerr("Display: drawing area allocated %d x %d\n",width,height);
        a->draw_reported = TRUE;
    }
    if (width < 240 || height < 240) {
        rgb(cr, .72, .81, .84);
        cairo_set_font_size(cr, 12);
        plot_text(cr, 8, 20, "Enlarge window");
        return;
    }
    PlotGeometry geom=plot_geometry(a,width,height);
    const double x=geom.x,right=geom.right,top=geom.top;
    const int show_a = a->view_mode != 2, show_d = a->view_mode != 1;
    const double w = right-x;
    const double h=geom.h;
    const double bottom = top+h, digital_top = show_a && show_d ? bottom+29 : bottom;
    const double lane = show_d ? (height-digital_top-34)/8.0 : 0;
    const double vdiv = volts_per_div(a), center = top+h/2;
    const double zero_center = vertical_center(a);
    char b[64];
    cairo_select_font_face(cr,"monospace",CAIRO_FONT_SLANT_NORMAL,CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11);
    rgb(cr,.63,.74,.78);
    if (show_a)
        g_snprintf(b,sizeof b,"A1   %.3g V/div  •  %s",vdiv,
            (a->visible.sequence?a->visible.ac:g_atomic_int_get(&a->requested_ac))?"AC":"DC");
    else g_snprintf(b,sizeof b,"D0–D7");

    plot_text(cr,x,20,b);
    cairo_set_line_width(cr,0.8);
    for (int i=0;i<=10;i++) {
        double xx=x+w*i/10.0;
        rgb(cr,.14,.22,.25);
        line(cr,xx,top,xx,digital_top+lane*8);
    }
    for (int i=0;show_a && i<=8;i++) {
        double y=top+h*i/8.0;
        rgb(cr,i==4?.20:.14,i==4?.30:.22,i==4?.33:.25);
        line(cr,x,y,right,y);
        rgb(cr,.61,.73,.77);
        double grid_v = waveform_axis_voltage((unsigned)i,zero_center,vdiv);
        g_snprintf(b,sizeof b,vdiv<0.05?"%+.3f V":"%+.2f V",grid_v);
        plot_text(cr,5,y+4,b);
    }
    double ground_y = top+h*waveform_y_fraction(0,zero_center,vdiv);
    if (show_a && ground_y >= top && ground_y <= bottom) {
        rgb(cr,.33,.43,.47);
        line(cr,x,ground_y,right,ground_y);
        plot_text(cr,x+2,ground_y-3,"0 V");
    }
    for (int i=0;show_d && i<8;i++) {
        double y=digital_top+i*lane;
        rgb(cr,.14,.22,.25);
        line(cr,x,y+lane,right,y+lane);
        rgb(cr,.49,.80,.72);
        g_snprintf(b,sizeof b,"D%d",i);
        plot_text(cr,39,y+lane*.70,b);
    }
    rgb(cr,.63,.74,.78);
    unsigned rate=shown_rate(a);
    double trigger_us;
    waveform_view view=plot_view(a,&trigger_us);
    trigger_us=cursor_reference(a,view,trigger_us);
    double div_unit=view.span_us>=1000000?1000000.0:1000.0;
    double span_ms = view.span_us/div_unit;
    double start_ms = (view.start_us-trigger_us)/div_unit;
    for (int i=0;i<=5;i++) {
        double xx=x+w*i/5.0;
        g_snprintf(b,sizeof b,"%.3f",start_ms+span_ms*i/5.0);
        plot_text(cr,xx-(i==5?37:0),height-11,b);
    }
    plot_text(cr,8,height-11,div_unit==1000000.0?"s rel T":"ms rel T");
    double div_us = view.span_us/10.0;
    if (div_us >= 1000000) g_snprintf(b,sizeof b,"%g s/div",div_us/1000000.0);
    else if (div_us >= 1000) g_snprintf(b,sizeof b,"%g ms/div",div_us/1000.0);
    else g_snprintf(b,sizeof b,"%g us/div",div_us);
    plot_text(cr,right-125,20,b);
    gboolean dim=a->drag_line>=5 || a->position_pending || a->threshold_pending ||
        (a->visible.sequence && ((!a->thread && time_per_div(a)!=a->visible_div) ||
                                 (a->thread && rate!=sample_rate(a))));
    double tx=cursor_x(geom,(trigger_us-view.start_us)/view.span_us);
    const double dash[]={3.0,4.0};
    rgb(cr,.88,.56,.33);
    cairo_set_line_width(cr,1);
    cairo_set_dash(cr,dash,2,0);
    line(cr,tx,top,tx,geom.end);
    cairo_set_dash(cr,NULL,0,0);
    plot_text(cr,CLAMP(tx+3,x+2,right-85),top+12,(a->position_pending || (a->visible.sequence && (gint)a->visible.position!=g_atomic_int_get(&a->requested_position)))?"T pending":
              a->visible.sequence && a->visible.forced?"T nominal":
              (trigger_us<view.start_us || trigger_us>view.start_us+view.span_us)?"T offscreen":"T");
    const char *clip_text = gtk_label_get_text(GTK_LABEL(a->clip));
    if (clip_text && *clip_text) {
        rgb(cr,1.0,.42,.35);
        cairo_set_font_size(cr,12);
        plot_text(cr,x+190,20,"ADC CLIP");
        cairo_set_font_size(cr,11);
    }
    if (a->visible.sequence && !a->draw_frame_reported) {
        g_printerr("Display: drawing first waveform (%d x %d)\n",width,height);
        a->draw_frame_reported = TRUE;
    }
    /* All coordinates derive from actual acquired samples. No demo traces. */
    cairo_save(cr);
    cairo_rectangle(cr,x,top,w,h);
    cairo_clip(cr);
    rgb(cr,dim?.50:1.0,dim?.40:.80,dim?.14:.27);
    cairo_set_line_width(cr,1.5);
    for (unsigned j=0;a->visible.sequence && show_a && j<MSO19_SAMPLES;j++) {
        double xx=x+w*waveform_x_fraction(j,rate,view);
        double volts=waveform_voltage(a->visible.samples[j].analog_raw,
                                      a->visible_vbit,record_probe(a));
        double yy=top+h*waveform_y_fraction(volts,zero_center,vdiv);
        if (j==0) cairo_move_to(cr,xx,yy);
        else cairo_line_to(cr,xx,yy);
    }
    cairo_stroke(cr);
    cairo_restore(cr);
    cairo_save(cr);
    cairo_rectangle(cr,x,digital_top,w,lane*8);
    cairo_clip(cr);
    rgb(cr,dim?.15:.30,dim?.45:.90,dim?.34:.68);
    cairo_set_line_width(cr,1.4);
    for (unsigned bit=0;a->visible.sequence && show_d && bit<8;bit++) {
        double y=digital_top+bit*lane;
        double low=y+lane*.76, high=y+lane*.24;
        int prev=(a->visible.samples[0].digital>>bit)&1u;
        cairo_move_to(cr,x+w*waveform_x_fraction(0,rate,view),prev?high:low);
        for (unsigned j=1;j<MSO19_SAMPLES;j++) {
            double xx=x+w*waveform_x_fraction(j,rate,view);
            int current=(a->visible.samples[j].digital>>bit)&1u;
            cairo_line_to(cr,xx,prev?high:low);
            if (current!=prev) cairo_line_to(cr,xx,current?high:low);
            prev=current;
        }
        cairo_stroke(cr);
    }
    cairo_restore(cr);
    if (!a->visible.sequence) {
        rgb(cr,.72,.81,.84);
        plot_text(cr,x+15,show_a?center:top+25,"Waiting for acquisition");
    }
    for (int i=0;i<2;i++) {
        double xx=cursor_x(geom,a->cursor[i]), yy=cursor_y(geom,a->voltage_cursor[i]);
        rgb(cr,i?.55:.95,i?.70:.55,i?1.0:.85);
        line(cr,xx,top,xx,geom.end);
        plot_text(cr,MIN(xx+3,right-9),top+24+14*i,i?"B":"A");
        if (show_a) {
            line(cr,x,yy,right,yy);
            plot_text(cr,x+3,CLAMP(yy-3,top+12,bottom-4),i?"B":"A");
        }
    }
    if(show_a) {
        double trig_v=gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->trigger));
        double raw_y=waveform_y_fraction(trig_v,zero_center,vdiv);
        double trig_y=cursor_y(geom,raw_y);
        const double threshold_dash[]={6,3};
        /* Always visible, even when the active hardware trigger is digital.
         * Draw last and use a contrasting grip for overlapping A/B lines. */
        rgb(cr,1.0,.42,.24);
        cairo_set_line_width(cr,1.8);
        cairo_set_dash(cr,threshold_dash,2,0);
        line(cr,x,trig_y,right,trig_y);
        cairo_set_dash(cr,NULL,0,0);
        cairo_rectangle(cr,right-13,CLAMP(trig_y-4,top+1,bottom-9),12,8);
        cairo_fill(cr);
        g_snprintf(b,sizeof b,"T %+.3f V%s%s",trig_v,
                   analog_frame(a)?"":" (inactive)",raw_y<0?" ↑":raw_y>1?" ↓":"");
        plot_text(cr,MAX(x+16,right-178),CLAMP(trig_y-5,top+12,bottom-4),b);
    }
    if(!waveform_view_has_data(view) && view.span_us>view.record_us) {
        rgb(cr,.73,.77,.81);
        g_snprintf(b,sizeof b,"%.2f s captured / %.2f s shown",view.record_us/1e6,view.span_us/1e6);
        plot_text(cr,x+4,top+12,b);
    }
}

static void save_clicked(GtkButton *button, gpointer data)
{
    (void)button;
    App *a = data;
    if (!a->visible.sequence) return;
    unsigned probe = record_probe(a);
    GString *csv = g_string_new("index,time_us_nominal,analog_raw,volts,digital_hex,D0,D1,D2,D3,D4,D5,D6,D7\n");
    for (size_t i=0;i<MSO19_SAMPLES;i++) {
        unsigned d=a->visible.samples[i].digital;
        char volt[64];
        g_ascii_formatd(volt,sizeof volt,"%.7f",
                        waveform_voltage(a->visible.samples[i].analog_raw,a->visible_vbit,probe));
        char time_us[32];
        g_ascii_formatd(time_us,sizeof time_us,"%.3f",waveform_time_us(i,a->visible_rate));
        g_string_append_printf(csv,"%zu,%s,%u,%s,0x%02X",i,time_us,
                               (unsigned)a->visible.samples[i].analog_raw,volt,d);
        for (unsigned bit=0;bit<8;bit++) g_string_append_printf(csv,",%u",(d>>bit)&1u);
        g_string_append_c(csv,'\n');
    }
    char *name = g_strdup_printf("mso19-capture-%" G_GINT64_FORMAT ".csv",g_get_real_time());
    GError *error = NULL;
    char msg[256];
    if (g_file_set_contents(name,csv->str,(gssize)csv->len,&error))
        g_snprintf(msg,sizeof msg,"Saved %s",name);
    else {
        g_snprintf(msg,sizeof msg,"Save failed: %s",error?error->message:"unknown error");
        g_clear_error(&error);
    }
    /* Separate feedback from the rolling acquisition status. */
    gtk_widget_set_tooltip_text(a->save,msg);
    gtk_label_set_text(GTK_LABEL(a->save_feedback),msg);
    g_print("%s\n",msg);
    g_free(name);
    g_string_free(csv,TRUE);
}

static GtkWidget *small_label(const char *text)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_widget_add_css_class(l,"dim-label");
    return l;
}

static gboolean close_requested(GtkWindow *window, gpointer data)
{
    (void)window;
    App *a=data;
    gtk_spin_button_update(GTK_SPIN_BUTTON(a->trigger));
    gtk_spin_button_update(GTK_SPIN_BUTTON(a->vertical));
    if (a->settings_timer) {g_source_remove(a->settings_timer); a->settings_timer=0;}
    save_settings_now(a);
    g_atomic_int_set(&a->stop_requested,1);
    if (a->tick) {g_source_remove(a->tick); a->tick=0;}
    if (a->arrow_timer) {g_source_remove(a->arrow_timer);a->arrow_timer=0;}
    if (a->thread) {g_thread_join(a->thread); a->thread=NULL;}
    a->window=NULL;
    return FALSE;
}

static void activate(GtkApplication *application, gpointer data)
{
    App *a=data;
    if (a->window) {gtk_window_present(GTK_WINDOW(a->window)); return;}
    a->application=application;
    a->window=gtk_application_window_new(application);
    gtk_window_set_title(GTK_WINDOW(a->window),"MSO-19 " MSO19_VERSION " — Mixed Signal Instrument");
    GtkSettings *theme=gtk_settings_get_default();
    if(theme) g_object_set(theme,"gtk-application-prefer-dark-theme",TRUE,NULL);
    a->restoring=TRUE;
    scope_settings_defaults(&a->settings);
    char *dir=g_build_filename(g_get_user_config_dir(),"mso19",NULL);
    g_free(a->settings_path);
    a->settings_path=g_build_filename(dir,"settings.conf",NULL);
    if (g_mkdir_with_parents(dir,0700)<0)
        g_printerr("Settings directory: %s\n",g_strerror(errno));
    g_free(dir);
    if (scope_settings_load(a->settings_path,&a->settings)==0)
        g_printerr("Settings restored: %s\n",a->settings_path);
    else if (errno!=ENOENT)
        g_printerr("Settings load: %s; using defaults\n",g_strerror(errno));
    gtk_window_set_default_size(GTK_WINDOW(a->window),a->settings.width,a->settings.height);
    if (a->settings.maximized) gtk_window_maximize(GTK_WINDOW(a->window));
    g_signal_connect(a->window,"close-request",G_CALLBACK(close_requested),a);
    GtkWidget *outer=gtk_box_new(GTK_ORIENTATION_VERTICAL,10);
    gtk_widget_set_margin_top(outer,12);
    gtk_widget_set_margin_bottom(outer,12);
    gtk_widget_set_margin_start(outer,14);
    gtk_widget_set_margin_end(outer,14);
    gtk_window_set_child(GTK_WINDOW(a->window),outer);
    GtkWidget *toolbar=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
    gtk_box_append(GTK_BOX(outer),toolbar);
    const char *initial[]={"No MSO-19 found",NULL};
    a->device=gtk_drop_down_new_from_strings(initial);
    gtk_widget_set_hexpand(a->device,TRUE);
    gtk_box_append(GTK_BOX(toolbar),a->device);
    a->scan=gtk_button_new_with_label("Scan");
    a->run=gtk_button_new_with_label("Run");
    a->stop=gtk_button_new_with_label("Stop");
    a->save=gtk_button_new_with_label("Save CSV");
    gtk_widget_add_css_class(a->run,"suggested-action");
    gtk_box_append(GTK_BOX(toolbar),a->scan);
    gtk_box_append(GTK_BOX(toolbar),a->run);
    gtk_box_append(GTK_BOX(toolbar),a->stop);
    gtk_box_append(GTK_BOX(toolbar),a->save);
    gtk_widget_set_visible(a->save,FALSE); /* No file functions in this version. */
    gtk_widget_set_sensitive(a->stop,FALSE);
    gtk_widget_set_sensitive(a->save,FALSE);

    GtkWidget *advanced=gtk_expander_new("Probe / offset / digital");
    GtkWidget *body=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
    GtkWidget *left=gtk_box_new(GTK_ORIENTATION_VERTICAL,10);
    GtkWidget *view_area=gtk_box_new(GTK_ORIENTATION_VERTICAL,6);
    GtkWidget *scroller=gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(scroller),TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller),left);
    /* Sliders inside want to expand; keep the column narrow anyway. */
    gtk_widget_set_hexpand(scroller,FALSE);
    gtk_widget_set_size_request(left,190,-1);
    gtk_box_append(GTK_BOX(body),scroller);
    gtk_box_append(GTK_BOX(body),view_area);
    gtk_widget_set_hexpand(view_area,TRUE);
    gtk_widget_set_vexpand(body,TRUE);
    GtkWidget *advanced_box=gtk_box_new(GTK_ORIENTATION_VERTICAL,6);
    gtk_box_append(GTK_BOX(left),advanced);
    gtk_expander_set_child(GTK_EXPANDER(advanced),advanced_box);
    GtkWidget *controls=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);
    gtk_box_append(GTK_BOX(advanced_box),controls);
    const char *probes[]={"1×","10×",NULL};
    const char *scales[]={"5 mV","10 mV","20 mV","50 mV","100 mV","200 mV","500 mV",
                          "1 V","2 V","5 V","10 V","20 V",NULL};
    a->probe=gtk_drop_down_new_from_strings(probes);
    a->scale=gtk_drop_down_new_from_strings(scales);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->probe),(guint)a->settings.probe);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->scale),(guint)a->settings.scale);
    gtk_box_append(GTK_BOX(controls),small_label("Probe"));
    gtk_box_append(GTK_BOX(controls),a->probe);
    gtk_box_append(GTK_BOX(controls),small_label("V/div"));
    gtk_box_append(GTK_BOX(controls),a->scale);
    gtk_box_append(GTK_BOX(controls),small_label("View center (V)"));
    a->vertical=gtk_spin_button_new_with_range(-2.2,2.2,0.01);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(a->vertical),2);
    gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(a->vertical),TRUE);
    gtk_widget_set_tooltip_text(a->vertical,"Display position only; does not change the hardware ADC range");
    gtk_box_append(GTK_BOX(controls),a->vertical);
    GtkWidget *zero=gtk_button_new_with_label("Zero");
    gtk_box_append(GTK_BOX(controls),zero);
    a->range_hint=small_label("");
    gtk_widget_set_hexpand(a->range_hint,TRUE);
    gtk_label_set_xalign(GTK_LABEL(a->range_hint),1);
    gtk_label_set_ellipsize(GTK_LABEL(a->range_hint),PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(controls),a->range_hint);

    GtkWidget *trigger_row=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);
    gtk_box_append(GTK_BOX(left),trigger_row);
    gtk_box_append(GTK_BOX(trigger_row),small_label("Trigger level (V)"));
    a->trigger=gtk_spin_button_new_with_range(-2.19,2.19,0.01);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(a->trigger),2);
    gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(a->trigger),TRUE);
    gtk_box_append(GTK_BOX(trigger_row),a->trigger);
    const char *edges[]={"Rising edge","Falling edge",NULL};
    a->edge=gtk_drop_down_new_from_strings(edges);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->edge),(guint)a->settings.edge);
    gtk_box_append(GTK_BOX(trigger_row),a->edge);
    a->stabilize=gtk_check_button_new_with_label("Stabilize");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(a->stabilize),a->settings.stabilize);
    gtk_widget_set_tooltip_text(a->stabilize,"Verify and align both traces to the selected edge; Auto uses extra record margin to prevent flashing ends");
    gtk_box_append(GTK_BOX(trigger_row),a->stabilize);
    const char *modes[]={"Auto","Normal","Single",NULL};
    a->mode=gtk_drop_down_new_from_strings(modes);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->mode),(guint)a->settings.trigger_mode);
    gtk_widget_set_tooltip_text(a->mode,"Trigger mode. Normal and Single hide auto-forced captures");
    gtk_box_append(GTK_BOX(trigger_row),a->mode);
    g_signal_connect(a->mode,"notify::selected",G_CALLBACK(mode_changed),a);
    const char *positions[]={"Pre 20%","Pre 50%","Pre 80%","Custom T",NULL};
    a->position_before=gtk_drop_down_new_from_strings(positions);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->position_before),(guint)a->settings.trigger_pre);
    static const unsigned saved_positions[]={205,503,819};
    unsigned saved=a->settings.trigger_sample;
    if (saved<3 || saved>1020) saved=saved_positions[a->settings.trigger_pre<3?a->settings.trigger_pre:1];
    g_atomic_int_set(&a->requested_position,(gint)saved);
    guint pi=saved==205?0:saved==503?1:saved==819?2:3;
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->position_before),pi);
    gtk_widget_set_tooltip_text(a->position_before,"Record kept before trigger; applied between captures");
    gtk_box_append(GTK_BOX(trigger_row),a->position_before);
    GtkWidget *digital_row=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);
    gtk_box_append(GTK_BOX(advanced_box),digital_row);
    GtkWidget *trigger_source_label=small_label("Trigger source");
    const char *sources[]={"Analog edge","Digital pattern",NULL};
    a->trigger_source=gtk_drop_down_new_from_strings(sources);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->trigger_source),(guint)a->settings.trigger_source);

    gtk_box_append(GTK_BOX(digital_row),small_label("D7..D0"));
    a->digital_pattern=gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(a->digital_pattern),a->settings.digital_pattern);
    gtk_entry_set_max_length(GTK_ENTRY(a->digital_pattern),8);
    gtk_widget_set_tooltip_text(a->digital_pattern,"8 bits, D7 left to D0 right; 0 low, 1 high, X don't care. Set before Run.");
    gtk_box_append(GTK_BOX(digital_row),a->digital_pattern);
    gtk_box_append(GTK_BOX(digital_row),small_label("Stop/Run to apply"));
    a->rate_hint=small_label("");
    gtk_widget_set_hexpand(a->rate_hint,TRUE);
    gtk_label_set_xalign(GTK_LABEL(a->rate_hint),1);
    gtk_label_set_ellipsize(GTK_LABEL(a->rate_hint),PANGO_ELLIPSIZE_END);
    gtk_label_set_width_chars(GTK_LABEL(a->rate_hint),18);
    gtk_box_append(GTK_BOX(trigger_row),a->rate_hint);

    GtkWidget *timing=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);
    gtk_box_append(GTK_BOX(left),timing);
    const char *times[]={"Full record","10 µs/div","20 µs/div","50 µs/div","100 µs/div","200 µs/div",
                        "500 µs/div","1 ms/div","2 ms/div","5 ms/div","10 ms/div",
                        "20 ms/div","50 ms/div","100 ms/div","200 ms/div","500 ms/div","1 s/div","2 s/div (partial)",NULL};
    a->timebase=gtk_drop_down_new_from_strings(times);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->timebase),(guint)a->settings.timebase);
    gtk_box_append(GTK_BOX(timing),trigger_source_label);
    gtk_box_append(GTK_BOX(timing),a->trigger_source);
    gtk_box_append(GTK_BOX(timing),small_label("Time"));
    gtk_box_append(GTK_BOX(timing),a->timebase);
    const char *rates[]={"Auto","10 kS/s (est.)","25 kS/s (est.)","50 kS/s (est.)","100 kS/s (approx.)",
                        "250 kS/s (approx.)","500 kS/s","1 MS/s (approx.)",
                        "5 kS/s (est.)","2.5 kS/s (est.)","1 kS/s (est.)","500 S/s (est.)","250 S/s (est.)","100 S/s (est.)",NULL};
    a->rate=gtk_drop_down_new_from_strings(rates);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->rate),(guint)a->settings.rate);
    gtk_box_append(GTK_BOX(timing),small_label("Sample rate"));
    gtk_box_append(GTK_BOX(timing),a->rate);
    gtk_box_append(GTK_BOX(timing),small_label("Position"));
    a->position=gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL,0,100,1);
    gtk_range_set_value(GTK_RANGE(a->position),a->settings.position);
    gtk_scale_set_draw_value(GTK_SCALE(a->position),FALSE);
    gtk_widget_set_hexpand(a->position,TRUE);
    gtk_widget_set_size_request(a->position,100,-1);
    gtk_widget_set_tooltip_text(a->position,"Scroll through the acquired record; Stabilize reserves pre/post-trigger margin");
    gtk_box_append(GTK_BOX(timing),a->position);

    GtkWidget *readout_scroll=gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(readout_scroll),GTK_POLICY_AUTOMATIC,GTK_POLICY_NEVER);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(readout_scroll),FALSE);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(readout_scroll),TRUE);
    gtk_widget_set_hexpand(readout_scroll,TRUE);
    gtk_widget_set_vexpand(readout_scroll,FALSE);
    gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(readout_scroll),TRUE);
    GtkWidget *readout_box=gtk_box_new(GTK_ORIENTATION_VERTICAL,2);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(readout_scroll),readout_box);
    gtk_widget_set_tooltip_text(readout_scroll,"Scroll horizontally to see all measurements.");
    gtk_box_append(GTK_BOX(view_area),readout_scroll);
    GtkWidget *measurement_row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
    gtk_box_append(GTK_BOX(readout_box),measurement_row);
    a->metrics=gtk_label_new("No acquisition yet");
    gtk_label_set_xalign(GTK_LABEL(a->metrics),0);
    gtk_label_set_selectable(GTK_LABEL(a->metrics),TRUE);
    PangoAttrList *fixed_font=pango_attr_list_new();
    pango_attr_list_insert(fixed_font,pango_attr_family_new("monospace"));
    gtk_label_set_attributes(GTK_LABEL(a->metrics),fixed_font);
    gtk_widget_add_css_class(a->metrics,"monospace");
    gtk_label_set_ellipsize(GTK_LABEL(a->metrics),PANGO_ELLIPSIZE_NONE);
    gtk_widget_set_hexpand(a->metrics,TRUE);
    gtk_box_append(GTK_BOX(measurement_row),a->metrics);
    a->clip=gtk_label_new("");
    gtk_widget_add_css_class(a->clip,"error");
    gtk_box_append(GTK_BOX(measurement_row),a->clip);
    gtk_widget_set_visible(a->clip,FALSE); /* clip warning is already drawn in the plot */
    gtk_label_set_wrap(GTK_LABEL(a->metrics),FALSE);
    GtkWidget *hints[]={a->range_hint,a->rate_hint};
    for (int i=0;i<2;i++) {
        gtk_label_set_wrap(GTK_LABEL(hints[i]),TRUE);
        gtk_label_set_max_width_chars(GTK_LABEL(hints[i]),22);
    }
    a->plot=gtk_drawing_area_new();
    gtk_widget_set_hexpand(a->plot,TRUE);
    gtk_widget_set_vexpand(a->plot,TRUE);
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(a->plot),600);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(a->plot),350);
    gtk_widget_set_size_request(a->plot,500,320);
    gtk_widget_set_hexpand(a->plot,TRUE);
    gtk_widget_set_vexpand(a->plot,TRUE);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(a->plot),draw_plot,a,NULL);
    a->cursor[0]=a->settings.cursor_ax/10000.0;
    a->cursor[1]=a->settings.cursor_bx/10000.0;
    a->voltage_cursor[0]=a->settings.cursor_ay/10000.0;
    a->voltage_cursor[1]=a->settings.cursor_by/10000.0;
    GtkGesture *drag=gtk_gesture_drag_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(drag),1);
    g_signal_connect(drag,"drag-begin",G_CALLBACK(drag_begin),a);
    g_signal_connect(drag,"drag-update",G_CALLBACK(drag_update),a);
    g_signal_connect(drag,"drag-end",G_CALLBACK(drag_end),a);
    g_signal_connect(drag,"cancel",G_CALLBACK(drag_cancel),a);
    gtk_widget_add_controller(a->plot,GTK_EVENT_CONTROLLER(drag));
    GtkEventController *motion=gtk_event_controller_motion_new();
    g_signal_connect(motion,"motion",G_CALLBACK(cursor_motion),a);
    gtk_widget_add_controller(a->plot,motion);
    a->cursor_readout=gtk_label_new(" "); /* Reserve one full text line before the first update. */
    gtk_label_set_xalign(GTK_LABEL(a->cursor_readout),0);
    gtk_label_set_attributes(GTK_LABEL(a->cursor_readout),fixed_font);
    pango_attr_list_unref(fixed_font);
    gtk_widget_add_css_class(a->cursor_readout,"monospace");
    gtk_label_set_ellipsize(GTK_LABEL(a->cursor_readout),PANGO_ELLIPSIZE_NONE);
    gtk_label_set_wrap(GTK_LABEL(a->cursor_readout),FALSE);
    gtk_label_set_selectable(GTK_LABEL(a->cursor_readout),TRUE);
    gtk_widget_set_tooltip_text(a->cursor_readout,"Times relative to T, horizontal cursor voltages, and A minus B");
    gtk_box_append(GTK_BOX(readout_box),a->cursor_readout);
    gtk_box_append(GTK_BOX(view_area),a->plot);
    a->status=gtk_label_new("Scanning...");
    gtk_label_set_xalign(GTK_LABEL(a->status),0);
    gtk_label_set_ellipsize(GTK_LABEL(a->status),PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(view_area),a->status);
    a->save_feedback=gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(a->save_feedback),0);
    gtk_label_set_ellipsize(GTK_LABEL(a->save_feedback),PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(view_area),a->save_feedback);
    gtk_box_append(GTK_BOX(outer),body);
    /* No vertical scrolling in the readout viewport. Measure both full
     * text rows, then reserve a small blank strip for the overlay thumb.
     * An explicit minimum prevents the plot from squeezing out row two
     * at the smallest window size. The strip remains inside the viewport,
     * so even the expanded hover scrollbar does not cover the text. */
    int readout_min=0, readout_natural=0;
    gtk_widget_measure(readout_box,GTK_ORIENTATION_VERTICAL,-1,
                       &readout_min,&readout_natural,NULL,NULL);
    const int scrollbar_gutter=14;
    gtk_widget_set_margin_bottom(readout_box,scrollbar_gutter);
    int readout_height=MAX(readout_min,readout_natural)+scrollbar_gutter;
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(readout_scroll),readout_height);
    gtk_widget_set_size_request(readout_scroll,-1,readout_height);
    const char *couplings[]={"DC","AC",NULL};
    a->coupling=gtk_drop_down_new_from_strings(couplings);
    gtk_box_prepend(GTK_BOX(left),a->coupling);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->coupling),a->settings.coupling);
    g_atomic_int_set(&a->requested_ac,a->settings.coupling);
    a->dc_trigger=(a->settings.coupling?a->settings.dc_trigger_cv:a->settings.trigger_cv)/100.0;
    a->view_mode=a->settings.view_mode;
    g_signal_connect(a->coupling,"notify::selected",G_CALLBACK(coupling_changed),a);
    const char *names[]={"MSO","Scope","Digital"};
    GtkWidget *first=NULL;
    for (int i=0;i<3;i++) {
        GtkWidget *b=gtk_toggle_button_new_with_label(names[i]);
        g_object_set_data(G_OBJECT(b),"view",GINT_TO_POINTER(i));
        if (first) gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(b),GTK_TOGGLE_BUTTON(first));
        else first=b;
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(b),i==a->view_mode);
        g_signal_connect(b,"toggled",G_CALLBACK(view_toggled),a);
        gtk_box_append(GTK_BOX(toolbar),b);
    }
    GtkEventController *keys=gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(keys,GTK_PHASE_CAPTURE);
    g_signal_connect(keys,"key-pressed",G_CALLBACK(key_pressed),a);
    gtk_widget_add_controller(a->window,keys);
    g_signal_connect(a->scan,"clicked",G_CALLBACK(rescan),a);
    g_signal_connect(a->run,"clicked",G_CALLBACK(run_clicked),a);
    g_signal_connect(a->stop,"clicked",G_CALLBACK(stop_clicked),a);
    g_signal_connect(a->save,"clicked",G_CALLBACK(save_clicked),a);
    g_signal_connect(a->device,"notify::selected",G_CALLBACK(device_or_probe_changed),a);
    g_signal_connect(a->probe,"notify::selected",G_CALLBACK(device_or_probe_changed),a);
    g_signal_connect(a->scale,"notify::selected",G_CALLBACK(display_changed),a);
    g_signal_connect(a->rate,"notify::selected",G_CALLBACK(display_changed),a);
    g_signal_connect(a->timebase,"notify::selected",G_CALLBACK(timebase_selected),a);
    g_signal_connect(a->timebase,"notify::selected",G_CALLBACK(display_changed),a);
    g_signal_connect(a->position,"value-changed",G_CALLBACK(position_changed),a);
    g_signal_connect(a->trigger,"value-changed",G_CALLBACK(trigger_changed),a);
    g_signal_connect(a->edge,"notify::selected",G_CALLBACK(edge_changed),a);
    g_signal_connect(a->stabilize,"toggled",G_CALLBACK(stabilize_changed),a);
    g_signal_connect(a->trigger_source,"notify::selected",G_CALLBACK(settings_selection_changed),a);
    g_signal_connect(a->position_before,"notify::selected",G_CALLBACK(preset_changed),a);
    g_signal_connect(a->digital_pattern,"changed",G_CALLBACK(settings_text_changed),a);
    g_signal_connect(a->vertical,"value-changed",G_CALLBACK(vertical_changed),a);
    g_signal_connect(zero,"clicked",G_CALLBACK(vertical_reset),a);
    /* Group the left panel like the original: run, horizontal, trigger, vertical. */
    {
        g_object_ref(zero);
        GtkWidget *panel=gtk_box_new(GTK_ORIENTATION_VERTICAL,8);
        GtkWidget *go=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
        gtk_box_set_homogeneous(GTK_BOX(go),TRUE);
        GtkWidget *buttons[]={a->run,a->stop};
        for (int i=0;i<2;i++) {
            g_object_ref(buttons[i]);
            gtk_box_remove(GTK_BOX(toolbar),buttons[i]);
            gtk_box_append(GTK_BOX(go),buttons[i]);
            g_object_unref(buttons[i]);
        }
        gtk_box_append(GTK_BOX(panel),go);
        GtkWidget *arrows=gtk_box_new(GTK_ORIENTATION_VERTICAL,2);
        GtkWidget *arrow_row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,2);
        gtk_box_append(GTK_BOX(arrows),arrow_row);
        const char *cursors[]={"A","B",NULL};
        a->cursor_pick=gtk_drop_down_new_from_strings(cursors);
        gtk_drop_down_set_selected(GTK_DROP_DOWN(a->cursor_pick),a->settings.cursor_pick);
        g_signal_connect(a->cursor_pick,"notify::selected",G_CALLBACK(settings_selection_changed),a);
        gtk_widget_set_tooltip_text(a->cursor_pick,"Cursor for fine movement and overlap selection");
        gtk_box_append(GTK_BOX(arrow_row),a->cursor_pick);
        const char *labels[]={"←","→","↑","↓"};
        const int dx[]={-1,1,0,0},dy[]={0,0,-1,1};
        for (int i=0;i<4;i++) {
            GtkWidget *b=gtk_button_new_with_label(labels[i]);
            g_object_set_data(G_OBJECT(b),"dx",GINT_TO_POINTER(dx[i]));
            g_object_set_data(G_OBJECT(b),"dy",GINT_TO_POINTER(dy[i]));
            g_signal_connect(b,"clicked",G_CALLBACK(arrow_clicked),a);
            GtkGesture *c=gtk_gesture_click_new();
            gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(c),GTK_PHASE_CAPTURE);
            g_signal_connect(c,"pressed",G_CALLBACK(arrow_pressed),a);
            g_signal_connect(c,"released",G_CALLBACK(arrow_released),a);
            g_signal_connect(c,"cancel",G_CALLBACK(arrow_cancel),a);
            gtk_widget_add_controller(b,GTK_EVENT_CONTROLLER(c));
            if(i==2) {arrow_row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,2);gtk_box_append(GTK_BOX(arrows),arrow_row);}
            gtk_widget_set_hexpand(b,TRUE);
            gtk_box_append(GTK_BOX(arrow_row),b);
        }
        gtk_box_append(GTK_BOX(panel),arrows);
        struct { const char *title, *caption; GtkWidget *w; } items[]={
            {NULL,NULL,a->mode},
            {"Horizontal","Time/div",a->timebase},
            {NULL,"Sample rate",a->rate},
            {NULL,NULL,a->rate_hint},
            {NULL,"Position",a->position},
            {"Trigger",NULL,a->trigger_source},
            {NULL,NULL,a->edge},
            {NULL,"Level (V)",a->trigger},
            {NULL,NULL,a->position_before},
            {NULL,NULL,a->stabilize},
            {NULL,"Digital D7..D0",a->digital_pattern},
            {"Vertical","V/div",a->scale},
            {NULL,"View center (V)",a->vertical},
            {NULL,NULL,zero},
            {NULL,"Probe",a->probe},
            {NULL,NULL,a->coupling},
            {NULL,NULL,a->range_hint},
        };
        GtkWidget *group=NULL;
        for (guint i=0;i<G_N_ELEMENTS(items);i++) {
            if (items[i].title) {
                GtkWidget *frame=gtk_frame_new(items[i].title);
                group=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);
                gtk_frame_set_child(GTK_FRAME(frame),group);
                gtk_box_append(GTK_BOX(panel),frame);
            }
            GtkWidget *w=items[i].w, *old=gtk_widget_get_parent(w);
            g_object_ref(w);
            gtk_box_remove(GTK_BOX(old),w);
            if (items[i].caption)
                gtk_box_append(GTK_BOX(group?group:panel),small_label(items[i].caption));
            gtk_box_append(GTK_BOX(group?group:panel),w);
            g_object_unref(w);
        }
        g_object_unref(zero);
        GtkWidget *child;
        while ((child=gtk_widget_get_first_child(left))) gtk_box_remove(GTK_BOX(left),child);
        gtk_box_append(GTK_BOX(left),panel);
        /* Probe and coupling share a row, as in the original. */
        GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
        gtk_box_set_homogeneous(GTK_BOX(row),TRUE);
        GtkWidget *vert=gtk_widget_get_parent(a->probe);
        gtk_box_insert_child_after(GTK_BOX(vert),row,a->probe);
        GtkWidget *pair[]={a->probe,a->coupling};
        for (int i=0;i<2;i++) {
            g_object_ref(pair[i]);
            gtk_box_remove(GTK_BOX(vert),pair[i]);
            gtk_box_append(GTK_BOX(row),pair[i]);
            g_object_unref(pair[i]);
        }
        gtk_widget_set_visible(a->rate_hint,FALSE); /* The plot already shows it. */
    }
    rescan(NULL,a);
    /* Apply physical voltage values only after probe and instrument calibration
     * establish the legal spin-button ranges. */
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->trigger),a->settings.trigger_cv/100.0);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->vertical),a->settings.center_cv/100.0);
    refresh_voltage_controls(a);
    refresh_time_controls(a);
    g_atomic_int_set(&a->requested_mode,a->settings.trigger_mode);
    a->restoring=FALSE;
    a->tick=g_timeout_add(33,update_ui,a);
    gtk_window_present(GTK_WINDOW(a->window));
}

int main(int argc, char **argv)
{
    App a={0};
    g_printerr("MSO-19 %s, GTK %u.%u.%u\n",MSO19_VERSION,
               gtk_get_major_version(),gtk_get_minor_version(),gtk_get_micro_version());
    g_mutex_init(&a.mutex);
    GtkApplication *app=gtk_application_new("org.mso19.Scope",G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app,"activate",G_CALLBACK(activate),&a);
    int rc=g_application_run(G_APPLICATION(app),argc,argv);
    if (a.tick) g_source_remove(a.tick);
    if (a.thread) {g_atomic_int_set(&a.stop_requested,1);g_thread_join(a.thread);}
    if (a.settings_timer) g_source_remove(a.settings_timer);
    if (a.arrow_timer) g_source_remove(a.arrow_timer);
    g_free(a.settings_path);
    g_object_unref(app);
    g_mutex_clear(&a.mutex);
    return rc;
}
