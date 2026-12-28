/*
 * MSO-19 for Linux
 * gui/spi_window.c - Live sampled SPI decode viewer
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */
#include "spi_window.h"
#include "spi.h"
#include <inttypes.h>
#include <string.h>

typedef struct {
    scope_settings *settings;
    void (*changed)(void *);
    void *data;
    GtkWidget *choice[7], *bits, *summary, *view, *scroll;
    mso19_sample samples[MSO19_SAMPLES];
    guint64 sequence;
    unsigned rate;
    spi_result result;
} SpiWindow;

static void render(SpiWindow *w)
{
    scope_settings *s=w->settings;
    spi_config c={s->spi_clock,s->spi_mosi,s->spi_miso,s->spi_cs,
                  s->spi_mode,s->spi_bits,s->spi_lsb,s->spi_cs_high};
    const char *error=spi_config_error(&c);
    GtkTextBuffer *buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->view));
    if (error || !w->sequence || !w->rate) {
        gtk_label_set_text(GTK_LABEL(w->summary),error?error:"No captured record yet — press Run on the instrument.");
        gtk_text_buffer_set_text(buf,"",-1);
        return;
    }
    spi_result *r=&w->result;
    if (spi_decode(w->samples,MSO19_SAMPLES,&c,r)<0) return;
    unsigned complete=0,questionable=0,partial=0;
    for (size_t i=0;i<r->count;i++) {
        unsigned f=r->words[i].flags;
        if (!f) complete++;
        if (f&(SPI_UNALIGNED|SPI_TIMING)) questionable++;
        if (f&SPI_PARTIAL) partial++;
    }
    GString *status=g_string_new(NULL);
    g_string_append_printf(status,"Frame %8" G_GUINT64_FORMAT "  |  %9u S/s nominal\n"
                           "Complete: %4u   Partial: %4u   Uncertain: %4u",
                           w->sequence,w->rate,complete,partial,questionable);
    const char *framing=c.cs==SPI_UNUSED?"No CS: alignment unknown":
        r->start_open?(r->end_open?"CS active at both capture boundaries":"CS active at capture start"):
        r->end_open?"CS active at capture end":"CS inactive at capture boundaries";
    g_string_append_printf(status,"\n%s",framing);
    if (!r->count)
        g_string_append(status,r->transactions?" — no sampling edges":" — no selected interval");
    g_string_append_printf(status,"\n%s",
        r->timing_transactions?"Timing? Increase sample rate / check mode and wiring":
        "No observed timing warning");
    if (r->min_half_samples)
        g_string_append_printf(status,"  |  Min half-cycle: %zu samples",r->min_half_samples);
    gtk_label_set_text(GTK_LABEL(w->summary),status->str);
    g_string_free(status,TRUE);
    GString *rows=g_string_new("  Txn    Sample    Time (µs)   Bits    MOSI        MISO        Status\n"
                              "--------------------------------------------------------------------------\n");
    for (size_t i=0;i<r->count;i++) {
        const spi_word *p=&r->words[i];
        char mo[16]="--",mi[16]="--";
        int digits=(int)(p->bits+3)/4;
        if (c.mosi!=SPI_UNUSED) g_snprintf(mo,sizeof mo,"0x%0*" PRIX32,digits,p->mosi);
        if (c.miso!=SPI_UNUSED) g_snprintf(mi,sizeof mi,"0x%0*" PRIX32,digits,p->miso);
        g_string_append_printf(rows,"%5u %9zu %12.3f %6u    %-10s  %-10s  %s%s%s%s\n",
            p->transaction,p->first,1e6*(double)p->first/w->rate,p->bits,mo,mi,
            !p->flags?"OK":"",
            p->flags&SPI_PARTIAL?"partial ":"",
            p->flags&SPI_UNALIGNED?"unaligned ":"",
            p->flags&SPI_TIMING?"timing?":"");
    }
    GtkAdjustment *v=gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(w->scroll));
    GtkAdjustment *h=gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(w->scroll));
    double y=gtk_adjustment_get_value(v),x=gtk_adjustment_get_value(h);
    gtk_text_buffer_set_text(buf,rows->str,-1);
    gtk_adjustment_set_value(v,y);
    gtk_adjustment_set_value(h,x);
    g_string_free(rows,TRUE);
}
static void controls_changed(SpiWindow *w)
{
    scope_settings *s=w->settings;
    int *values[]={&s->spi_clock,&s->spi_mosi,&s->spi_miso,&s->spi_cs,
                   &s->spi_mode,&s->spi_lsb,&s->spi_cs_high};
    for (unsigned i=0;i<7;i++)
        *values[i]=(int)gtk_drop_down_get_selected(GTK_DROP_DOWN(w->choice[i]));
    s->spi_bits=gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(w->bits));
    render(w);
    if (w->changed) w->changed(w->data);
}
static void selected(GObject *obj,GParamSpec *pspec,gpointer data)
{
    (void)obj;(void)pspec;
    controls_changed(data);
}
static void bits_changed(GtkSpinButton *spin,gpointer data)
{
    (void)spin;
    controls_changed(data);
}
static GtkWidget *field(GtkGrid *grid,int col,int row,const char *label,GtkWidget *input)
{
    GtkWidget *l=gtk_label_new(label);
    gtk_label_set_xalign(GTK_LABEL(l),0);
    gtk_grid_attach(grid,l,col,row,1,1);
    gtk_grid_attach(grid,input,col,row+1,1,1);
    gtk_widget_set_hexpand(input,TRUE);
    return input;
}
GtkWindow *scope_spi_new(GtkWindow *parent,scope_settings *settings,
                        void (*changed)(void *),void *data)
{
    SpiWindow *w=g_new0(SpiWindow,1);
    w->settings=settings; w->changed=changed; w->data=data;
    GtkWindow *win=GTK_WINDOW(gtk_window_new());
    g_object_set_data_full(G_OBJECT(win),"scope-spi",w,g_free);
    gtk_window_set_title(win,"MSO-19.2 — SPI Decoder");
    gtk_window_set_default_size(win,830,480);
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
    static const char *const clock[]={"D0","D1","D2","D3","D4","D5","D6","D7",NULL};
    static const char *const optional[]={"D0","D1","D2","D3","D4","D5","D6","D7","None",NULL};
    static const char *const modes[]={"0 — rising, idle low","1 — falling, idle low","2 — falling, idle high","3 — rising, idle high",NULL};
    static const char *const order[]={"MSB first","LSB first",NULL};
    static const char *const polarity[]={"Active low","Active high",NULL};
    const char *const *lists[]={clock,optional,optional,optional,modes,order,polarity};
    const char *labels[]={"SCLK","MOSI","MISO","Chip select","SPI mode","Bit order","CS polarity"};
    int values[]={settings->spi_clock,settings->spi_mosi,settings->spi_miso,settings->spi_cs,
                  settings->spi_mode,settings->spi_lsb,settings->spi_cs_high};
    for (unsigned i=0;i<7;i++) {
        w->choice[i]=field(GTK_GRID(grid),i<4?(int)i:(int)i-4,i<4?0:2,
                          labels[i],gtk_drop_down_new_from_strings(lists[i]));
        gtk_drop_down_set_selected(GTK_DROP_DOWN(w->choice[i]),(guint)values[i]);
    }
    w->bits=field(GTK_GRID(grid),3,2,"Bits per word",gtk_spin_button_new_with_range(1,32,1));
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(w->bits),settings->spi_bits);
    GtkWidget *hint=gtk_label_new("Raw D0–D7 • entire capture • time from first sample\nAim for at least 10 samples per SPI clock cycle; OK means no observed framing or timing warning.");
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
    for (unsigned i=0;i<7;i++)
        g_signal_connect(w->choice[i],"notify::selected",G_CALLBACK(selected),w);
    g_signal_connect(w->bits,"value-changed",G_CALLBACK(bits_changed),w);
    render(w);
    return win;
}
void scope_spi_record(GtkWindow *win,const mso19_sample *s,unsigned rate,guint64 sequence)
{
    if (!win) return;
    SpiWindow *w=g_object_get_data(G_OBJECT(win),"scope-spi");
    if (!w) return;
    w->sequence=sequence;
    w->rate=rate;
    if (s && sequence) memcpy(w->samples,s,sizeof w->samples);
    render(w);
}
