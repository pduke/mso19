/*
 * MSO-19 for Linux
 * tests/settings.c - Settings persistence tests
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

#define _POSIX_C_SOURCE 200809L
#include "settings.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int main(void)
{
    char dir[]="/tmp/mso19-settings-XXXXXX";
    assert(mkdtemp(dir));
    char path[256];
    snprintf(path,sizeof path,"%s/settings.conf",dir);
    scope_settings s,t;
    assert(scope_settings_load(path,&s)<0 && errno==ENOENT);
    assert(s.probe==0 && s.scale==6 && s.position==50 && s.timebase==5 && s.stabilize==1);
    s.probe=1; s.scale=7; s.edge=1; s.timebase=17; s.rate=13;
    s.trigger_cv=186; s.center_cv=-165; s.position=27;
    s.stabilize=0; s.width=1234; s.height=950; s.maximized=1;
    strcpy(s.serial,"4296334450360000799");
    s.trigger_source=1; s.trigger_mode=2; s.trigger_pre=3;
    s.coupling=1; s.view_mode=2; s.trigger_sample=1020; s.dc_trigger_cv=160;
    s.cursor_ax=1100; s.cursor_bx=9000; s.cursor_ay=3000; s.cursor_by=8000; s.cursor_pick=1;
    strcpy(s.digital_pattern,"X01XX0X1");
    assert(scope_settings_save(path,&s)==0);
    struct stat st;
    assert(stat(path,&st)==0 && (st.st_mode&0777)==0600);
    assert(scope_settings_load(path,&t)==0);
    assert(t.probe==1 && t.scale==7 && t.edge==1 && t.timebase==17 && t.rate==13);
    assert(t.trigger_cv==186 && t.center_cv==-165 && t.position==27);
    assert(t.stabilize==0 && t.width==1234 && t.height==950 && t.maximized==1);
    assert(!strcmp(t.serial,s.serial));
    assert(t.trigger_source==1 && t.trigger_mode==2 && t.trigger_pre==3);
    assert(!strcmp(t.digital_pattern,"X01XX0X1"));
    assert(t.coupling==1 && t.view_mode==2 && t.trigger_sample==1020 && t.dc_trigger_cv==160);
    assert(t.cursor_ax==1100 && t.cursor_bx==9000 && t.cursor_ay==3000 && t.cursor_by==8000 && t.cursor_pick==1);
    s.trigger_cv=-271; s.position=64;
    assert(scope_settings_save(path,&s)==0);
    assert(scope_settings_load(path,&t)==0 && t.trigger_cv==-271 && t.position==64);
    FILE *f=fopen(path,"w");
    assert(f);
    fputs("version=1\nprobe=2\nscale=abc\nedge=1\nrate=99\ncenter_cv=-99\nposition=101\nserial=bad\nwidth=999999999999999999999999\nunknown=5\n",f);
    assert(fclose(f)==0);
    assert(scope_settings_load(path,&t)==0);
    assert(t.probe==0 && t.scale==6 && t.edge==1 && t.rate==0 && t.center_cv==-99);
    assert(t.position==50 && t.stabilize==1 && !t.serial[0] && t.width==1080);
    assert(!t.coupling && !t.view_mode && !t.trigger_sample && t.cursor_ax==3000 && t.cursor_by==7500);
    f=fopen(path,"w"); assert(f); fputs("version=7\nprobe=1\n",f); assert(fclose(f)==0);
    assert(scope_settings_load(path,&t)<0 && errno==EINVAL && t.probe==0);
    assert(unlink(path)==0 && rmdir(dir)==0);
    puts("PASS: settings defaults, all fields round-trip, overwrite, malformed fields, unknown version and private file");
}
