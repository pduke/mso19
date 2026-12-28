/*
 * MSO-19 for Linux
 * gui/setup.c - Live GTK4 setup preferences
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */
#include "setup.h"
#include "mso19.h"
#include <string.h>

typedef struct {
    scope_settings *s;
    void (*changed)(void *);
    void *data;
    GtkWidget *colors[COLOR_COUNT], *styles[COLOR_COUNT], *widths[COLOR_COUNT];
    GtkWidget *names[8];
    GtkWindow *window;
} Setup;

static void notify_changed(Setup *x) { x->changed(x->data); }
static GtkWidget *label(const char *text)
{
    GtkWidget *w=gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(w),0);
    return w;
}
static void note(GtkWidget *box,const char *text)
{
    GtkWidget *w=label(text);
    gtk_label_set_wrap(GTK_LABEL(w),TRUE);
    gtk_widget_add_css_class(w,"dim-label");
    gtk_box_append(GTK_BOX(box),w);
}
static GtkWidget *page(GtkNotebook *book,const char *title)
{
    GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,10);
    gtk_widget_set_margin_top(box,14); gtk_widget_set_margin_bottom(box,14);
    gtk_widget_set_margin_start(box,16); gtk_widget_set_margin_end(box,16);
    GtkWidget *scroll=gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll),box);
    gtk_notebook_append_page(book,scroll,gtk_label_new(title));
    return box;
}
static void selection_changed(GObject *o,GParamSpec *pspec,gpointer data)
{
    (void)pspec;
    Setup *x=data;
    int *field=g_object_get_data(o,"field");
    guint i=gtk_drop_down_get_selected(GTK_DROP_DOWN(o));
    if (i!=GTK_INVALID_LIST_POSITION) { *field=(int)i; notify_changed(x); }
}
static GtkWidget *dropdown(Setup *x,int *field,const char *const *choices)
{
    GtkWidget *w=gtk_drop_down_new_from_strings(choices);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(w),*field);
    g_object_set_data(G_OBJECT(w),"field",field);
    g_signal_connect(w,"notify::selected",G_CALLBACK(selection_changed),x);
    return w;
}
static void check_changed(GtkCheckButton *button,gpointer data)
{
    Setup *x=data;
    int *field=g_object_get_data(G_OBJECT(button),"field");
    int mask=GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button),"mask"));
    if (gtk_check_button_get_active(button)) *field|=mask;
    else *field&=~mask;
    notify_changed(x);
}
static GtkWidget *check(Setup *x,const char *title,int *field,int mask)
{
    GtkWidget *w=gtk_check_button_new_with_label(title);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(w),(*field&mask)!=0);
    g_object_set_data(G_OBJECT(w),"field",field);
    g_object_set_data(G_OBJECT(w),"mask",GINT_TO_POINTER(mask));
    g_signal_connect(w,"toggled",G_CALLBACK(check_changed),x);
    return w;
}
static void row(GtkWidget *box,const char *title,GtkWidget *control)
{
    GtkWidget *r=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,12);
    GtkWidget *l=label(title);
    gtk_widget_set_hexpand(l,TRUE);
    gtk_box_append(GTK_BOX(r),l); gtk_box_append(GTK_BOX(r),control);
    gtk_box_append(GTK_BOX(box),r);
}
static GdkRGBA rgba(int c)
{
    return (GdkRGBA){((c>>16)&255)/255.f,((c>>8)&255)/255.f,(c&255)/255.f,1};
}
static void color_changed(GtkColorButton *button,gpointer data)
{
    Setup *x=data;
    int i=GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button),"index"));
    GdkRGBA c;
    gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(button),&c);
    x->s->color[i]=((int)(c.red*255+.5)<<16)|((int)(c.green*255+.5)<<8)|(int)(c.blue*255+.5);
    notify_changed(x);
}
static void width_changed(GtkSpinButton *w,gpointer data)
{
    Setup *x=data;
    int *field=g_object_get_data(G_OBJECT(w),"field");
    *field=gtk_spin_button_get_value_as_int(w);
    notify_changed(x);
}
static void reset_colors(GtkButton *button,gpointer data)
{
    (void)button;
    Setup *x=data;
    scope_settings d; scope_settings_defaults(&d);
    for (int i=0;i<COLOR_COUNT;i++) {
        x->s->color[i]=d.color[i];
        GdkRGBA c=rgba(d.color[i]);
        gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(x->colors[i]),&c);
        x->s->style[i]=d.style[i]; x->s->width_px[i]=d.width_px[i];
        if(x->styles[i]) gtk_drop_down_set_selected(GTK_DROP_DOWN(x->styles[i]),d.style[i]);
        if(x->widths[i]) gtk_spin_button_set_value(GTK_SPIN_BUTTON(x->widths[i]),d.width_px[i]);
    }
    notify_changed(x);
}
static void colors_page(Setup *x,GtkWidget *box)
{
    const char *titles[COLOR_COUNT]={"Analog","D0","D1","D2","D3","D4","D5","D6","D7",
        "Background","Grid","Text","Cursor A","Cursor B","Trigger time","Trigger voltage"};
    const char *styles[]={"Solid","Dashed","Dotted",NULL};
    GtkWidget *grid=gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid),14);
    gtk_grid_set_row_spacing(GTK_GRID(grid),5);
    gtk_grid_attach(GTK_GRID(grid),label("Element"),0,0,1,1);
    gtk_grid_attach(GTK_GRID(grid),label("Color"),1,0,1,1);
    gtk_grid_attach(GTK_GRID(grid),label("Line style"),2,0,1,1);
    gtk_grid_attach(GTK_GRID(grid),label("Width (px)"),3,0,1,1);
    for (int i=0;i<COLOR_COUNT;i++) {
        GtkWidget *l=label(titles[i]); gtk_widget_set_hexpand(l,TRUE);
        gtk_grid_attach(GTK_GRID(grid),l,0,i+1,1,1);
        GdkRGBA c=rgba(x->s->color[i]);
        GtkWidget *b=gtk_color_button_new_with_rgba(&c);
        x->colors[i]=b;
        gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(b),FALSE);
        g_object_set_data(G_OBJECT(b),"index",GINT_TO_POINTER(i));
        g_signal_connect(b,"color-set",G_CALLBACK(color_changed),x);
        gtk_grid_attach(GTK_GRID(grid),b,1,i+1,1,1);
        if(i==COLOR_BACKGROUND || i==COLOR_TEXT) continue;
        x->styles[i]=dropdown(x,&x->s->style[i],styles);
        gtk_grid_attach(GTK_GRID(grid),x->styles[i],2,i+1,1,1);
        GtkWidget *width=gtk_spin_button_new_with_range(1,4,1);
        x->widths[i]=width;
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(width),x->s->width_px[i]);
        g_object_set_data(G_OBJECT(width),"field",&x->s->width_px[i]);
        g_signal_connect(width,"value-changed",G_CALLBACK(width_changed),x);
        gtk_grid_attach(GTK_GRID(grid),width,3,i+1,1,1);
    }
    gtk_box_append(GTK_BOX(box),grid);
    GtkWidget *reset=gtk_button_new_with_label("Reset colors and lines");
    g_signal_connect(reset,"clicked",G_CALLBACK(reset_colors),x);
    gtk_box_append(GTK_BOX(box),reset);
}
static void channel_changed(GtkEditable *e,gpointer data)
{
    Setup *x=data;
    int i=GPOINTER_TO_INT(g_object_get_data(G_OBJECT(e),"index"));
    const char *s=gtk_editable_get_text(e);
    if (scope_channel_name_valid(s)) {
        g_strlcpy(x->s->channel_name[i],s,SCOPE_NAME_SIZE);
        gtk_widget_remove_css_class(GTK_WIDGET(e),"error");
        notify_changed(x);
    } else gtk_widget_add_css_class(GTK_WIDGET(e),"error");
}
static void reset_names(GtkButton *b,gpointer data)
{
    (void)b;
    Setup *x=data;
    for(int i=0;i<8;i++) {
        char name[8]; g_snprintf(name,sizeof name,"D%d",i);
        gtk_editable_set_text(GTK_EDITABLE(x->names[i]),name);
    }
}
static void logic_page(Setup *x,GtkWidget *box)
{
    note(box,"Aliases and inversion affect the display only. Hardware trigger patterns always use raw electrical D7…D0.");
    GtkWidget *grid=gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid),14);
    gtk_grid_set_row_spacing(GTK_GRID(grid),6);
    gtk_grid_attach(GTK_GRID(grid),label("Input"),0,0,1,1);
    gtk_grid_attach(GTK_GRID(grid),label("Display name"),1,0,1,1);
    gtk_grid_attach(GTK_GRID(grid),label("Invert"),2,0,1,1);
    for(int i=0;i<8;i++) {
        char name[8]; g_snprintf(name,sizeof name,"D%d",i);
        gtk_grid_attach(GTK_GRID(grid),label(name),0,i+1,1,1);
        GtkWidget *e=gtk_entry_new(); x->names[i]=e;
        gtk_entry_set_max_length(GTK_ENTRY(e),SCOPE_NAME_SIZE-1);
        gtk_editable_set_text(GTK_EDITABLE(e),x->s->channel_name[i]);
        gtk_widget_set_hexpand(e,TRUE);
        g_object_set_data(G_OBJECT(e),"index",GINT_TO_POINTER(i));
        g_signal_connect(e,"changed",G_CALLBACK(channel_changed),x);
        gtk_grid_attach(GTK_GRID(grid),e,1,i+1,1,1);
        gtk_grid_attach(GTK_GRID(grid),check(x,"",&x->s->invert_mask,1<<i),2,i+1,1,1);
    }
    gtk_box_append(GTK_BOX(box),grid);
    GtkWidget *reset=gtk_button_new_with_label("Reset names");
    g_signal_connect(reset,"clicked",G_CALLBACK(reset_names),x);
    gtk_box_append(GTK_BOX(box),reset);
    row(box,"Logic family",label("Vendor default (3.3 V family)"));
    note(box,"Other threshold families need hardware verification before they can be enabled. This label is not an input-voltage rating.");
    const char *modes[]={"Normal","Pulse width","Frequency (high / low)","Frequency (low / high)",NULL};
    row(box,"Annotations",dropdown(x,&x->s->digital_annotation,modes));
    note(box,"Annotations use complete recorded intervals and displayed polarity. Crowded labels are omitted.");
}
static void cursor_page(Setup *x,GtkWidget *box)
{
    note(box,"Hidden cursors keep their positions. Readouts can be selected independently.");
    const char *lines[]={"A time","B time","A voltage","B voltage","T time","T voltage"};
    for(int i=0;i<6;i++) gtk_box_append(GTK_BOX(box),check(x,lines[i],&x->s->cursor_lines,1<<i));
    gtk_box_append(GTK_BOX(box),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    const char *readouts[]={"A readout","B readout","A − B readout","Trigger voltage readout"};
    for(int i=0;i<4;i++) gtk_box_append(GTK_BOX(box),check(x,readouts[i],&x->s->cursor_readouts,1<<i));
}
static void measurement_page(Setup *x,GtkWidget *box)
{
    const char *regions[]={"Entire buffer","A–B","A–T","B–T",NULL};
    row(box,"Measurement region",dropdown(x,&x->s->measurement_region,regions));
    const char *names[MEAS_COUNT]={"Mean","Minimum","Maximum","Peak-to-peak","Frequency","Period",
        "Duty cycle","Median","Cycle count","Pulse count","Rise time","Fall time","Voltage at A","Voltage at B"};
    GtkWidget *grid=gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid),20);
    gtk_grid_set_row_spacing(GTK_GRID(grid),8);
    for(int i=0;i<MEAS_COUNT;i++)
        gtk_grid_attach(GTK_GRID(grid),check(x,names[i],&x->s->measurements,1<<i),i/7,i%7,1,1);
    gtk_box_append(GTK_BOX(box),grid);
    note(box,"Timing measurements use complete, sufficiently sampled transitions. — means unavailable. Voltage at A/B samples the trace, not the horizontal cursor voltage.");
}
static void misc_page(Setup *x,GtkWidget *box)
{
    const char *refs[]={"Trigger relative","Buffer start",NULL};
    const char *units[]={"Time","Sample index",NULL};
    row(box,"Cursor / axis reference",dropdown(x,&x->s->buffer_reference,refs));
    row(box,"Horizontal readout units",dropdown(x,&x->s->sample_axis,units));
    gtk_box_append(GTK_BOX(box),check(x,"Show sample rate",&x->s->show_rate,1));
    note(box,"The timebase still controls the physical acquisition rate. Output connector functions are deferred.");
}
static void close_clicked(GtkButton *button,gpointer data)
{
    (void)button; gtk_window_close(GTK_WINDOW(data));
}
GtkWindow *scope_setup_new(GtkWindow *parent,scope_settings *s,const char *device_info,
                           void (*changed)(void *),void *data)
{
    GtkWindow *win=GTK_WINDOW(gtk_window_new());
    Setup *x=g_new0(Setup,1); x->s=s; x->changed=changed; x->data=data; x->window=win;
    g_object_set_data_full(G_OBJECT(win),"scope-setup",x,g_free);
    gtk_window_set_title(win,"MSO-19.2 — Setup");
    gtk_window_set_transient_for(win,parent);
    gtk_window_set_destroy_with_parent(win,TRUE);
    gtk_window_set_default_size(win,720,600);
    GtkWidget *outer=gtk_box_new(GTK_ORIENTATION_VERTICAL,10);
    gtk_window_set_child(win,outer);
    GtkWidget *nb=gtk_notebook_new();
    gtk_notebook_set_scrollable(GTK_NOTEBOOK(nb),TRUE);
    gtk_widget_set_vexpand(nb,TRUE);
    gtk_box_append(GTK_BOX(outer),nb);
    GtkNotebook *book=GTK_NOTEBOOK(nb);
    colors_page(x,page(book,"Colors and Lines"));
    logic_page(x,page(book,"Logic Analyzer"));
    cursor_page(x,page(book,"Cursors"));
    measurement_page(x,page(book,"Measurements"));
    misc_page(x,page(book,"Miscellaneous"));
    GtkWidget *about=page(book,"About");
    GtkWidget *title=label("MSO-19.2 for Linux " MSO19_VERSION);
    gtk_widget_add_css_class(title,"title-1"); gtk_box_append(GTK_BOX(about),title);
    note(about,"Native GTK4 mixed-signal instrument\nCopyright © 2026 Paul Duke • MIT License\nIndependent project; not an official Link Instruments application.");
    note(about,device_info);
    GtkWidget *link=gtk_link_button_new_with_label("https://github.com/pduke/mso19","Project repository");
    gtk_widget_set_halign(link,GTK_ALIGN_START); gtk_box_append(GTK_BOX(about),link);
    GtkWidget *footer=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,12);
    gtk_widget_set_margin_start(footer,12); gtk_widget_set_margin_end(footer,12);
    gtk_widget_set_margin_bottom(footer,12);
    GtkWidget *msg=label("Changes apply immediately and are saved.");
    gtk_widget_set_hexpand(msg,TRUE); gtk_box_append(GTK_BOX(footer),msg);
    GtkWidget *done=gtk_button_new_with_label("Done");
    gtk_widget_add_css_class(done,"suggested-action");
    g_signal_connect(done,"clicked",G_CALLBACK(close_clicked),win);
    gtk_box_append(GTK_BOX(footer),done); gtk_box_append(GTK_BOX(outer),footer);
    return win;
}
