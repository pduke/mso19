/*
 * MSO-19 for Linux
 * gui/i2c_window.c - Live sampled I2C decode viewer
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */
#include "i2c_window.h"
#include "i2c.h"
#include <string.h>

typedef struct {
    scope_settings *settings;
    void (*changed)(void *);
    void *data;
    GtkWidget *scl,*sda,*summary,*view,*scroll;
    mso19_sample samples[MSO19_SAMPLES];
    guint64 sequence;
    unsigned rate;
    i2c_result result;
} I2cWindow;

static void render(I2cWindow *w)
{
    i2c_config c={w->settings->i2c_scl,w->settings->i2c_sda};
    const char *error=i2c_config_error(&c);
    GtkTextBuffer *buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->view));
    if (error || !w->sequence || !w->rate) {
        gtk_label_set_text(GTK_LABEL(w->summary),error?error:"No captured record yet — press Run on the instrument.");
        gtk_text_buffer_set_text(buf,"",-1);
        return;
    }
    i2c_result *r=&w->result;
    if (i2c_decode(w->samples,MSO19_SAMPLES,&c,r)<0) return;
    unsigned bytes=0,partial=0,nacks=0,uncertain=0;
    for (size_t i=0;i<r->count;i++) {
        const i2c_event *e=&r->events[i];
        if (e->ack>=0) {
            bytes++;
            if (e->ack) nacks++;
            if (e->flags&I2C_TIMING) uncertain++;
        }
        if (e->kind==I2C_PARTIAL) partial++;
    }
    GString *status=g_string_new(NULL);
    g_string_append_printf(status,"Frame %8" G_GUINT64_FORMAT "  |  %9u S/s nominal\n"
                           "Transactions: %4u   Repeated START: %4u   STOP: %4u\n"
                           "Bytes: %4u   NACK: %4u   Partial: %4u   Timing uncertain: %4u",
                           w->sequence,w->rate,r->transactions,r->restarts,r->stops,
                           bytes,nacks,partial,uncertain);
    if (!r->transactions)
        g_string_append(status,"\nNo START observed — no framed bytes");
    else if (r->end_open)
        g_string_append(status,"\nCapture ends before STOP");
    else
        g_string_append(status,"\nNo open transaction at capture end");
    if (r->initial_not_idle || r->unframed_edges)
        g_string_append_printf(status," | Before START: %zu unframed clocks ignored",r->unframed_edges);
    g_string_append_printf(status,"\nSampling-edge concerns: %zu   Short half-cycles: %zu",
        r->rising_changes,r->short_half_cycles);
    if (r->falling_changes)
        g_string_append_printf(status,"  |  Falling-edge changes: %zu (advisory)",r->falling_changes);
    g_string_append(status,"\n");
    if (r->min_cycle_samples)
        g_string_append_printf(status,"Min clock: %zu samples/cycle%s",
            r->min_cycle_samples,r->min_cycle_samples<10?" — low margin (aim for 10+)":"");
    else g_string_append(status,"Clock resolution not established");
    if (r->min_half_samples)
        g_string_append_printf(status,"  |  Min half-cycle: %zu samples",r->min_half_samples);
    gtk_label_set_text(GTK_LABEL(w->summary),status->str);
    g_string_free(status,TRUE);

    GString *rows=g_string_new("  Txn    Sample    Time (µs)   Event           Value       R/W    ACK     Status\n"
                              "-------------------------------------------------------------------------------------\n");
    for (size_t i=0;i<r->count;i++) {
        const i2c_event *e=&r->events[i];
        const char *event="",*rw="--",*ack=e->ack<0?"--":e->ack?"NACK":"ACK";
        char value[24]="--",txn[16]="--";
        if (e->transaction) g_snprintf(txn,sizeof txn,"%u",e->transaction);
        switch (e->kind) {
        case I2C_START: event="START";break;
        case I2C_RESTART: event="REPEATED START";break;
        case I2C_STOP: event="STOP";break;
        case I2C_ADDRESS:
            event="7-bit address";rw=e->value&1?"Read":"Write";
            g_snprintf(value,sizeof value,"0x%02X",(unsigned)e->value>>1);
            break;
        case I2C_ADDR10_PREFIX:
            event="10-bit prefix";rw=e->value&1?"Read":"Write";
            g_snprintf(value,sizeof value,"0x%02X",(unsigned)e->value);
            break;
        case I2C_DATA:
            event="Data";g_snprintf(value,sizeof value,"0x%02X",(unsigned)e->value);break;
        case I2C_PARTIAL:
            event="Partial";
            g_snprintf(value,sizeof value,"0x%0*X (%ub)",(int)((e->bits+3)/4),(unsigned)e->value,e->bits);
            break;
        }
        g_string_append_printf(rows,"%5s %9zu %12.3f   %-15s %-11s %-6s %-7s %s%s%s%s%s\n",
            txn,e->first,1e6*(double)e->first/w->rate,event,value,rw,ack,
            e->flags?"":"OK",
            e->flags&I2C_TRUNCATED?"partial ":"",
            e->flags&I2C_UNFRAMED?"unframed ":"",
            e->flags&I2C_TIMING?"timing? ":"",
            e->flags&I2C_ADDR10?"10-bit raw":"");
    }
    GtkAdjustment *v=gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(w->scroll));
    GtkAdjustment *h=gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(w->scroll));
    double y=gtk_adjustment_get_value(v),x=gtk_adjustment_get_value(h);
    gtk_text_buffer_set_text(buf,rows->str,-1);
    gtk_adjustment_set_value(v,y);gtk_adjustment_set_value(h,x);
    g_string_free(rows,TRUE);
}
static void selected(GObject *obj,GParamSpec *pspec,gpointer data)
{
    (void)obj;(void)pspec;
    I2cWindow *w=data;
    w->settings->i2c_scl=(int)gtk_drop_down_get_selected(GTK_DROP_DOWN(w->scl));
    w->settings->i2c_sda=(int)gtk_drop_down_get_selected(GTK_DROP_DOWN(w->sda));
    render(w);
    if (w->changed) w->changed(w->data);
}
static GtkWidget *field(GtkGrid *grid,int col,const char *label,int value)
{
    static const char *const pins[]={"D0","D1","D2","D3","D4","D5","D6","D7",NULL};
    GtkWidget *l=gtk_label_new(label);
    gtk_label_set_xalign(GTK_LABEL(l),0);
    GtkWidget *input=gtk_drop_down_new_from_strings(pins);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(input),(guint)value);
    gtk_grid_attach(grid,l,col,0,1,1);
    gtk_grid_attach(grid,input,col,1,1,1);
    gtk_widget_set_hexpand(input,TRUE);
    return input;
}
GtkWindow *scope_i2c_new(GtkWindow *parent,scope_settings *settings,
                         void (*changed)(void *),void *data)
{
    I2cWindow *w=g_new0(I2cWindow,1);
    w->settings=settings;w->changed=changed;w->data=data;
    GtkWindow *win=GTK_WINDOW(gtk_window_new());
    g_object_set_data_full(G_OBJECT(win),"scope-i2c",w,g_free);
    gtk_window_set_title(win,"MSO-19.2 — I²C Decoder");
    gtk_window_set_default_size(win,940,500);
    gtk_window_set_transient_for(win,parent);
    gtk_window_set_destroy_with_parent(win,TRUE);
    GtkWidget *outer=gtk_box_new(GTK_ORIENTATION_VERTICAL,10);
    gtk_widget_set_margin_start(outer,12);gtk_widget_set_margin_end(outer,12);
    gtk_widget_set_margin_top(outer,12);gtk_widget_set_margin_bottom(outer,12);
    gtk_window_set_child(win,outer);
    GtkWidget *grid=gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid),10);
    gtk_grid_set_row_spacing(GTK_GRID(grid),4);
    gtk_box_append(GTK_BOX(outer),grid);
    w->scl=field(GTK_GRID(grid),0,"SCL",settings->i2c_scl);
    w->sda=field(GTK_GRID(grid),1,"SDA",settings->i2c_sda);
    GtkWidget *hint=gtk_label_new("Raw D0–D7 • entire capture • time from first sample\n7-bit addresses; 10-bit prefixes raw. OK means no observed sampling-edge/framing warning; check sampling margin.");
    gtk_label_set_xalign(GTK_LABEL(hint),0);
    gtk_label_set_wrap(GTK_LABEL(hint),TRUE);
    gtk_box_append(GTK_BOX(outer),hint);
    w->summary=gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(w->summary),0);
    gtk_label_set_wrap(GTK_LABEL(w->summary),TRUE);
    gtk_box_append(GTK_BOX(outer),w->summary);
    w->scroll=gtk_scrolled_window_new();
    gtk_widget_set_vexpand(w->scroll,TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(w->scroll),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
    w->view=gtk_text_view_new();
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(w->view),TRUE);
    gtk_text_view_set_editable(GTK_TEXT_VIEW(w->view),FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(w->view),FALSE);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(w->view),8);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(w->view),8);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(w->view),GTK_WRAP_NONE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(w->scroll),w->view);
    gtk_box_append(GTK_BOX(outer),w->scroll);
    g_signal_connect(w->scl,"notify::selected",G_CALLBACK(selected),w);
    g_signal_connect(w->sda,"notify::selected",G_CALLBACK(selected),w);
    render(w);
    return win;
}
void scope_i2c_record(GtkWindow *win,const mso19_sample *samples,unsigned rate,guint64 sequence)
{
    if (!win) return;
    I2cWindow *w=g_object_get_data(G_OBJECT(win),"scope-i2c");
    if (!w) return;
    w->sequence=sequence;w->rate=rate;
    if (samples && sequence) memcpy(w->samples,samples,sizeof w->samples);
    render(w);
}
