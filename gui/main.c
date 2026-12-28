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
#include "setup.h"
#include "autosetup.h"
#include "spi_window.h"
#include "i2c_window.h"

#define MAX_DEVICES 16u
#define DIGITAL_SOURCE 0x10000u

typedef struct {
    mso19_sample samples[MSO19_SAMPLES];
    guint64 sequence;
    unsigned sample_rate, trigger_word, digital_config, survey_token;
    gint mode;
    double fps;
    gboolean forced, digital;
    gint ac;
    double position;
    waveform_edge matching_edge, opposite_edge;
} Frame;

typedef struct {
    GtkApplication *application;
    GtkWindow *setup_window, *spi_window, *i2c_window;
    GtkWidget *window, *device, *probe, *scale, *run, *stop, *scan, *save;
    GtkPaned *body_split;
    GtkWidget *coupling, *cursor_readout, *cursor_pick;
    GtkWidget *autosetup, *zero, *view_buttons[3];
    GtkWidget *time_slider, *scale_slider, *trigger_slider;
    /* Main-thread search state; override fields (below) are mutex-protected. */
    gboolean auto_search, auto_verify, auto_started_stopped;
    size_t auto_index;
    unsigned auto_counter, auto_probe;
    gint64 auto_deadline, auto_stage_deadline, auto_notice_until;
    autosetup_view auto_view;
    autosetup_plan auto_plan;
    char auto_notice[320];
    unsigned survey_token, survey_rate, survey_trigger, survey_digital;
    gint requested_ac;
    double dc_trigger;
    int view_mode; /* 0 MSO, 1 analog, 2 digital */
    GtkWidget *status, *metrics, *plot, *save_feedback, *trigger, *edge, *trigger_source, *digital_pattern, *rate, *timebase, *position, *rate_hint, *vertical, *clip, *range_hint, *stabilize, *mode, *position_before;
    unsigned trigger_position;
    gint requested_position;
    gint requested_digital; /* bit 16: digital source; bits 0..7 pattern, 8..15 ignore */
    gboolean pattern_invalid;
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
    gboolean restoring, scanning, adjusting_horizontal;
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
    guint i = gtk_drop_down_get_selected(GTK_DROP_DOWN(a->timebase));
    return i < AUTOSETUP_TIMEBASE_COUNT ? autosetup_timebase_us[i] : 200;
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
    gboolean frozen=a->visible.sequence && (a->drag_line==5 || a->drag_line==6);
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
    if (a->view_mode!=1) {
        for(int i=0;i<8;i++) {
            char def[4]; g_snprintf(def,sizeof def,"D%d",i);
            if(strcmp(a->settings.channel_name[i],def))
                g.x=MAX(g.x,32.0+7.0*strlen(a->settings.channel_name[i]));
        }
    }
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
    gboolean stable=a->visible.sequence && a->drag_line>=5 ? a->visible_stabilize:stabilize_enabled(a);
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
    if(a->auto_search) pan_enabled=FALSE;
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
    guint i = gtk_drop_down_get_selected(GTK_DROP_DOWN(a->scale));
    return autosetup_scale_v[i < AUTOSETUP_SCALE_COUNT ? i : 6];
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
    if (a->body_split && gtk_widget_get_width(GTK_WIDGET(a->body_split))>0) {
        int split=gtk_paned_get_position(a->body_split);
        if (split>=190 && split<=10000) s->control_width=split;
    }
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

/* Native GtkPaned notifications cover mouse and keyboard moves. The normal
 * debounced preferences write keeps dragging independent of acquisition. */
static void control_width_changed(GObject *object,GParamSpec *pspec,gpointer data)
{
    (void)pspec;
    if (gtk_widget_get_mapped(GTK_WIDGET(object))) queue_settings_save(data);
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

typedef struct {
    App *app;
    unsigned rate, position, trigger, digital;
    gint ac, mode;
    unsigned survey_token;
} CaptureRequest;

static CaptureRequest capture_request(App *a)
{
    g_mutex_lock(&a->mutex);
    CaptureRequest r={a,(unsigned)g_atomic_int_get(&a->requested_rate),
        (unsigned)g_atomic_int_get(&a->requested_position),
        (unsigned)g_atomic_int_get(&a->requested_trigger),
        (unsigned)g_atomic_int_get(&a->requested_digital),
        g_atomic_int_get(&a->requested_ac),g_atomic_int_get(&a->requested_mode),0};
    if(a->survey_token) {
        r.survey_token=a->survey_token;
        r.rate=a->survey_rate; r.position=503;
        r.trigger=a->survey_trigger; r.digital=a->survey_digital;
        r.mode=0;
    }
    g_mutex_unlock(&a->mutex);
    return r;
}
static gboolean request_equal(CaptureRequest a,CaptureRequest b)
{
    return a.survey_token==b.survey_token && a.rate==b.rate &&
        a.position==b.position && a.digital==b.digital &&
        ((a.trigger^b.trigger)&((a.digital&DIGITAL_SOURCE)?0x400u:0x7ffu))==0 &&
        a.ac==b.ac && a.mode==b.mode;
}
static gboolean frame_current(App *a,const Frame *f)
{
    CaptureRequest frame={a,f->sample_rate,(unsigned)f->position,f->trigger_word,
                          f->digital_config,f->ac,f->mode,f->survey_token};
    return request_equal(frame,capture_request(a));
}
static int acquisition_cancelled(void *data)
{
    CaptureRequest *r=data;
    return g_atomic_int_get(&r->app->stop_requested)!=0 ||
        !request_equal(*r,capture_request(r->app));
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
    CaptureRequest req=capture_request(a);
    unsigned digital=0; /* prepare configures analog; first loop applies source. */
    d.cancel_capture=acquisition_cancelled;
    d.cancel_data=&req;
    d.ac_coupling = req.ac;
    if (mso19_prepare_auto_rate(&d, a->active.dac_offset, trigger & 1023u, (trigger >> 10) & 1u, rate, &report) < 0) {
        g_snprintf(message, sizeof message, "%s: %s",
                   report.stage ? report.stage : "Setup", g_strerror(errno));
        if (report.reset_valid && report.stage && !strcmp(report.stage,"post-reset status"))
            g_snprintf(message,sizeof message,"Post-reset status 0x%02X: %s — power-cycle before retry",
                       (unsigned)report.reset_status,g_strerror(errno));
        if (report.initial_valid) g_printerr("Initial status: 0x%02X\n",(unsigned)report.initial_status);
        if (report.reset_valid) g_printerr("Post-reset status: 0x%02X\n",(unsigned)report.reset_status);
        if (report.polls) g_printerr("Last controller status: 0x%02X\n",(unsigned)report.last_status);
        if (report.polls && report.stage && strstr(report.stage,"verify idle"))
            g_snprintf(message,sizeof message,"%s (0x%02X): %s — power-cycle before retry",
                       report.stage,(unsigned)report.last_status,g_strerror(errno));
        mso19_close(&d);
        g_printerr("%s\n",message);
        worker_state(a, FALSE, message);
        return NULL;
    }
    if (report.discarded_ready)
        g_printerr("Acquisition: discarded %u pending ready record(s) and verified idle\n",
                   report.discarded_ready);
    g_printerr("Acquisition: configuration complete\n");
    worker_state(a, TRUE, "Acquiring");
    gint64 start = g_get_monotonic_time();
    guint64 count = 0;
    unsigned rejected = 0;
    gboolean single_complete=FALSE;
    while (!g_atomic_int_get(&a->stop_requested)) {
        req=capture_request(a);
        unsigned requested=req.rate;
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
        unsigned next_position=req.position;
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
        d.ac_coupling = req.ac; /* next arm applies it */
        gboolean digital_requested=(req.digital&DIGITAL_SOURCE)!=0;
        unsigned changed_word=(req.trigger^trigger)&(digital_requested?0x400u:0x7ffu);
        if (req.digital!=digital || changed_word) {
            worker_state(a,TRUE,digital_requested?"Changing digital trigger":"Changing analog trigger");
            int rc=digital_requested ?
                mso19_auto_set_digital_trigger(&d,req.digital&255,(req.digital>>8)&255,
                                               !(req.trigger&0x400u),&report) :
                mso19_auto_set_trigger(&d,req.trigger&1023u,(req.trigger>>10)&1u,&report);
            if(rc<0) {
                g_snprintf(message,sizeof message,"%s: %s — Stop/Run or power-cycle",
                           report.stage?report.stage:"Trigger change",g_strerror(errno));
                mso19_close(&d); worker_state(a,FALSE,message); return NULL;
            }
            trigger=req.trigger; digital=req.digital;
            rejected=0;
            continue;
        }
        /* Coalesce clicks that occurred during a register transaction. */
        if(!request_equal(req,capture_request(a))) continue;
        Frame f = {0};
        f.sample_rate = rate;
        f.survey_token = req.survey_token;
        f.trigger_word = req.trigger;
        f.digital=digital_requested;
        f.digital_config=digital;
        f.ac=d.ac_coupling;
        f.mode=req.mode;
        if (req.mode) worker_state(a,TRUE,"Waiting for trigger / capture");
        int capture_rc=req.mode?
            mso19_triggered_capture(&d,f.samples,&report):
            mso19_auto_capture(&d,f.samples,&report);
        if (capture_rc < 0) {
            if (errno==ECANCELED) {
                if(g_atomic_int_get(&a->stop_requested)) break;
                worker_state(a,TRUE,"Changing acquisition settings");
                rejected=0;
                continue;
            }
            g_snprintf(message, sizeof message, "%s: %s — power-cycle before retry",
                       report.stage ? report.stage : "Acquisition", g_strerror(errno));
            mso19_close(&d);
            g_printerr("%s\n",message);
            worker_state(a, FALSE, message);
            return NULL;
        }
        if(!request_equal(req,capture_request(a)) || g_atomic_int_get(&a->stop_requested)) continue;
        f.sequence = ++count;
        if (count == 1) g_printerr("Acquisition: first complete frame (%u samples)\n",(unsigned)MSO19_SAMPLES);
        f.forced = report.forced != 0;
        f.position = position;
        unsigned threshold=f.trigger_word&1023u;
        int falling=(f.trigger_word>>10)&1u;
        f.matching_edge=waveform_find_edge(f.samples,threshold,falling,3,(double)position);
        f.opposite_edge=waveform_find_edge(f.samples,threshold,!falling,3,(double)position);
        if (count==1 || count%50==0) {
            char same[32]="none",other[32]="none";
            if (f.matching_edge.found) g_snprintf(same,sizeof same,"%.1f",f.matching_edge.index);
            if (f.opposite_edge.found) g_snprintf(other,sizeof other,"%.1f",f.opposite_edge.index);
            g_printerr("Trigger check: frame %" G_GUINT64_FORMAT " rate=%u hardware=%s wanted=%s @%u; matching=%s opposite=%s\n",
                       count,rate,f.forced?"forced":"normal",falling?"falling":"rising",threshold,same,other);
        }
        int mode = req.mode;
        /* The hardware can fire on noise on the wrong slope. Drop those,
         * but show one after 10 in a row so the screen cannot freeze. */
        double miss = f.matching_edge.index - f.position;
        if (!req.survey_token && rate>=10000 && !f.digital && !f.forced && (!f.matching_edge.found || miss > 40 || miss < -40) &&
            ++rejected < 10)
            continue;
        rejected = 0;
        if (mode && f.forced) { /* Defensive: triggered API must never force. */
            worker_state(a, TRUE, "Waiting for trigger");
            continue;
        }
        double seconds = (g_get_monotonic_time()-start)/1000000.0;
        f.fps = seconds > 0 ? count/seconds : 0.0;
        g_mutex_lock(&a->mutex);
        a->shared = f;
        g_mutex_unlock(&a->mutex);
        if (mode == 2 && request_equal(req,capture_request(a))) {
            single_complete=TRUE;
            break;
        }
        worker_state(a, TRUE, "Acquiring");
    }
    mso19_close(&d);
    worker_state(a, FALSE, single_complete?"Single capture complete":"Stopped");
    g_printerr("Acquisition: stopped after %" G_GUINT64_FORMAT " frames\n", count);
    return NULL;
}

static void metric_field(char *buf,size_t size,const char *name,double value,
                         int width,int decimals,const char *unit)
{
    char field[100], number[32];
    if(isfinite(value)) {
        gboolean signed_v=!strcmp(unit,"V") && strcmp(name,"Vpp");
        g_snprintf(number,sizeof number,signed_v?"%+*.*f":"%*.*f",width,decimals,value);
    }
    else g_snprintf(number,sizeof number,"%*s",width,"--");
    g_snprintf(field,sizeof field,"%s %s%s%s  ",name,number,*unit?" ":"",unit);
    g_strlcat(buf,field,size);
}
static void refresh_metrics(App *a)
{
    char buf[1024]="";
    waveform_report r={.mean=NAN,.min=NAN,.max=NAN,.pp=NAN,.median=NAN,.hz=NAN,
                       .period_ms=NAN,.duty=NAN,.rise_ms=NAN,.fall_ms=NAN};
    double va=NAN,vb=NAN;
    gboolean region_partial=FALSE;
    if (a->visible.sequence) {
        double trigger;
        waveform_view view=plot_view(a,&trigger);
        double at=view.start_us+view.span_us*a->cursor[0];
        double bt=view.start_us+view.span_us*a->cursor[1];
        double first=0,last=view.record_us;
        switch(a->settings.measurement_region) {
        case 1:first=at;last=bt;break;
        case 2:first=at;last=trigger;break;
        case 3:first=bt;last=trigger;break;
        }
        region_partial=MIN(first,last)<-1e-6 || MAX(first,last)>view.record_us+1e-6;
        waveform_region(a->visible.samples,a->visible_rate,a->visible_vbit,
                        record_probe(a),first,last,&r);
        va=waveform_voltage_at(a->visible.samples,a->visible_rate,a->visible_vbit,record_probe(a),at);
        vb=waveform_voltage_at(a->visible.samples,a->visible_rate,a->visible_vbit,record_probe(a),bt);
        waveform_stats stats;
        waveform_measure(a->visible.samples,a->visible_vbit,record_probe(a),&stats);
        if(stats.clipped_positive || stats.clipped_negative) {
            char clip[96];
            g_snprintf(clip,sizeof clip,"ADC CLIP%s%s (%u samples)",
                stats.clipped_positive?" +":"",stats.clipped_negative?" −":"",
                stats.clipped_positive+stats.clipped_negative);
            set_label(a->clip,clip);
        } else set_label(a->clip,"");
    } else set_label(a->clip,"");
    const char *names[MEAS_COUNT]={"Mean","Min","Max","Vpp","Freq","Period","Duty","Median",
                                  "Cycles","Pulses","Rise","Fall","V@A","V@B"};
    const char *units[MEAS_COUNT]={"V","V","V","V","Hz","ms","%","V","","","ms","ms","V","V"};
    const int widths[MEAS_COUNT]={9,9,9,9,10,12,6,9,6,6,12,12,9,9};
    const int decimals[MEAS_COUNT]={4,4,4,4,1,4,1,4,0,0,4,4,4,4};
    double values[MEAS_COUNT]={r.mean,r.min,r.max,r.pp,r.hz,r.period_ms,r.duty,r.median,
        r.counts_valid?r.cycles:NAN,r.counts_valid?r.pulses:NAN,r.rise_ms,r.fall_ms,va,vb};
    for(int i=0;i<MEAS_COUNT;i++) if(a->settings.measurements&(1<<i))
        metric_field(buf,sizeof buf,names[i],values[i],widths[i],decimals[i],units[i]);
    if(a->settings.measurement_region && a->settings.measurements)
        g_strlcat(buf,a->settings.measurement_region==1?"[A–B]":
                     a->settings.measurement_region==2?"[A–T]":"[B–T]",sizeof buf);
    if(region_partial && a->settings.measurements) g_strlcat(buf," (partial record)",sizeof buf);
    set_label(a->metrics,*buf?buf:" ");
    gtk_widget_set_sensitive(a->save,a->visible.sequence!=0);
}

static void select_device(App *a)
{
    guint i = gtk_drop_down_get_selected(GTK_DROP_DOWN(a->device));
    gboolean valid = i < a->device_count &&
        a->devices[i].calibration_valid && a->devices[i].vbit_raw &&
        a->devices[i].dac_offset && a->devices[i].dac_offset <= 1023;
    gtk_widget_set_sensitive(a->run, !a->thread && valid && !a->auto_search);
    gtk_widget_set_sensitive(a->autosetup,a->auto_search ||
        (valid && (!a->thread || !g_atomic_int_get(&a->stop_requested))));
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
    if (!a->device_count) gtk_string_list_append(model, "No MSO-19.2 found");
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
                       "Connect the MSO-19.2 and select Scan");
}

static void autosetup_finish(App *a,const Frame *verified,const char *reason,gboolean stop);
static void autosetup_tick(App *a,const Frame *f);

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
    if(!a->auto_search) {
        a->auto_notice_until=0;
        gtk_spin_button_update(GTK_SPIN_BUTTON(a->trigger));
        unsigned raw;
        if (waveform_trigger_raw(gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->trigger)),
                                 info.vbit_raw, probe_factor(a), &raw) < 0) {
            set_label(a->status, "Trigger level outside ADC range");
            g_printerr("Run blocked: trigger level outside ADC range\n");
            return;
        }
        gboolean digital=gtk_drop_down_get_selected(GTK_DROP_DOWN(a->trigger_source))==1;
        uint8_t bits=0,ignore=0;
        if (digital && !parse_digital_pattern(
                gtk_editable_get_text(GTK_EDITABLE(a->digital_pattern)),&bits,&ignore)) {
            set_label(a->status,"Digital pattern must be 8 characters (D7..D0: 0, 1, X), at least one 0/1");
            return;
        }
        g_atomic_int_set(&a->requested_digital,digital?(gint)(DIGITAL_SOURCE|bits|((unsigned)ignore<<8)):0);
        a->pattern_invalid=FALSE;
        a->initial_trigger=raw | (gtk_drop_down_get_selected(GTK_DROP_DOWN(a->edge))==1?0x400u:0u);
        g_atomic_int_set(&a->requested_trigger,(gint)a->initial_trigger);
    }
    a->active = info;
    if(a->auto_search) {
        /* The normal requested state and held frame remain intact. */
        CaptureRequest req=capture_request(a);
        a->initial_trigger=req.trigger;
        a->trigger_position=req.position;
        a->active_rate=req.rate;
    } else {
        a->trigger_position=(unsigned)g_atomic_int_get(&a->requested_position);
        if (a->trigger_position<3 || a->trigger_position>1020) a->trigger_position=503;
        remember_device(a);
        queue_settings_save(a);
        a->active_rate = sample_rate(a);
        g_atomic_int_set(&a->requested_rate,(gint)a->active_rate);
        a->visible_rate = a->active_rate;
        a->visible_vbit = info.vbit_raw;
        a->visible_probe = probe_factor(a);
        memset(&a->visible, 0, sizeof a->visible);
        scope_spi_record(a->spi_window,NULL,0,0);
        scope_i2c_record(a->i2c_window,NULL,0,0);
        a->visible_div=time_per_div(a);
        a->visible_pan=gtk_range_get_value(GTK_RANGE(a->position));
        a->visible_stabilize=stabilize_enabled(a);
        a->position_pending=FALSE;
        a->threshold_pending=FALSE;
        a->draw_frame_reported = FALSE;
    }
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
    select_device(a);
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
    if(a->auto_search) autosetup_finish(a,NULL,"Canceled — previous settings retained",TRUE);
    else a->auto_notice_until=0;
    gtk_widget_set_sensitive(a->stop, FALSE);
    gtk_widget_set_sensitive(a->autosetup,FALSE);
    set_label(a->status, "Stopping acquisition...");
}

static void refresh_cursor_readout(App *a)
{
    double trigger_us;
    waveform_view view=plot_view(a,&trigger_us);
    trigger_us=cursor_reference(a,view,trigger_us);
    if(a->settings.buffer_reference) trigger_us=0;
    double t[2],volts[2],mult=a->settings.sample_axis?shown_rate(a)/1e6:1/1000.0;
    for (int i=0;i<2;i++) {
        t[i]=waveform_cursor_time(view,a->cursor[i],trigger_us)*mult;
        if(fabs(t[i])<0.00005) t[i]=0;
        volts[i]=waveform_cursor_voltage(a->voltage_cursor[i],vertical_center(a),volts_per_div(a));
    }
    const char *unit=a->settings.sample_axis?"smp":"ms";
    char readings[512]="",f[96],v[32];
    const char *names[]={"A","B","A-B"};
    for(int i=0;i<3;i++) if(a->settings.cursor_readouts&(1<<i)) {
        double time=i<2?t[i]:t[0]-t[1], voltage=i<2?volts[i]:volts[0]-volts[1];
        if(a->view_mode!=2) g_snprintf(v,sizeof v,"%+9.4f",voltage);
        else g_snprintf(v,sizeof v,"%9s","--");
        g_snprintf(f,sizeof f,"%s %+12.4f %s %s V  ",names[i],time,unit,v);
        g_strlcat(readings,f,sizeof readings);
    }
    if(a->settings.cursor_readouts&8) {
        if(a->view_mode!=2) g_snprintf(v,sizeof v,"%+9.4f",gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->trigger)));
        else g_snprintf(v,sizeof v,"%9s","--");
        g_snprintf(f,sizeof f,"T %s V",v);
        g_strlcat(readings,f,sizeof readings);
    }
    set_label(a->cursor_readout,*readings?readings:" ");
}

static gboolean update_ui(gpointer data)
{
    App *a = data;
    refresh_cursor_readout(a);
    if(a->settings.measurement_region || (a->settings.measurements&((1<<MEAS_AT_A)|(1<<MEAS_AT_B))))
        refresh_metrics(a);
    if (!a->thread) return G_SOURCE_CONTINUE;
    Frame f;
    char state[256], message[320];
    gboolean working;
    g_mutex_lock(&a->mutex);
    f = a->shared;
    working = a->working;
    g_strlcpy(state, a->worker_message, sizeof state);
    g_mutex_unlock(&a->mutex);
    if(a->auto_search) {
        if(!working) {
            char failure[300];
            g_snprintf(failure,sizeof failure,"%s; previous settings retained",state);
            autosetup_finish(a,NULL,failure,FALSE);
        }
        else {
            autosetup_tick(a,&f);
            return G_SOURCE_CONTINUE;
        }
    }
    if (a->position_pending && f.sequence && !f.survey_token && frame_current(a,&f))
        a->position_pending=FALSE;
    if (a->threshold_pending && f.sequence && !f.survey_token && frame_current(a,&f))
        a->threshold_pending=FALSE;
    if (f.sequence && !f.survey_token && f.sequence != a->visible.sequence && a->drag_line<5 &&
        !a->position_pending && !a->threshold_pending &&
        (!working || frame_current(a,&f))) {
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
        scope_spi_record(a->spi_window,f.samples,f.sample_rate,f.sequence);
        scope_i2c_record(a->i2c_window,f.samples,f.sample_rate,f.sequence);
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
    } else if (working && a->pattern_invalid) {
        set_label(a->status,"Invalid digital pattern — last valid source/pattern retained");
    } else if (working && g_str_has_prefix(state,"Waiting for trigger")) {
        set_label(a->status,state);
    } else if (working && f.sequence && !f.survey_token) {
        char check[112];
        if (f.digital) {
            g_snprintf(check,sizeof check,"Digital pattern D7..D0");
        } else if (f.matching_edge.found) {
            g_snprintf(check,sizeof check,"%s %s %.0f%s",
                       gtk_check_button_get_active(GTK_CHECK_BUTTON(a->stabilize))?"Aligned":"Found",
                       f.trigger_word&0x400u?"↓":"↑",f.matching_edge.index,
                       opposite_closer(&f)?" (opposite nearer center)":"");
        } else g_snprintf(check,sizeof check,"No matching edge%s",f.opposite_edge.found?" (opposite found)":"");
        waveform_view coverage=display_view(a,f.sample_rate);
        if (!f.digital && stabilize_enabled(a) && f.matching_edge.found)
            coverage=waveform_align_position(coverage,f.sample_rate,f.matching_edge,f.position==503?511.5:f.position);
        char rate_text[64]="";
        if(a->settings.show_rate)
            g_snprintf(rate_text,sizeof rate_text," • %g S/s%s",(double)f.sample_rate,f.sample_rate==500000?"":" (est.)");
        g_snprintf(message,sizeof message,"Frame %" G_GUINT64_FORMAT "%s • %.1f fps • %s • %s%s%s",
                   f.sequence,rate_text,f.fps,f.forced?"Auto-forced":"HW normal",check,
                   waveform_view_has_data(coverage)?"":" • Partial record",
                   !frame_current(a,&f)?" • Settings pending":"");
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
    if(!working && strcmp(state,"Stopped") && !strstr(a->auto_notice,state))
        a->auto_notice_until=0;
    if(a->auto_notice_until>g_get_monotonic_time())
        set_label(a->status,a->auto_notice);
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
        gtk_widget_queue_draw(a->plot);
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
    gboolean digital=gtk_drop_down_get_selected(GTK_DROP_DOWN(a->trigger_source))==1;
    uint8_t bits=0,ignore=0;
    gboolean valid=parse_digital_pattern(gtk_editable_get_text(GTK_EDITABLE(a->digital_pattern)),&bits,&ignore);
    a->pattern_invalid=digital&&!valid;
    gtk_widget_set_tooltip_text(a->edge,digital?
        "Digital match transition (polarity awaits hardware verification)":
        "Analog trigger voltage edge");
    if (a->pattern_invalid) gtk_widget_add_css_class(a->digital_pattern,"error");
    else gtk_widget_remove_css_class(a->digital_pattern,"error");
    if (!digital || valid)
        g_atomic_int_set(&a->requested_digital,digital?(gint)(DIGITAL_SOURCE|bits|((unsigned)ignore<<8)):0);
    if (a->thread && a->drag_line!=6) {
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
    (void)pspec;
    App *a=data;
    if(object==G_OBJECT(a->trigger_source)) request_trigger(a);
    else queue_settings_save(a);
}

static void settings_text_changed(GtkEditable *editable, gpointer data)
{
    (void)editable;
    request_trigger(data);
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
    if((a->settings.cursor_lines&32) && g.h>4 && fabs(px-(g.right-8))<=12 && fabs(py-ys[2])<=9) return 6;
    if ((a->settings.cursor_lines&16) && fabs(px-tx)<=8 && fabs(py-(g.top+10))<=8) return 5;
    int selected=a->cursor_pick && gtk_drop_down_get_selected(GTK_DROP_DOWN(a->cursor_pick))==1?1:0;
    int order[]={selected,1-selected,2}; /* Select A or B to disambiguate coincident lines. */
    double best=8.01;
    int hit=0;
    for (int j=0;j<3;j++) {
        int i=order[j];
        double dx=fabs(px-xs[i]);
        if ((a->settings.cursor_lines&(i==2?16:1<<i)) && dx<best) {best=dx;hit=i==2?5:i+1;}
        if (g.h>4 && py<=g.bottom+2) {
            double dy=fabs(py-ys[i]);
            if ((a->settings.cursor_lines&(i==2?32:1<<(i+2))) && dy<best) {best=dy;hit=i==2?6:i+3;}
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
    int hit=a->auto_search?0:cursor_hit(a,x,y);
    if (!hit) {
        gtk_gesture_set_state(GTK_GESTURE(gesture),GTK_EVENT_SEQUENCE_DENIED);
        return;
    }
    a->drag_start_x=x;a->drag_start_y=y;
    a->drag_position=(unsigned)g_atomic_int_get(&a->requested_position);
    if(hit>=5) {
        a->visible_div=time_per_div(a);
        a->visible_pan=gtk_range_get_value(GTK_RANGE(a->position));
        a->visible_stabilize=stabilize_enabled(a);
    }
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
        a->threshold_pending=a->thread && !(g_atomic_int_get(&a->requested_digital)&DIGITAL_SOURCE) && a->visible.sequence &&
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
    if(a->settings.cursor_lines&(1<<i)) a->cursor[i]=fraction(a->cursor[i]+a->arrow_dx*.001); /* 1/100 horizontal division */
    if (a->view_mode!=2 && (a->settings.cursor_lines&(1<<(i+2)))) a->voltage_cursor[i]=fraction(a->voltage_cursor[i]+a->arrow_dy*.00125);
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

/* The last adjusted control is authoritative. Time/div uses Auto.
 * A manual clock that cannot cover the selected timebase switches to
 * Full record; it is never allowed to make a postage-stamp trace. */
static void horizontal_changed(GObject *object,GParamSpec *pspec,gpointer data)
{
    (void)pspec;
    App *a=data;
    if(a->adjusting_horizontal) return;
    a->adjusting_horizontal=TRUE;
    if(object==G_OBJECT(a->timebase)) {
        if(gtk_drop_down_get_selected(GTK_DROP_DOWN(a->timebase))!=0)
            gtk_drop_down_set_selected(GTK_DROP_DOWN(a->rate),0);
    } else if(gtk_drop_down_get_selected(GTK_DROP_DOWN(a->rate))!=0 &&
            !waveform_timebase_fits(sample_rate(a),time_per_div(a)))
        gtk_drop_down_set_selected(GTK_DROP_DOWN(a->timebase),0);
    a->adjusting_horizontal=FALSE;
    display_changed(object,NULL,a);
}

/* The search uses a private acquisition override. User controls and the held
 * trace are not overwritten until a fresh verification capture succeeds. */
static void autosetup_controls(App *a,gboolean busy)
{
    GtkWidget *controls[]={a->probe,a->coupling,a->scale,a->vertical,a->zero,
        a->mode,a->timebase,a->rate,a->position,a->trigger,a->edge,
        a->trigger_source,a->position_before,a->stabilize,a->digital_pattern,
        a->view_buttons[0],a->view_buttons[1],a->view_buttons[2],
        a->time_slider,a->scale_slider,a->trigger_slider};
    for(size_t i=0;i<G_N_ELEMENTS(controls);i++)
        gtk_widget_set_sensitive(controls[i],!busy);
    gtk_button_set_label(GTK_BUTTON(a->autosetup),busy?"Cancel":"Autosetup");
    if(busy) {
        gtk_widget_set_tooltip_text(a->autosetup,"Cancel Autosetup; keep previous settings and run/stop state");
        gtk_widget_set_sensitive(a->run,FALSE);
        gtk_widget_set_sensitive(a->scan,FALSE);
        gtk_widget_set_sensitive(a->device,FALSE);
    } else {
        gtk_widget_set_sensitive(a->scan,!a->thread);
        gtk_widget_set_sensitive(a->device,!a->thread);
        refresh_time_controls(a);
    }
    select_device(a);
}

static unsigned autosetup_pattern(const autosetup_plan *p)
{
    unsigned bit=1u<<p->channel;
    return DIGITAL_SOURCE|bit|((255u^bit)<<8);
}

static void autosetup_stage(App *a,gboolean verify,gboolean first)
{
    a->auto_verify=verify;
    unsigned rate=verify?a->auto_plan.rate:autosetup_search_rates[a->auto_index];
    unsigned trigger=verify?a->auto_plan.raw_trigger:512;
    unsigned digital=verify && a->auto_plan.digital?autosetup_pattern(&a->auto_plan):0;
    /* A new token forces a new completed capture even at the same clock. */
    if(++a->auto_counter==0) ++a->auto_counter;
    g_mutex_lock(&a->mutex);
    a->survey_rate=rate;
    a->survey_trigger=trigger;
    a->survey_digital=digital;
    a->survey_token=a->auto_counter;
    g_mutex_unlock(&a->mutex);
    /* Bound each stage and the entire operation. Slow clocks need real
     * buffer-fill time; allow extra settling when opening a stopped unit. */
    double seconds=4+2.2*MSO19_SAMPLES/(double)rate+
        (first && a->auto_started_stopped?4:0);
    a->auto_stage_deadline=g_get_monotonic_time()+(gint64)(seconds*1e6);
    char msg[160];
    if(verify)
        g_snprintf(msg,sizeof msg,"Autosetup: verifying %.4g Hz at %u S/s…",a->auto_plan.hz,rate);
    else
        g_snprintf(msg,sizeof msg,"Autosetup: searching %zu/%zu — %u S/s…",
                   a->auto_index+1,autosetup_search_count,rate);
    set_label(a->status,msg);
}

static void autosetup_finish(App *a,const Frame *verified,const char *reason,gboolean stop)
{
    if(!a->auto_search) return;
    if(!verified && (stop || a->auto_started_stopped))
        g_atomic_int_set(&a->stop_requested,1);
    if(verified) {
        const autosetup_plan *p=&a->auto_plan;
        /* Publish the accepted record, then apply all normal controls while
         * the private hardware override still insulates intermediate changes. */
        a->visible=*verified;
        a->visible.survey_token=0;
        a->visible_rate=verified->sample_rate;
        scope_spi_record(a->spi_window,verified->samples,verified->sample_rate,verified->sequence);
        scope_i2c_record(a->i2c_window,verified->samples,verified->sample_rate,verified->sequence);
        a->visible_vbit=a->active.vbit_raw;
        a->visible_probe=a->auto_probe;
        a->restoring=TRUE;
        a->adjusting_horizontal=TRUE;
        gtk_drop_down_set_selected(GTK_DROP_DOWN(a->timebase),p->timebase);
        gtk_drop_down_set_selected(GTK_DROP_DOWN(a->rate),0);
        a->adjusting_horizontal=FALSE;
        gtk_check_button_set_active(GTK_CHECK_BUTTON(a->stabilize),FALSE);
        gtk_drop_down_set_selected(GTK_DROP_DOWN(a->mode),0);
        gtk_drop_down_set_selected(GTK_DROP_DOWN(a->position_before),1);
        request_position(a,503);
        gtk_range_set_value(GTK_RANGE(a->position),50);
        gtk_drop_down_set_selected(GTK_DROP_DOWN(a->edge),0);
        refresh_voltage_controls(a);
        if(p->adjust_vertical) {
            gtk_drop_down_set_selected(GTK_DROP_DOWN(a->scale),p->scale);
            gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->vertical),p->center_v);
            if(!p->digital)
                gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->trigger),p->level_v);
        }
        if(p->digital) {
            char pattern[9]="XXXXXXXX";
            pattern[7-p->channel]='1';
            gtk_editable_set_text(GTK_EDITABLE(a->digital_pattern),pattern);
        }
        gtk_drop_down_set_selected(GTK_DROP_DOWN(a->trigger_source),p->digital?1:0);
        g_atomic_int_set(&a->requested_rate,(gint)p->rate);
        g_atomic_int_set(&a->requested_mode,0);
        request_trigger(a);
        a->position_pending=FALSE;
        a->threshold_pending=FALSE;
        a->visible_div=time_per_div(a);
        a->visible_pan=50;
        a->visible_stabilize=FALSE;
        a->restoring=FALSE;
        gboolean confirmed=!verified->forced && (p->digital ||
            (verified->matching_edge.found && fabs(verified->matching_edge.index-verified->position)<=40));
        char source[40];
        if(p->digital) g_snprintf(source,sizeof source,"D%u pattern",p->channel);
        else g_strlcpy(source,"Analog rising edge",sizeof source);
        g_snprintf(a->auto_notice,sizeof a->auto_notice,
            "Autosetup: %.4g Hz (est.) • %s • %s",p->hz,source,
            confirmed?"Auto, HW trigger observed":"Auto, HW trigger not yet confirmed");
        remember_device(a);
        queue_settings_save(a);
    } else {
        g_snprintf(a->auto_notice,sizeof a->auto_notice,"Autosetup: %s",reason);
    }
    g_mutex_lock(&a->mutex);
    a->survey_token=0;
    g_mutex_unlock(&a->mutex);
    a->auto_search=FALSE;
    a->auto_notice_until=g_get_monotonic_time()+8000000;
    autosetup_controls(a,FALSE);
    refresh_metrics(a);
    refresh_cursor_readout(a);
    gtk_widget_queue_draw(a->plot);
    set_label(a->status,a->auto_notice);
    gtk_widget_set_tooltip_text(a->autosetup,a->auto_notice);
    g_printerr("%s\n",a->auto_notice);
}

static void autosetup_next(App *a)
{
    if(++a->auto_index>=autosetup_search_count) {
        autosetup_finish(a,NULL,"No suitable periodic signal; previous settings retained (check connection, DC, noise or clipping)",FALSE);
        return;
    }
    autosetup_stage(a,FALSE,FALSE);
}

static void autosetup_tick(App *a,const Frame *f)
{
    gint64 now=g_get_monotonic_time();
    if(now>=a->auto_deadline) {
        autosetup_finish(a,NULL,"Search timed out; previous settings retained",FALSE);
        return;
    }
    if(f->sequence && f->survey_token && frame_current(a,f)) {
        if(a->auto_verify) {
            if(autosetup_verify(f->samples,f->sample_rate,a->active.vbit_raw,
                                a->auto_probe,&a->auto_plan)) {
                /* Scale and center the actual accepted analog record even
                 * when the digital channel supplied the periodic trigger.
                 * The user can recover an off-screen trace in either direction. */
                if(a->auto_view!=AUTOSETUP_DIGITAL)
                    autosetup_fit_analog_display(f->samples,a->active.vbit_raw,
                                                a->auto_probe,&a->auto_plan);
                autosetup_finish(a,f,NULL,FALSE);
                return;
            }
        } else if(autosetup_analyze(f->samples,f->sample_rate,a->active.vbit_raw,
                                    a->auto_probe,a->auto_view,&a->auto_plan)) {
            autosetup_stage(a,TRUE,FALSE);
            return;
        }
        autosetup_next(a);
    } else if(now>=a->auto_stage_deadline) {
        autosetup_next(a);
    }
}

static void autosetup_clicked(GtkButton *button,gpointer data)
{
    (void)button;
    App *a=data;
    if(a->auto_search) {
        autosetup_finish(a,NULL,"Canceled — previous settings retained",FALSE);
        return;
    }
    if(a->thread && g_atomic_int_get(&a->stop_requested)) return;
    guint selected=gtk_drop_down_get_selected(GTK_DROP_DOWN(a->device));
    if(selected>=a->device_count || !a->devices[selected].calibration_valid) return;
    if(a->drag_line) return; /* Do not steal an in-progress cursor drag. */
    gtk_spin_button_update(GTK_SPIN_BUTTON(a->trigger));
    gtk_spin_button_update(GTK_SPIN_BUTTON(a->vertical));
    a->auto_search=TRUE;
    a->auto_started_stopped=!a->thread;
    a->auto_index=0;
    a->auto_probe=probe_factor(a);
    a->auto_view=a->view_mode==2?AUTOSETUP_DIGITAL:
                 a->view_mode==1?AUTOSETUP_ANALOG:AUTOSETUP_MSO;
    a->auto_notice_until=0;
    a->auto_deadline=g_get_monotonic_time()+60000000;
    autosetup_stage(a,FALSE,TRUE);
    autosetup_controls(a,TRUE);
    if(a->auto_started_stopped) {
        run_clicked(NULL,a);
        if(!a->thread) {
            char failure[300];
            g_snprintf(failure,sizeof failure,"%s; previous settings retained",
                       gtk_label_get_text(GTK_LABEL(a->status)));
            autosetup_finish(a,NULL,failure,FALSE);
        }
    }
}

static void format_duration(char *buf,size_t size,double us)
{
    if(us>=1000000) g_snprintf(buf,size,"%.4g s",us/1000000.0);
    else if(us>=1000) g_snprintf(buf,size,"%.4g ms",us/1000.0);
    else g_snprintf(buf,size,"%.4g us",us);
}

static void plot_color(App *a,cairo_t *cr,int role,gboolean dim)
{
    int c=a->settings.color[role], bg=a->settings.color[COLOR_BACKGROUND];
    double k=dim?.5:1;
    rgb(cr,(((c>>16)&255)*k+((bg>>16)&255)*(1-k))/255,
           (((c>>8)&255)*k+((bg>>8)&255)*(1-k))/255,
           ((c&255)*k+(bg&255)*(1-k))/255);
}
static void plot_pen(App *a,cairo_t *cr,int role,gboolean dim)
{
    plot_color(a,cr,role,dim);
    cairo_set_line_width(cr,a->settings.width_px[role]);
    const double dash[]={6,4},dot[]={1,3};
    int style=a->settings.style[role];
    cairo_set_dash(cr,style==1?dash:style==2?dot:NULL,style?2:0,0);
}
static void digital_labels(App *a,cairo_t *cr,waveform_view view,unsigned rate,
                           unsigned bit,double x,double w,double y,double lane)
{
    if(!a->settings.digital_annotation || lane<16 || !rate) return;
    waveform_interval intervals[MSO19_SAMPLES];
    size_t n=waveform_intervals(a->visible.samples,bit,(a->settings.invert_mask>>bit)&1,intervals);
    double last_right=x;
    for(size_t i=0;i<n;i++) {
        waveform_interval p=intervals[i];
        int mode=a->settings.digital_annotation;
        unsigned end=mode==1?p.end:p.next;
        if(!end || (mode==2&&!p.high) || (mode==3&&p.high)) continue;
        unsigned length=end-p.first;
        if(length<2 || (mode!=1 && (p.end-p.first<2 || end-p.end<2))) continue;
        double left=x+w*waveform_x_fraction(p.first,rate,view);
        double right=x+w*waveform_x_fraction(end,rate,view);
        if(left<x || right>x+w || right-left<40) continue;
        char b[32];
        if(mode==1) {
            double us=1e6*length/rate;
            if(us>=1000) g_snprintf(b,sizeof b,"%.3g ms",us/1000);
            else g_snprintf(b,sizeof b,"%.3g us",us);
        } else g_snprintf(b,sizeof b,"%.4g Hz",(double)rate/length);
        cairo_text_extents_t ext; cairo_text_extents(cr,b,&ext);
        double px=(left+right-ext.width)/2;
        if(px<last_right+4 || ext.width+6>right-left) continue;
        plot_text(cr,px,y+lane*.57,b);
        last_right=px+ext.width;
    }
}

static void draw_plot(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
    (void)area;
    App *a = data;
    plot_color(a,cr,COLOR_BACKGROUND,FALSE);
    cairo_paint(cr);
    if (!a->draw_reported) {
        g_printerr("Display: drawing area allocated %d x %d\n",width,height);
        a->draw_reported = TRUE;
    }
    if (width < 240 || height < 240) {
        plot_color(a,cr,COLOR_TEXT,FALSE);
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
    plot_color(a,cr,COLOR_TEXT,FALSE);
    if (show_a)
        g_snprintf(b,sizeof b,"A1   %.3g V/div  •  %s",vdiv,
            (a->visible.sequence?a->visible.ac:g_atomic_int_get(&a->requested_ac))?"AC":"DC");
    else g_snprintf(b,sizeof b,"D0–D7");

    plot_text(cr,x,20,b);
    cairo_set_line_width(cr,0.8);
    for (int i=0;i<=10;i++) {
        double xx=x+w*i/10.0;
        plot_pen(a,cr,COLOR_GRID,FALSE);
        line(cr,xx,top,xx,digital_top+lane*8);
    }
    for (int i=0;show_a && i<=8;i++) {
        double y=top+h*i/8.0;
        plot_pen(a,cr,COLOR_GRID,FALSE);
        line(cr,x,y,right,y);
        plot_color(a,cr,COLOR_TEXT,FALSE);
        double grid_v = waveform_axis_voltage((unsigned)i,zero_center,vdiv);
        g_snprintf(b,sizeof b,vdiv<0.05?"%+.3f V":"%+.2f V",grid_v);
        plot_text(cr,5,y+4,b);
    }
    double ground_y = top+h*waveform_y_fraction(0,zero_center,vdiv);
    if (show_a && ground_y >= top && ground_y <= bottom) {
        plot_pen(a,cr,COLOR_GRID,FALSE);
        line(cr,x,ground_y,right,ground_y);
        plot_text(cr,x+2,ground_y-3,"0 V");
    }
    for (int i=0;show_d && i<8;i++) {
        double y=digital_top+i*lane;
        plot_pen(a,cr,COLOR_GRID,FALSE);
        line(cr,x,y+lane,right,y+lane);
        plot_color(a,cr,COLOR_D0+i,FALSE);
        char def[4]; g_snprintf(def,sizeof def,"D%d",i);
        if(strcmp(a->settings.channel_name[i],def))
            g_snprintf(b,sizeof b,"D%d %s%s",i,a->settings.channel_name[i],(a->settings.invert_mask&(1<<i))?"!":"");
        else g_snprintf(b,sizeof b,"D%d%s",i,(a->settings.invert_mask&(1<<i))?"!":"");
        cairo_text_extents_t ext; cairo_text_extents(cr,b,&ext);
        plot_text(cr,MAX(4,x-8-ext.width),y+lane*.70,b);
    }
    plot_color(a,cr,COLOR_TEXT,FALSE);
    unsigned rate=shown_rate(a);
    double trigger_us;
    waveform_view view=plot_view(a,&trigger_us);
    trigger_us=cursor_reference(a,view,trigger_us);
    double div_unit=view.span_us>=1000000?1000000.0:1000.0;
    if(a->settings.sample_axis) div_unit=1000000.0/rate;
    double span_ms = view.span_us/div_unit;
    double start_ms = (view.start_us-(a->settings.buffer_reference?0:trigger_us))/div_unit;
    for (int i=0;i<=5;i++) {
        double xx=x+w*i/5.0;
        g_snprintf(b,sizeof b,"%.3f",start_ms+span_ms*i/5.0);
        plot_text(cr,xx-(i==5?37:0),height-11,b);
    }
    g_snprintf(b,sizeof b,"%s %s",a->settings.sample_axis?"smp":div_unit==1000000.0?"s":"ms",
               a->settings.buffer_reference?"buf":"rel T");
    plot_text(cr,8,height-11,b);
    double div_us = view.span_us/10.0;
    if (a->settings.sample_axis) g_snprintf(b,sizeof b,"%g smp/div",div_us*rate/1e6);
    else if (div_us >= 1000000) g_snprintf(b,sizeof b,"%g s/div",div_us/1000000.0);
    else if (div_us >= 1000) g_snprintf(b,sizeof b,"%g ms/div",div_us/1000.0);
    else g_snprintf(b,sizeof b,"%g us/div",div_us);
    plot_text(cr,right-125,20,b);
    gboolean dim=a->drag_line>=5 || (a->thread && a->visible.sequence &&
        !frame_current(a,&a->visible));
    double tx=cursor_x(geom,(trigger_us-view.start_us)/view.span_us);
    if(a->settings.cursor_lines&16) {
    plot_pen(a,cr,COLOR_T_TIME,FALSE);
    line(cr,tx,top,tx,geom.end);
    cairo_set_dash(cr,NULL,0,0);
    plot_text(cr,CLAMP(tx+3,x+2,right-85),top+12,(a->position_pending || (a->visible.sequence && (gint)a->visible.position!=g_atomic_int_get(&a->requested_position)))?"T pending":
              a->visible.sequence && a->visible.forced?"T nominal":
              (trigger_us<view.start_us || trigger_us>view.start_us+view.span_us)?"T offscreen":"T");
    }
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
    plot_pen(a,cr,COLOR_ANALOG,dim);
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
    cairo_set_dash(cr,NULL,0,0);
    for (unsigned bit=0;a->visible.sequence && show_d && bit<8;bit++) {
        double y=digital_top+bit*lane;
        double low=y+lane*.76, high=y+lane*.24;
        plot_pen(a,cr,COLOR_D0+bit,dim);
        int inv=(a->settings.invert_mask>>bit)&1;
        int prev=((a->visible.samples[0].digital>>bit)&1u)^inv;
        cairo_move_to(cr,x+w*waveform_x_fraction(0,rate,view),prev?high:low);
        for (unsigned j=1;j<MSO19_SAMPLES;j++) {
            double xx=x+w*waveform_x_fraction(j,rate,view);
            int current=((a->visible.samples[j].digital>>bit)&1u)^inv;
            cairo_line_to(cr,xx,prev?high:low);
            if (current!=prev) cairo_line_to(cr,xx,current?high:low);
            prev=current;
        }
        cairo_stroke(cr);
        plot_color(a,cr,COLOR_TEXT,dim);
        digital_labels(a,cr,view,rate,bit,x,w,y,lane);
    }
    cairo_restore(cr);
    cairo_set_dash(cr,NULL,0,0);
    if (!a->visible.sequence) {
        plot_color(a,cr,COLOR_TEXT,FALSE);
        plot_text(cr,x+15,show_a?center:top+25,"Waiting for acquisition");
    }
    for (int i=0;i<2;i++) {
        double xx=cursor_x(geom,a->cursor[i]), yy=cursor_y(geom,a->voltage_cursor[i]);
        plot_pen(a,cr,i?COLOR_B:COLOR_A,FALSE);
        if(a->settings.cursor_lines&(1<<i)) {
            line(cr,xx,top,xx,geom.end);
            plot_text(cr,MIN(xx+3,right-9),top+24+14*i,i?"B":"A");
        }
        if (show_a && (a->settings.cursor_lines&(1<<(i+2)))) {
            line(cr,x,yy,right,yy);
            plot_text(cr,x+3,CLAMP(yy-3,top+12,bottom-4),i?"B":"A");
        }
    }
    if(show_a && (a->settings.cursor_lines&32)) {
        double trig_v=gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->trigger));
        double raw_y=waveform_y_fraction(trig_v,zero_center,vdiv);
        double trig_y=cursor_y(geom,raw_y);

        /* Visible when enabled, even when the active hardware trigger is digital.
         * Draw last and use a contrasting grip for overlapping A/B lines. */
        plot_pen(a,cr,COLOR_T_VOLT,FALSE);
        line(cr,x,trig_y,right,trig_y);
        cairo_set_dash(cr,NULL,0,0);
        cairo_rectangle(cr,right-13,CLAMP(trig_y-4,top+1,bottom-9),12,8);
        cairo_fill(cr);
        g_snprintf(b,sizeof b,"T %+.3f V%s%s",trig_v,
                   gtk_drop_down_get_selected(GTK_DROP_DOWN(a->trigger_source))==0?"":" (inactive)",raw_y<0?" ↑":raw_y>1?" ↓":"");
        plot_text(cr,MAX(x+16,right-178),CLAMP(trig_y-5,top+12,bottom-4),b);
    }
    if(a->visible.sequence && !waveform_timebase_fits(rate,time_per_div(a))) {
        char captured[24],requested[24],msg[128];
        format_duration(captured,sizeof captured,view.record_us);
        format_duration(requested,sizeof requested,time_per_div(a)*10);
        g_snprintf(msg,sizeof msg,"Full held record: %s / %s requested",captured,requested);
        plot_color(a,cr,COLOR_TEXT,FALSE);
        plot_text(cr,x+4,top+12,msg);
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

/* Instrument badge, embedded in the executable as a resource.
 * The 4x source resolution keeps it crisp on high-DPI displays. */
static void draw_instrument_logo(GtkDrawingArea *area,cairo_t *cr,
                                 int width,int height,gpointer data)
{
    (void)area;
    GdkPixbuf *image=data;
    if(width<=0 || height<=0 || !image) return;
    const int iw=gdk_pixbuf_get_width(image), ih=gdk_pixbuf_get_height(image);
    const double k=fmin((double)width/iw,(double)height/ih);
    cairo_save(cr);
    cairo_translate(cr,(width-iw*k)/2,(height-ih*k)/2);
    cairo_scale(cr,k,k);
    gdk_cairo_set_source_pixbuf(cr,image,0,0);
    cairo_pattern_set_filter(cairo_get_source(cr),CAIRO_FILTER_BEST);
    cairo_rectangle(cr,0,0,iw,ih);
    cairo_fill(cr);
    cairo_restore(cr);
}

static GtkWidget *instrument_logo(void)
{
    GError *error=NULL;
    GdkPixbuf *image=gdk_pixbuf_new_from_resource("/org/mso19/gui/logo.png",&error);
    if(!image) {
        g_warning("Logo resource: %s",error?error->message:"unknown error");
        g_clear_error(&error);
        return gtk_label_new("MSO-19.2 for Linux");
    }
    GtkWidget *logo=gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(logo),192);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(logo),60);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(logo),draw_instrument_logo,image,g_object_unref);
    gtk_widget_set_valign(logo,GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(logo,"MSO-19.2 for Linux — independent mixed-signal instrument software");
    return logo;
}

static GtkWidget *small_label(const char *text)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_widget_add_css_class(l,"dim-label");
    return l;
}

/* Style only the instrument sidebar; do not globally restyle GTK widgets
 * or the user's configurable oscilloscope palette. */
static void install_control_panel_style(GtkWidget *window)
{
    static gboolean installed=FALSE;
    if(installed) return;
    static const char css[]=
        "box.mso-control-section {"
        " background-color: #303338; border: 2px solid #82909e;"
        " border-radius: 5px; }"
        "box.mso-control-section.mso-horizontal { border-color: #658eaa; }"
        "box.mso-control-section.mso-trigger { border-color: #ad9064; }"
        "box.mso-control-section.mso-vertical { border-color: #709c83; }"
        "label.mso-control-heading {"
        " background-color: #495561; color: #f2f5f8;"
        " font-size: 1.08em; font-weight: 800;"
        " padding: 4px 6px; border-radius: 2px 2px 0px 0px; }"
        ".mso-horizontal label.mso-control-heading { background-color: #2c4f68; }"
        ".mso-trigger label.mso-control-heading { background-color: #644e31; }"
        ".mso-vertical label.mso-control-heading { background-color: #305641; }"
        "label.mso-control-caption { color: #eff3f8; font-weight: 500; opacity: 1; }"
        "scale.mso-control-slider trough { min-width: 6px; background-color: #171d24; }"
        "scale.mso-control-slider slider {"
        " min-width: 14px; min-height: 14px; background-image: none;"
        " background-color: #b9c8d3; border: 1px solid #e8f0f5; border-radius: 8px; }"
        ".mso-horizontal scale.mso-control-slider highlight { background-color: #658eaa; }"
        ".mso-trigger scale.mso-control-slider highlight { background-color: #ad9064; }"
        ".mso-vertical scale.mso-control-slider highlight { background-color: #709c83; }"
        "scale.mso-control-slider:disabled slider { background-color: #555c63; border-color: #707981; }"
        "scale.mso-control-slider:disabled highlight { background-color: #50565d; }"
        "paned.mso-control-split > separator {"
        " min-width: 9px; background-image: none; background-color: #4c565f;"
        " border-radius: 3px; }"
        "paned.mso-control-split > separator:hover,"
        "paned.mso-control-split > separator:active,"
        "paned.mso-control-split > separator:focus { background-color: #8798a7; }";
    GtkCssProvider *provider=gtk_css_provider_new();
    gtk_css_provider_load_from_data(provider,css,-1);
    gtk_style_context_add_provider_for_display(gtk_widget_get_display(window),
        GTK_STYLE_PROVIDER(provider),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
    installed=TRUE;
}

/* Bold full-width header plus a contrasting outline, with the original controls
 * reparented into the body. No changes to instrument callbacks or settings. */
static GtkWidget *control_section(GtkWidget *panel,const char *title,const char *color_class)
{
    GtkWidget *section=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
    gtk_widget_add_css_class(section,"mso-control-section");
    gtk_widget_add_css_class(section,color_class);
    GtkWidget *heading=gtk_label_new(title);
    gtk_widget_add_css_class(heading,"mso-control-heading");
    gtk_label_set_xalign(GTK_LABEL(heading),0);
    gtk_widget_set_hexpand(heading,TRUE);
    gtk_box_append(GTK_BOX(section),heading);
    GtkWidget *content=gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_set_margin_start(content,2);
    gtk_widget_set_margin_end(content,2);
    gtk_widget_set_margin_top(content,3);
    gtk_widget_set_margin_bottom(content,3);
    gtk_box_append(GTK_BOX(section),content);
    gtk_box_append(GTK_BOX(panel),section);
    return content;
}

/* Dropdowns remain the authoritative stepped controls. A slider simply
 * selects the same existing choice; programmatic changes (including restore,
 * incompatible manual clocks and Autosetup) update the slider in return. */
static void slider_choice_changed(GtkRange *range,gpointer data)
{
    GtkDropDown *choice=GTK_DROP_DOWN(data);
    guint index=(guint)lround(gtk_range_get_value(range));
    if(gtk_drop_down_get_selected(choice)!=index)
        gtk_drop_down_set_selected(choice,index);
    if(gtk_range_get_value(range)!=(double)index)
        gtk_range_set_value(range,index);
}

static void choice_slider_changed(GObject *object,GParamSpec *pspec,gpointer data)
{
    (void)pspec;
    GtkRange *range=GTK_RANGE(data);
    guint index=gtk_drop_down_get_selected(GTK_DROP_DOWN(object));
    if(index!=GTK_INVALID_LIST_POSITION && gtk_range_get_value(range)!=(double)index)
        gtk_range_set_value(range,index);
}

static void control_slider_style(GtkWidget *slider,const char *label,const char *tooltip)
{
    gtk_widget_add_css_class(slider,"mso-control-slider");
    gtk_scale_set_draw_value(GTK_SCALE(slider),FALSE);
    /* Native vertical GTK scales otherwise increase downwards. */
    gtk_range_set_inverted(GTK_RANGE(slider),TRUE);
    gtk_widget_set_size_request(slider,24,-1);
    gtk_widget_set_vexpand(slider,TRUE);
    gtk_widget_set_valign(slider,GTK_ALIGN_FILL);
    gtk_widget_set_tooltip_text(slider,tooltip);
    gtk_accessible_update_property(GTK_ACCESSIBLE(slider),
                                   GTK_ACCESSIBLE_PROPERTY_LABEL,label,-1);
}

static GtkWidget *stepped_slider(GtkWidget *choice,unsigned count,
                                 const char *label,const char *tooltip)
{
    GtkWidget *slider=gtk_scale_new_with_range(GTK_ORIENTATION_VERTICAL,0,count-1,1);
    gtk_scale_set_digits(GTK_SCALE(slider),0);
    control_slider_style(slider,label,tooltip);
    gtk_range_set_round_digits(GTK_RANGE(slider),0);
    for(unsigned i=0;i<count;i++)
        gtk_scale_add_mark(GTK_SCALE(slider),i,GTK_POS_LEFT,NULL);
    gtk_range_set_value(GTK_RANGE(slider),gtk_drop_down_get_selected(GTK_DROP_DOWN(choice)));
    /* Weak object connections avoid stale callbacks on window destruction. */
    g_signal_connect_object(slider,"value-changed",G_CALLBACK(slider_choice_changed),choice,0);
    g_signal_connect_object(choice,"notify::selected",G_CALLBACK(choice_slider_changed),slider,0);
    return slider;
}

/* The trigger slider shares the calibrated spin-button adjustment itself:
 * probe/calibration updates, cursor drags, text entry and Autosetup are
 * synchronized automatically, without a second trigger state or register path. */
static GtkWidget *trigger_slider(GtkWidget *spin)
{
    GtkWidget *slider=gtk_scale_new(GTK_ORIENTATION_VERTICAL,
                                   gtk_spin_button_get_adjustment(GTK_SPIN_BUTTON(spin)));
    gtk_scale_set_digits(GTK_SCALE(slider),2);
    control_slider_style(slider,"Trigger level (V)",
                         "Raise or lower the analog trigger voltage; use the voltage entry for fine adjustment");
    gtk_range_set_round_digits(GTK_RANGE(slider),2);
    gtk_scale_add_mark(GTK_SCALE(slider),0,GTK_POS_LEFT,NULL);
    return slider;
}

/* A slim slider column uses each section's already-existing height.
 * Keep numerical controls in their original order on the other side. */
static GtkWidget *control_section_slider(GtkWidget *panel,const char *title,
                                         const char *color_class,GtkWidget *slider)
{
    GtkWidget *body=control_section(panel,title,color_class);
    GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
    GtkWidget *controls=gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_set_hexpand(controls,TRUE);
    gtk_box_append(GTK_BOX(body),row);
    gtk_box_append(GTK_BOX(row),controls);
    gtk_box_append(GTK_BOX(row),slider);
    return controls;
}

static gboolean close_requested(GtkWindow *window, gpointer data)
{
    (void)window;
    App *a=data;
    if(a->setup_window) gtk_window_destroy(a->setup_window);
    if(a->spi_window) gtk_window_destroy(a->spi_window);
    if(a->i2c_window) gtk_window_destroy(a->i2c_window);
    gtk_spin_button_update(GTK_SPIN_BUTTON(a->trigger));
    gtk_spin_button_update(GTK_SPIN_BUTTON(a->vertical));
    if (a->settings_timer) {g_source_remove(a->settings_timer); a->settings_timer=0;}
    save_settings_now(a);
    g_atomic_int_set(&a->stop_requested,1);
    if (a->tick) {g_source_remove(a->tick); a->tick=0;}
    if (a->arrow_timer) {g_source_remove(a->arrow_timer);a->arrow_timer=0;}
    if (a->thread) {g_thread_join(a->thread); a->thread=NULL;}
    a->auto_search=FALSE;
    a->survey_token=0;
    a->body_split=NULL;
    a->window=NULL;
    return FALSE;
}

static void setup_changed(void *data)
{
    App *a=data;
    refresh_metrics(a);
    refresh_cursor_readout(a);
    gtk_widget_queue_draw(a->plot);
    queue_settings_save(a);
}
static void setup_clicked(GtkButton *button,gpointer data)
{
    (void)button;
    App *a=data;
    if(!a->setup_window) {
        char device[160]="No instrument selected";
        guint i=gtk_drop_down_get_selected(GTK_DROP_DOWN(a->device));
        if(i<a->device_count) g_snprintf(device,sizeof device,"Selected instrument: model %u, rev %u, S/N %06u",
            a->devices[i].model,a->devices[i].revision,a->devices[i].serial_number);
        a->setup_window=scope_setup_new(GTK_WINDOW(a->window),&a->settings,device,setup_changed,a);
        g_object_add_weak_pointer(G_OBJECT(a->setup_window),(gpointer *)&a->setup_window);
    }
    gtk_window_present(a->setup_window);
}

static void spi_changed(void *data)
{
    queue_settings_save(data);
}
static void spi_clicked(GtkButton *button,gpointer data)
{
    (void)button;
    App *a=data;
    if(!a->spi_window) {
        a->spi_window=scope_spi_new(GTK_WINDOW(a->window),&a->settings,spi_changed,a);
        g_object_add_weak_pointer(G_OBJECT(a->spi_window),(gpointer *)&a->spi_window);
        scope_spi_record(a->spi_window,a->visible.samples,a->visible_rate,a->visible.sequence);
    }
    gtk_window_present(a->spi_window);
}

static void i2c_clicked(GtkButton *button,gpointer data)
{
    (void)button;
    App *a=data;
    if(!a->i2c_window) {
        a->i2c_window=scope_i2c_new(GTK_WINDOW(a->window),&a->settings,spi_changed,a);
        g_object_add_weak_pointer(G_OBJECT(a->i2c_window),(gpointer *)&a->i2c_window);
        scope_i2c_record(a->i2c_window,a->visible.samples,a->visible_rate,a->visible.sequence);
    }
    gtk_window_present(a->i2c_window);
}

static void activate(GtkApplication *application, gpointer data)
{
    App *a=data;
    if (a->window) {gtk_window_present(GTK_WINDOW(a->window)); return;}
    a->application=application;
    a->window=gtk_application_window_new(application);
    gtk_window_set_icon_name(GTK_WINDOW(a->window),"org.mso19.Scope");
    gtk_window_set_title(GTK_WINDOW(a->window),"MSO-19.2 for Linux " MSO19_VERSION " — Mixed Signal Instrument");
    GtkSettings *theme=gtk_settings_get_default();
    if(theme) g_object_set(theme,"gtk-application-prefer-dark-theme",TRUE,NULL);
    install_control_panel_style(a->window);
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
    gtk_box_append(GTK_BOX(toolbar),instrument_logo());
    const char *initial[]={"No MSO-19.2 found",NULL};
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
    GtkWidget *body=gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    a->body_split=GTK_PANED(body);
    gtk_widget_add_css_class(body,"mso-control-split");
    gtk_paned_set_wide_handle(a->body_split,TRUE);
    GtkWidget *left=gtk_box_new(GTK_ORIENTATION_VERTICAL,10);
    GtkWidget *view_area=gtk_box_new(GTK_ORIENTATION_VERTICAL,6);
    GtkWidget *scroller=gtk_scrolled_window_new();
    /* At intentionally narrow widths keep all controls accessible rather than
     * clipping their text. The horizontal overlay appears only when needed. */
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(scroller),TRUE);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(scroller),TRUE);
    gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(scroller),190);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller),left);
    gtk_widget_set_hexpand(scroller,FALSE);
    gtk_widget_set_size_request(left,190,-1);
    /* Keep the last control clear of an active horizontal overlay thumb. */
    gtk_widget_set_margin_bottom(left,14);
    gtk_paned_set_start_child(a->body_split,scroller);
    gtk_paned_set_end_child(a->body_split,view_area);
    /* Keep the chosen sidebar width on ordinary window resizes. Enforce
     * both children's minimum sizes, especially the existing plot minimum. */
    gtk_paned_set_resize_start_child(a->body_split,FALSE);
    gtk_paned_set_resize_end_child(a->body_split,TRUE);
    gtk_paned_set_shrink_start_child(a->body_split,FALSE);
    gtk_paned_set_shrink_end_child(a->body_split,FALSE);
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
    a->zero=zero;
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
    gtk_widget_set_tooltip_text(a->mode,"Trigger mode. Normal and Single wait for a hardware trigger without forcing");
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
    gtk_widget_set_tooltip_text(a->digital_pattern,"8 bits, D7 left to D0 right; 0 low, 1 high, X don't care. Changes apply while running.");
    gtk_box_append(GTK_BOX(digital_row),a->digital_pattern);
    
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
                        "20 ms/div","50 ms/div","100 ms/div","200 ms/div","500 ms/div","1 s/div",NULL};
    a->timebase=gtk_drop_down_new_from_strings(times);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->timebase),(guint)MIN(a->settings.timebase,16));
    gtk_widget_set_tooltip_text(a->timebase,"Standard time/div automatically selects a sample rate that fills the screen. Full record retains the selected rate. Up to 1 s/div.");
    gtk_box_append(GTK_BOX(timing),trigger_source_label);
    gtk_box_append(GTK_BOX(timing),a->trigger_source);
    gtk_box_append(GTK_BOX(timing),small_label("Time"));
    gtk_box_append(GTK_BOX(timing),a->timebase);
    const char *rates[]={"Auto","10 kS/s (est.)","25 kS/s (est.)","50 kS/s (est.)","100 kS/s (approx.)",
                        "250 kS/s (approx.)","500 kS/s","1 MS/s (approx.)",
                        "5 kS/s (est.)","2.5 kS/s (est.)","1 kS/s (est.)","500 S/s (est.)","250 S/s (est.)","100 S/s (est.)",NULL};
    a->rate=gtk_drop_down_new_from_strings(rates);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->rate),(guint)a->settings.rate);
    /* Repair incompatible saved pairs from earlier releases. Prefer the
     * user's standard timebase when restoring, instead of silently zooming. */
    if(gtk_drop_down_get_selected(GTK_DROP_DOWN(a->rate))!=0 &&
            !waveform_timebase_fits(sample_rate(a),time_per_div(a)))
        gtk_drop_down_set_selected(GTK_DROP_DOWN(a->rate),0);
    gtk_widget_set_tooltip_text(a->rate,"Auto fills the requested timebase. A manual rate too fast for it selects Full record.");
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
    gtk_widget_set_tooltip_text(a->cursor_readout,"Cursor positions, horizontal cursor voltages, and A minus B; reference and units in Setup");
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
        a->view_buttons[i]=b;
        g_object_set_data(G_OBJECT(b),"view",GINT_TO_POINTER(i));
        if (first) gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(b),GTK_TOGGLE_BUTTON(first));
        else first=b;
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(b),i==a->view_mode);
        g_signal_connect(b,"toggled",G_CALLBACK(view_toggled),a);
        gtk_box_append(GTK_BOX(toolbar),b);
    }
    GtkWidget *setup=gtk_button_new_with_label("Setup");
    gtk_box_append(GTK_BOX(toolbar),setup);
    GtkWidget *spi=gtk_button_new_with_label("SPI");
    gtk_widget_set_tooltip_text(spi,"Decode SPI from the captured digital samples");
    gtk_box_append(GTK_BOX(toolbar),spi);
    g_signal_connect(spi,"clicked",G_CALLBACK(spi_clicked),a);
    GtkWidget *i2c=gtk_button_new_with_label("I²C");
    gtk_widget_set_tooltip_text(i2c,"Decode I²C from the captured digital samples");
    gtk_box_append(GTK_BOX(toolbar),i2c);
    g_signal_connect(i2c,"clicked",G_CALLBACK(i2c_clicked),a);
    a->autosetup=gtk_button_new_with_label("Autosetup");
    gtk_widget_set_tooltip_text(a->autosetup,"Find a periodic signal and automatically choose display and trigger settings");
    gtk_widget_set_sensitive(a->autosetup,FALSE);
    gtk_box_append(GTK_BOX(toolbar),a->autosetup);
    g_signal_connect(a->autosetup,"clicked",G_CALLBACK(autosetup_clicked),a);
    /* Keep the existing controls at their usual height beside the larger badge. */
    for(GtkWidget *w=gtk_widget_get_first_child(toolbar);w;w=gtk_widget_get_next_sibling(w))
        gtk_widget_set_valign(w,GTK_ALIGN_CENTER);
    g_signal_connect(setup,"clicked",G_CALLBACK(setup_clicked),a);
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
    g_signal_connect(a->rate,"notify::selected",G_CALLBACK(horizontal_changed),a);
    g_signal_connect(a->timebase,"notify::selected",G_CALLBACK(horizontal_changed),a);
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
        GtkWidget *panel=gtk_box_new(GTK_ORIENTATION_VERTICAL,9);
        a->time_slider=stepped_slider(a->timebase,AUTOSETUP_TIMEBASE_COUNT,"Time/div",
            "Up: longer time per division; down: shorter. Bottom detent: Full record. Standard settings select Auto sample rate.");
        a->scale_slider=stepped_slider(a->scale,AUTOSETUP_SCALE_COUNT,"V/div",
            "Up: more volts per division; down: greater display sensitivity");
        a->trigger_slider=trigger_slider(a->trigger);
        GtkWidget *group=control_section(panel,"RUN / CURSORS","mso-acquisition");
        GtkWidget *go=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
        gtk_box_set_homogeneous(GTK_BOX(go),TRUE);
        GtkWidget *buttons[]={a->run,a->stop};
        for (int i=0;i<2;i++) {
            g_object_ref(buttons[i]);
            gtk_box_remove(GTK_BOX(toolbar),buttons[i]);
            gtk_box_append(GTK_BOX(go),buttons[i]);
            g_object_unref(buttons[i]);
        }
        gtk_box_append(GTK_BOX(group),go);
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
        gtk_box_append(GTK_BOX(group),arrows);
        struct { const char *title,*color_class,*caption; GtkWidget *w; } items[]={
            {NULL,NULL,NULL,a->mode},
            {"HORIZONTAL","mso-horizontal","Time/div",a->timebase},
            {NULL,NULL,"Sample rate",a->rate},
            {NULL,NULL,NULL,a->rate_hint},
            {NULL,NULL,"Position",a->position},
            {"TRIGGER","mso-trigger",NULL,a->trigger_source},
            {NULL,NULL,NULL,a->edge},
            {NULL,NULL,"Level (V)",a->trigger},
            {NULL,NULL,NULL,a->position_before},
            {NULL,NULL,NULL,a->stabilize},
            {NULL,NULL,"Digital D7..D0",a->digital_pattern},
            {"VERTICAL","mso-vertical","V/div",a->scale},
            {NULL,NULL,"View center (V)",a->vertical},
            {NULL,NULL,NULL,zero},
            {NULL,NULL,"Probe",a->probe},
            {NULL,NULL,NULL,a->coupling},
            {NULL,NULL,NULL,a->range_hint},
        };
        for (guint i=0;i<G_N_ELEMENTS(items);i++) {
            if (items[i].title) {
                GtkWidget *rail=items[i].w==a->timebase?a->time_slider:
                                items[i].w==a->trigger_source?a->trigger_slider:
                                items[i].w==a->scale?a->scale_slider:NULL;
                group=rail?control_section_slider(panel,items[i].title,items[i].color_class,rail):
                           control_section(panel,items[i].title,items[i].color_class);
            }
            GtkWidget *w=items[i].w, *old=gtk_widget_get_parent(w);
            g_object_ref(w);
            gtk_box_remove(GTK_BOX(old),w);
            if (items[i].caption) {
                GtkWidget *caption=gtk_label_new(items[i].caption);
                gtk_widget_add_css_class(caption,"mso-control-caption");
                gtk_box_append(GTK_BOX(group),caption);
            }
            gtk_box_append(GTK_BOX(group),w);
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
        gtk_widget_remove_css_class(a->range_hint,"dim-label");
        gtk_widget_add_css_class(a->range_hint,"mso-control-caption");
        gtk_widget_set_visible(a->rate_hint,FALSE); /* Actual div is labelled on plot. */
    }
    rescan(NULL,a);
    /* Apply physical voltage values only after probe and instrument calibration
     * establish the legal spin-button ranges. */
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->trigger),a->settings.trigger_cv/100.0);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->vertical),a->settings.center_cv/100.0);
    refresh_voltage_controls(a);
    refresh_time_controls(a);
    g_atomic_int_set(&a->requested_mode,a->settings.trigger_mode);
    request_trigger(a);
    /* Measure after regrouping and restoring the controls, using their
     * natural width unless a previous divider position is available. */
    int control_min=0,control_natural=0;
    gtk_widget_measure(scroller,GTK_ORIENTATION_HORIZONTAL,-1,&control_min,&control_natural,NULL,NULL);
    gtk_paned_set_position(a->body_split,MAX(control_min,a->settings.control_width?
                           a->settings.control_width:control_natural));
    g_signal_connect(a->body_split,"notify::position",G_CALLBACK(control_width_changed),a);
    a->restoring=FALSE;
    refresh_metrics(a);
    refresh_cursor_readout(a);
    a->tick=g_timeout_add(33,update_ui,a);
    gtk_window_present(GTK_WINDOW(a->window));
}

int main(int argc, char **argv)
{
    App a={0};
    g_printerr("MSO-19.2 for Linux %s, GTK %u.%u.%u\n",MSO19_VERSION,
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
