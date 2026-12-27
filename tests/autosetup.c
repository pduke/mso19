/*
 * MSO-19 for Linux
 * tests/autosetup.c - Synthetic autosetup planner tests
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */
#include "autosetup.h"
#include "waveform.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static mso19_sample samples[MSO19_SAMPLES];
static const unsigned vbit=42963;

static void signal(unsigned rate,double hz,unsigned mid,unsigned amp,int shape,unsigned bit)
{
    for(unsigned i=0;i<MSO19_SAMPLES;i++) {
        double phase=i*hz/rate+.137;
        phase-=floor(phase);
        double x=shape==0?1-4*fabs(phase-.5):
                 shape==1?(phase<.5?1:-1):sin(phase*6.283185307179586);
        samples[i].analog_raw=(unsigned)lround(mid-amp*x);
        samples[i].digital=bit<8 && phase<.5?1u<<bit:0;
    }
}

static void check_plan(const autosetup_plan *p,double hz)
{
    assert(p->rate==waveform_auto_rate(autosetup_timebase_us[p->timebase]));
    assert(waveform_timebase_fits(p->rate,autosetup_timebase_us[p->timebase]));
    assert(fabs(p->hz-hz)<hz*.04);
    assert(p->rate/p->hz>=12);
    assert(autosetup_timebase_us[p->timebase]*10*p->hz/1e6>=2);
}

int main(void)
{
    autosetup_plan p;
    /* Real bench-like triangle: 3.3 Vpp at 10x, offset above ground. */
    signal(20000,250,474,38,0,0);
    assert(autosetup_analyze(samples,20000,vbit,10,AUTOSETUP_MSO,&p));
    assert(!p.digital && p.adjust_vertical);
    check_plan(&p,250);
    assert(p.timebase==8 && p.rate==50000 && p.scale==7);
    assert(fabs(p.center_v-1.63)<.02 && fabs(p.level_v-p.center_v)<.001);
    assert(p.raw_trigger==474);
    signal(p.rate,250,474,38,0,0);
    assert(autosetup_verify(samples,p.rate,vbit,10,&p));
    signal(p.rate,310,474,38,0,0);
    assert(!autosetup_verify(samples,p.rate,vbit,10,&p));
    signal(p.rate,250,474,20,0,0);
    assert(!autosetup_verify(samples,p.rate,vbit,10,&p));

    /* At 1x physical factor, identical samples represent 1/10 voltage. */
    signal(20000,250,474,38,1,8);
    assert(autosetup_analyze(samples,20000,vbit,1,AUTOSETUP_ANALOG,&p));
    assert(p.scale==4 && fabs(p.center_v-.16)<.01);
    signal(p.rate,250,474,38,1,8);
    assert(autosetup_verify(samples,p.rate,vbit,1,&p));

    /* Negative-biased sine and slow waveform. */
    signal(1000,10,650,90,2,8);
    assert(autosetup_analyze(samples,1000,vbit,1,AUTOSETUP_ANALOG,&p));
    assert(p.center_v<0 && p.level_v<0);
    check_plan(&p,10);
    signal(p.rate,10,650,90,2,8);
    assert(autosetup_verify(samples,p.rate,vbit,1,&p));
    signal(100,.5,512,100,0,8);
    assert(autosetup_analyze(samples,100,vbit,1,AUTOSETUP_ANALOG,&p));
    check_plan(&p,.5);
    assert(p.timebase==16);
    signal(p.rate,.5,512,100,0,8);
    assert(autosetup_verify(samples,p.rate,vbit,1,&p));

    /* Digital-only and MSO fallback when the analog channel is flat. */
    signal(20000,250,512,0,0,3);
    assert(!autosetup_analyze(samples,20000,vbit,1,AUTOSETUP_ANALOG,&p));
    assert(autosetup_analyze(samples,20000,vbit,1,AUTOSETUP_MSO,&p));
    assert(p.digital && p.channel==3 && !p.adjust_vertical);
    check_plan(&p,250);
    signal(p.rate,250,512,0,0,3);
    assert(autosetup_verify(samples,p.rate,vbit,1,&p));
    signal(p.rate,250,512,0,0,2);
    assert(!autosetup_verify(samples,p.rate,vbit,1,&p));
    signal(20000,250,512,100,0,7);
    assert(autosetup_analyze(samples,20000,vbit,1,AUTOSETUP_DIGITAL,&p));
    assert(p.digital && p.channel==7);

    /* Regression: the MSO analog waveform can be off-screen even when a
     * periodic D0 trigger is valid. Fit the accepted analog record without
     * touching the digital trigger plan or requiring analog periodicity. */
    /* A phase shift can make digital's full periods detectable first. */
    for(unsigned i=0;i<MSO19_SAMPLES;i++) {
        double phase=i/400.0+.55;
        phase-=floor(phase);
        samples[i].analog_raw=(unsigned)lround(476-38*(1-4*fabs(phase-.5)));
        samples[i].digital=((i+399)%400)<200?1:0;
    }
    assert(autosetup_analyze(samples,100000,vbit,10,AUTOSETUP_MSO,&p));
    assert(p.digital && p.channel==0 && !p.adjust_vertical);
    unsigned trigger=p.raw_trigger, timebase=p.timebase, rate=p.rate;
    double hz=p.hz, level=p.level_v;
    signal(rate,250,476,38,0,0);
    assert(autosetup_verify(samples,rate,vbit,10,&p));
    assert(autosetup_fit_analog_display(samples,vbit,10,&p));
    assert(p.adjust_vertical && p.scale==7 && fabs(p.center_v-1.55)<.02);
    assert(p.digital && p.channel==0 && p.raw_trigger==trigger &&
           p.timebase==timebase && p.rate==rate && p.hz==hz && p.level_v==level);
    /* Screenshot's 4.57 V center: old waveform below the screen; new
     * center brings it up. A center below the signal moves it down. */
    double mid=waveform_voltage(476,vbit,10);
    assert(waveform_y_fraction(mid,4.57,1)>.8);
    assert(waveform_y_fraction(mid,-1.5,1)<.2);
    assert(fabs(waveform_y_fraction(mid,p.center_v,1)-.5)<.003);
    /* Negative bias and nonperiodic analog still get a sensible fit. */
    for(unsigned i=0;i<MSO19_SAMPLES;i++) samples[i].analog_raw=650+i/10;
    assert(autosetup_fit_analog_display(samples,vbit,1,&p));
    assert(p.center_v<0);
    autosetup_plan saved=p;
    signal(rate,250,512,0,0,0);
    assert(!autosetup_fit_analog_display(samples,vbit,1,&p));
    assert(p.scale==saved.scale && p.center_v==saved.center_v);
    signal(rate,250,512,512,1,0);
    assert(!autosetup_fit_analog_display(samples,vbit,1,&p));

    /* DC, all-low/high, clipping, under-resolved, too few cycles and noise. */
    signal(20000,250,512,0,0,8);
    assert(!autosetup_analyze(samples,20000,vbit,1,AUTOSETUP_MSO,&p));
    for(unsigned i=0;i<MSO19_SAMPLES;i++) samples[i].digital=255;
    assert(!autosetup_analyze(samples,20000,vbit,1,AUTOSETUP_MSO,&p));
    signal(20000,250,512,512,1,8);
    assert(!autosetup_analyze(samples,20000,vbit,1,AUTOSETUP_ANALOG,&p));
    signal(20000,2500,512,100,1,0);
    assert(!autosetup_analyze(samples,20000,vbit,1,AUTOSETUP_MSO,&p));
    signal(500000,250,512,100,0,0);
    assert(!autosetup_analyze(samples,500000,vbit,1,AUTOSETUP_MSO,&p));
    unsigned random=123;
    for(unsigned i=0;i<MSO19_SAMPLES;i++) {
        random=random*1664525u+1013904223u;
        samples[i].analog_raw=400+(random>>24);
        samples[i].digital=(uint8_t)(random>>16);
    }
    assert(!autosetup_analyze(samples,20000,vbit,1,AUTOSETUP_MSO,&p));
    printf("PASS: autosetup triangle, square, sine, offset, 1x/10x, slow, digital, fresh-frame verification, bidirectional MSO centering, DC, clipping, undersampling and noise rejection\n");
    return 0;
}
