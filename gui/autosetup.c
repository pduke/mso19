/*
 * MSO-19 for Linux
 * gui/autosetup.c - Periodic signal detection and display-scale planning
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */
#include "autosetup.h"
#include "waveform.h"
#include <math.h>
#include <limits.h>

const double autosetup_timebase_us[AUTOSETUP_TIMEBASE_COUNT] =
    {0,10,20,50,100,200,500,1000,2000,5000,10000,20000,50000,100000,200000,500000,1000000};
const double autosetup_scale_v[AUTOSETUP_SCALE_COUNT] =
    {.005,.01,.02,.05,.1,.2,.5,1,2,5,10,20};
/* Fast to slow; existing supported clocks only. The lowest clock covers
 * 10.23 s and is normally needed only for slow/no-signal searches. */
const unsigned autosetup_search_rates[] = {1000000,500000,100000,20000,5000,1000,250,100};
const size_t autosetup_search_count=sizeof autosetup_search_rates/sizeof *autosetup_search_rates;

typedef struct {
    unsigned min, max, last_rise, last_transition, periods;
    unsigned shortest, longest;
    double sum;
    int state, have_rise, have_transition, unresolved;
} Periods;

static void period_state(Periods *p,unsigned i,int state)
{
    if(!state || state==p->state) return;
    if(p->state) {
        if(p->have_transition && i-p->last_transition<2) p->unresolved=1;
        p->last_transition=i;
        p->have_transition=1;
        if(state>0) {
            if(p->have_rise) {
                unsigned n=i-p->last_rise;
                if(n<p->shortest) p->shortest=n;
                if(n>p->longest) p->longest=n;
                p->sum+=n; p->periods++;
            }
            p->last_rise=i;
            p->have_rise=1;
        }
    }
    p->state=state;
}

static double periodic_hz(Periods *p,unsigned rate)
{
    if(p->unresolved || p->periods<2 || p->shortest<12) return 0;
    double mean=p->sum/p->periods;
    /* Require repeatable periods, not just some threshold crossings. */
    if(p->longest-p->shortest>fmax(2.0,mean*.15)) return 0;
    return rate/mean;
}

static int analog_bounds(const mso19_sample *s,Periods *p)
{
    *p=(Periods){.min=1023,.shortest=UINT_MAX};
    for(unsigned i=0;i<MSO19_SAMPLES;i++) {
        unsigned raw=s[i].analog_raw;
        if(raw>1023) return 0;
        if(raw<p->min) p->min=raw;
        if(raw>p->max) p->max=raw;
    }
    /* Reject rail clipping, DC and small excursions below useful ADC resolution. */
    return p->min!=0 && p->max!=1023 && p->max-p->min>=16;
}

static int analog_period(const mso19_sample *s,unsigned rate,Periods *p,double *hz)
{
    if(!analog_bounds(s,p)) return 0;
    double mid=(p->min+p->max)*.5, hyst=fmax(3.0,(p->max-p->min)*.12);
    for(unsigned i=0;i<MSO19_SAMPLES;i++) {
        unsigned raw=s[i].analog_raw;
        int state=raw<=mid-hyst?1:raw>=mid+hyst?-1:0;
        period_state(p,i,state);
    }
    *hz=periodic_hz(p,rate);
    return *hz>0;
}

static double digital_period(const mso19_sample *s,unsigned rate,unsigned bit)
{
    Periods p={.shortest=UINT_MAX};
    for(unsigned i=0;i<MSO19_SAMPLES;i++)
        period_state(&p,i,(s[i].digital&(1u<<bit))?1:-1);
    return periodic_hz(&p,rate);
}

static int choose_timebase(double hz,autosetup_plan *plan)
{
    double best=HUGE_VAL;
    for(unsigned i=1;i<AUTOSETUP_TIMEBASE_COUNT;i++) {
        double div=autosetup_timebase_us[i];
        unsigned rate=waveform_auto_rate(div);
        double cycles=div*10*hz/1e6;
        if(rate/hz<12 || cycles<2 || !waveform_timebase_fits(rate,div)) continue;
        /* Aim at four periods on the screen. Standard 1/2/5 choices mean
         * the actual display often contains three to six periods. */
        double score=fabs(log(cycles/4));
        if(score<best) {
            plan->timebase=i;
            plan->rate=rate;
            best=score;
        }
    }
    return isfinite(best);
}

static int display_fit(Periods p,unsigned vbit,unsigned probe,autosetup_plan *plan)
{
    double lo=waveform_voltage(p.max,vbit,probe),hi=waveform_voltage(p.min,vbit,probe);
    /* Match the spin-button/persistent centivolt resolution. */
    double center=round((lo+hi)*50)/100;
    for(unsigned i=0;i<AUTOSETUP_SCALE_COUNT;i++) {
        if(fmax(center-lo,hi-center)>3*autosetup_scale_v[i]) continue;
        plan->scale=i;
        plan->center_v=center;
        plan->min_v=lo;plan->max_v=hi;
        plan->adjust_vertical=1;
        return 1;
    }
    return 0;
}

static int analog_display(Periods p,unsigned vbit,unsigned probe,autosetup_plan *plan)
{
    if(!display_fit(p,vbit,probe,plan)) return 0;
    unsigned raw;
    if(waveform_trigger_raw(plan->center_v,vbit,probe,&raw)<0 ||
       raw<=p.min+3 || raw>=p.max-3) return 0;
    plan->raw_trigger=raw;
    plan->level_v=plan->center_v;
    return 1;
}

int autosetup_fit_analog_display(const mso19_sample samples[MSO19_SAMPLES],
                                unsigned vbit,unsigned probe,autosetup_plan *plan)
{
    if(!samples || !vbit || !probe || !plan) return 0;
    Periods p;
    autosetup_plan display={0};
    if(!analog_bounds(samples,&p) || !display_fit(p,vbit,probe,&display)) return 0;
    /* Independent of the chosen trigger. In particular, a digital pattern
     * must not inherit a raw ADC trigger word or an inactive voltage level. */
    plan->scale=display.scale;
    plan->center_v=display.center_v;
    plan->adjust_vertical=1;
    return 1;
}

int autosetup_analyze(const mso19_sample samples[MSO19_SAMPLES],unsigned rate,unsigned vbit,
                      unsigned probe,autosetup_view view,autosetup_plan *plan)
{
    if(!samples || !rate || !vbit || !probe || !plan) return 0;
    *plan=(autosetup_plan){0};
    if(view!=AUTOSETUP_DIGITAL) {
        Periods p;
        if(analog_period(samples,rate,&p,&plan->hz) &&
           analog_display(p,vbit,probe,plan) && choose_timebase(plan->hz,plan)) return 1;
        if(view==AUTOSETUP_ANALOG) return 0;
    }
    /* D0 first, then D1..D7; only an independently periodic raw bit is
     * a suitable digital trigger candidate. */
    for(unsigned bit=0;bit<8;bit++) {
        double hz=digital_period(samples,rate,bit);
        if(hz<=0) continue;
        *plan=(autosetup_plan){.digital=1,.channel=bit,.hz=hz,.raw_trigger=512};
        if(choose_timebase(hz,plan)) return 1;
    }
    return 0;
}

int autosetup_verify(const mso19_sample samples[MSO19_SAMPLES],unsigned rate,unsigned vbit,
                     unsigned probe,const autosetup_plan *plan)
{
    if(!samples || !plan || !rate || rate!=plan->rate || !vbit || !probe || plan->hz<=0)
        return 0;
    double hz;
    if(plan->digital) {
        if(plan->channel>7) return 0;
        hz=digital_period(samples,rate,plan->channel);
    } else {
        Periods p;
        if(!analog_period(samples,rate,&p,&hz)) return 0;
        if(plan->raw_trigger<=p.min+3 || plan->raw_trigger>=p.max-3) return 0;
        double lo=waveform_voltage(p.max,vbit,probe),hi=waveform_voltage(p.min,vbit,probe);
        double pp=plan->max_v-plan->min_v;
        if(pp<=0 || hi-lo<pp*.7 || hi-lo>pp*1.3 || plan->scale>=AUTOSETUP_SCALE_COUNT ||
           fmax(plan->center_v-lo,hi-plan->center_v)>4*autosetup_scale_v[plan->scale]) return 0;
    }
    return fabs(hz-plan->hz)<=plan->hz*.15;
}
