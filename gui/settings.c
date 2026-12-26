/*
 * MSO-19 for Linux
 * gui/settings.c - Persistent application settings
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

#define _POSIX_C_SOURCE 200809L
#include "settings.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Do not reorder dropdown choices without migrating this file format. */
#define FIELDS(X) \
    X(probe,0,1,0) X(scale,0,11,6) X(edge,0,1,0) \
    X(timebase,0,17,5) X(rate,0,13,0) \
    X(trigger_cv,-6000,6000,0) X(center_cv,-6000,6000,0) X(position,0,100,50) X(stabilize,0,1,1) \
    X(trigger_source,0,1,0) X(trigger_mode,0,2,0) X(trigger_pre,0,3,1) \
    X(dc_trigger_cv,-6000,6000,0) X(coupling,0,1,0) X(view_mode,0,2,0) X(trigger_sample,0,1020,0) \
    X(cursor_pick,0,1,0) X(cursor_ax,0,10000,3000) X(cursor_bx,0,10000,7000) \
    X(cursor_ay,0,10000,2500) X(cursor_by,0,10000,7500) \
    X(width,500,10000,1080) X(height,320,10000,780) X(maximized,0,1,0)

void scope_settings_defaults(scope_settings *s)
{
    memset(s,0,sizeof *s);
#define DEFAULT(field,lo,hi,def) s->field = def;
    FIELDS(DEFAULT)
#undef DEFAULT
    memcpy(s->digital_pattern,"XXXXXXX1",9);
}

static int pattern_valid(const char *s)
{
    if (strlen(s)!=8) return 0;
    int selected=0;
    for (int i=0;i<8;i++) {
        if (s[i]=='0' || s[i]=='1') selected=1;
        else if (s[i]!='X' && s[i]!='x') return 0;
    }
    return selected;
}

static int serial_valid(const char *s)
{
    return strlen(s)==19 && strspn(s,"0123456789")==19;
}

int scope_settings_load(const char *path, scope_settings *s)
{
    scope_settings defaults;
    scope_settings_defaults(&defaults);
    *s=defaults;
    FILE *f=fopen(path,"r");
    if (!f) return -1;
    char line[256];
    int version=0;
    while (fgets(line,sizeof line,f)) {
        if (!strchr(line,'\n') && !feof(f)) {
            int c;
            while ((c=fgetc(f))!=EOF && c!='\n') {}
            continue;
        }
        line[strcspn(line,"\r\n")]=0;
        char *value=strchr(line,'=');
        if (!value) continue;
        *value++=0;
        if (!strcmp(line,"digital_pattern")) {
            if (pattern_valid(value)) memcpy(s->digital_pattern,value,9);
            continue;
        }
        if (!strcmp(line,"serial")) {
            if (serial_valid(value)) memcpy(s->serial,value,20);
            continue;
        }
        char *end;
        errno=0;
        long n=strtol(value,&end,10);
        if (errno || end==value || *end) continue;
        if (!strcmp(line,"version")) version=n==1?1:0;
#define READ(field,lo,hi,def) if (!strcmp(line,#field) && n>=lo && n<=hi) s->field=(int)n;
        FIELDS(READ)
#undef READ
    }
    int failed=ferror(f);
    fclose(f);
    if (failed || version!=1) {
        *s=defaults;
        errno=failed?EIO:EINVAL;
        return -1;
    }
    return 0;
}

int scope_settings_save(const char *path, const scope_settings *s)
{
    size_t len=strlen(path)+sizeof ".XXXXXX";
    char *tmp=malloc(len);
    if (!tmp) return -1;
    snprintf(tmp,len,"%s.XXXXXX",path);
    int fd=mkstemp(tmp);
    if (fd<0) { int e=errno; free(tmp); errno=e; return -1; }
    FILE *f=fdopen(fd,"w");
    int ok=0, saved=0;
    if (f) {
        ok=fprintf(f,"version=1\nserial=%s\n",serial_valid(s->serial)?s->serial:"")>=0;
#define WRITE(field,lo,hi,def) if (ok) ok=fprintf(f,#field "=%d\n",s->field)>=0;
        FIELDS(WRITE)
#undef WRITE
        if (ok) ok=fprintf(f,"digital_pattern=%s\n",pattern_valid(s->digital_pattern)?s->digital_pattern:"XXXXXXX1")>=0;
        if (ok && fflush(f)!=0) ok=0;
        if (ok && fsync(fd)!=0) ok=0;
        if (!ok) saved=errno?errno:EIO;
        if (fclose(f)!=0 && ok) { ok=0; saved=errno; }
    } else { saved=errno; close(fd); }
    if (ok && rename(tmp,path)!=0) { ok=0; saved=errno; }
    if (!ok) unlink(tmp);
    free(tmp);
    if (!ok) errno=saved?saved:EIO;
    return ok?0:-1;
}
