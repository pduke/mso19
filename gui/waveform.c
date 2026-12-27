/*
 * MSO-19 for Linux
 * gui/waveform.c - Waveform processing and measurements
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

#include "waveform.h"
#include <math.h>

double waveform_voltage(unsigned raw, unsigned vbit_raw, unsigned probe)
{
    return (512.0 - raw) * (vbit_raw / 10000000.0) * probe;
}

/* Returns -1 for invalid / out-of-range voltage, otherwise nearest ADC code. */
int waveform_trigger_raw(double volts, unsigned vbit_raw, unsigned probe, unsigned *raw)
{
    if (!vbit_raw || !probe || !raw) return -1;
    double code = 512.0 - volts / ((vbit_raw / 10000000.0) * probe);
    if (!(code >= 0 && code <= 1023)) return -1;
    *raw = (unsigned)(code + 0.5);
    return 0;
}

double waveform_time_us(size_t index, unsigned sample_rate)
{
    return sample_rate ? 1000000.0 * index / sample_rate : 0.0;
}

double waveform_y_fraction(double volts, double center_volts, double volts_per_div)
{
    return 0.5 - (volts-center_volts)/(8.0*volts_per_div);
}

double waveform_axis_voltage(unsigned division, double center_volts, double volts_per_div)
{
    return center_volts + (4.0-division)*volts_per_div;
}

unsigned waveform_auto_rate(double time_div_us)
{
    /* As the vendor software does: 100 samples per division, so ten
     * divisions use 1000 of the 1024 samples. Faster settings zoom. */
    static const unsigned rates[] = {1000000, 500000, 200000, 100000, 50000, 20000, 10000, 5000, 2500, 1000, 500, 250, 100};
    if (!(time_div_us > 0)) return MSO19_DEFAULT_RATE;
    for (size_t i = 0; i < sizeof rates / sizeof *rates; ++i)
        if (rates[i] * time_div_us <= 100.0e6 * 1.000001)
            return rates[i];
    return rates[sizeof rates / sizeof *rates-1];
}

unsigned waveform_auto_rate_stable(double time_div_us)
{
    return waveform_auto_rate(time_div_us);
}

int waveform_timebase_fits(unsigned rate,double time_div_us)
{
    return rate && isfinite(time_div_us) && time_div_us>=0 &&
        time_div_us*10.0<=waveform_time_us(MSO19_SAMPLES-1,rate)+1e-6;
}

waveform_view waveform_viewport(unsigned rate, double time_div_us, double position_pct)
{
    waveform_view v;
    v.record_us = waveform_time_us(MSO19_SAMPLES-1, rate ? rate : MSO19_DEFAULT_RATE);
    /* Keep actual sample spacing and cover the plot with recorded data.
     * A pending incompatible timebase uses the held record's full extent;
     * the axis reports that actual extent, never the requested one. */
    v.span_us = time_div_us > 0 && waveform_timebase_fits(rate,time_div_us) ?
                 fmin(time_div_us*10.0,v.record_us) : v.record_us;
    if (!(position_pct >= 0)) position_pct = 0;
    if (position_pct > 100) position_pct = 100;
    /* Pan only over spare recorded samples. */
    v.start_us = (v.record_us-v.span_us)*position_pct/100.0;
    return v;
}

static double guard_margin(waveform_view view)
{
    double spare=view.record_us-view.span_us;
    if (spare<=0) return 0;
    double quarter=view.record_us/4.0;
    return spare/2.0<quarter?spare/2.0:quarter;
}

double waveform_guarded_pan_span(waveform_view view)
{
    double spare=view.record_us-view.span_us;
    return spare>0?spare-2.0*guard_margin(view):0.0;
}

waveform_view waveform_guarded_viewport(unsigned rate, double time_div_us, double position_pct)
{
    waveform_view v=waveform_viewport(rate,time_div_us,position_pct);
    if (v.span_us<v.record_us) {
        if (!(position_pct>=0)) position_pct=0;
        if (position_pct>100) position_pct=100;
        v.start_us=guard_margin(v)+waveform_guarded_pan_span(v)*position_pct/100.0;
    }
    return v;
}

int waveform_view_has_data(waveform_view view)
{
    /* Floating point tolerance at exact record boundaries. */
    return view.start_us>=-1e-6 && view.start_us+view.span_us<=view.record_us+1e-6;
}

double waveform_x_fraction(size_t index, unsigned sample_rate, waveform_view v)
{
    return (waveform_time_us(index,sample_rate) - v.start_us) / v.span_us;
}

waveform_edge waveform_find_edge(const mso19_sample samples[MSO19_SAMPLES],
                                 unsigned threshold, int falling,
                                 unsigned hysteresis, double preferred_index)
{
    waveform_edge best={0,0.0};
    if (threshold>1023 || !hysteresis || hysteresis>1023) return best;
    int sign=falling?-1:1;
    int armed=0, candidate_valid=0;
    int prev=sign*((int)threshold-(int)samples[0].analog_raw);
    double candidate=0.0, best_dist=0.0;
    if (prev<=-(int)hysteresis) armed=1;
    for (size_t i=1;i<MSO19_SAMPLES;i++) {
        int cur=sign*((int)threshold-(int)samples[i].analog_raw);
        if (cur<=-(int)hysteresis) {
            armed=1;
            candidate_valid=0;
        }
        if (armed && prev<0 && cur>=0) {
            candidate=(double)(i-1)+(double)(-prev)/(cur-prev);
            candidate_valid=1;
        }
        if (armed && candidate_valid && cur>=(int)hysteresis) {
            double dist=candidate-preferred_index;
            if (dist<0) dist=-dist;
            if (!best.found || dist<best_dist) {
                best.found=1;
                best.index=candidate;
                best_dist=dist;
            }
            /* A new edge must cross the opposite side of the
             * hysteresis band before it can be accepted. */
            armed=0;
            candidate_valid=0;
        }
        prev=cur;
    }
    return best;
}

waveform_view waveform_align_view(waveform_view view, unsigned rate, waveform_edge edge)
{
    return waveform_align_position(view, rate, edge, (MSO19_SAMPLES-1)/2.0);
}

waveform_view waveform_align_position(waveform_view view, unsigned rate,
                                      waveform_edge edge, double target)
{
    if (edge.found && rate) {
        double start=view.start_us+(edge.index-target)*1000000.0/rate;
        /* A window that fits inside the record must stay inside it,
         * or the ends of the trace blink on and off. */
        if (view.span_us<=view.record_us && waveform_view_has_data(view)) {
            double last=view.record_us-view.span_us;
            if (start<0) start=0;
            if (start>last) start=last;
        }
        view.start_us=start;
    }
    return view;
}

double waveform_cursor_time(waveform_view view, double fraction, double trigger_us)
{
    return view.start_us + view.span_us * fraction - trigger_us;
}

double waveform_cursor_voltage(double fraction, double center_volts, double volts_per_div)
{
    return center_volts + (0.5 - fraction) * 8.0 * volts_per_div;
}

unsigned waveform_cursor_position(waveform_view view, unsigned rate, double fraction)
{
    double sample = waveform_cursor_time(view, fraction, 0) * rate / 1000000.0;
    if (!(sample >= 3)) return 3;
    if (sample > 1020) return 1020;
    return (unsigned)(sample + 0.5);
}

void waveform_measure(const mso19_sample samples[MSO19_SAMPLES],
                      unsigned vbit_raw, unsigned probe, waveform_stats *s)
{
    unsigned min = 1023, max = 0, sum = 0;
    unsigned logic_or = 0, logic_and = 255;
    unsigned clip_pos = 0, clip_neg = 0;
    for (size_t i = 0; i < MSO19_SAMPLES; ++i) {
        unsigned a = samples[i].analog_raw;
        if (a < min) min = a;
        if (a > max) max = a;
        sum += a;
        clip_pos += a == 0;
        clip_neg += a == 1023;
        logic_or |= samples[i].digital;
        logic_and &= samples[i].digital;
    }
    s->min_v = waveform_voltage(max, vbit_raw, probe);
    s->max_v = waveform_voltage(min, vbit_raw, probe);
    s->mean_v = (512.0 - (double)sum / MSO19_SAMPLES) * (vbit_raw / 10000000.0) * probe;
    s->pp_v = s->max_v - s->min_v;
    s->clipped_positive = clip_pos;
    s->clipped_negative = clip_neg;
    s->logic_or = (uint8_t)logic_or;
    s->logic_and = (uint8_t)logic_and;
}

int waveform_frequency(const mso19_sample samples[MSO19_SAMPLES], unsigned rate,
                       double *hz, double *duty_pct)
{
    unsigned lo=1023, hi=0;
    for (size_t i=0;i<MSO19_SAMPLES;i++) {
        unsigned v=samples[i].analog_raw;
        if (v<lo) lo=v;
        if (v>hi) hi=v;
    }
    if (!rate || hi<lo+20) return 0; /* Too small to time reliably. */
    unsigned mid=(lo+hi)/2, hyst=(hi-lo)/10;
    /* ADC is inverted: a low code is a high voltage. */
    int state=0; size_t first=0, last=0, cycles=0, high=0, pending=0;
    for (size_t i=0;i<MSO19_SAMPLES;i++) {
        unsigned v=samples[i].analog_raw;
        if (v>mid+hyst) state=-1;
        else if (v+hyst<mid) {
            if (state<0) {
                if (first) { cycles++; high+=pending; last=i; }
                else first=last=i;
                pending=0;
            }
            state=1;
        }
        if (first && state>0) pending++;
    }
    if (!cycles) return 0;
    *hz=(double)cycles*rate/(double)(last-first);
    *duty_pct=100.0*high/(double)(last-first);
    return 1;
}

/* Interpolation is limited to the actual sample record. */
double waveform_voltage_at(const mso19_sample samples[MSO19_SAMPLES], unsigned rate,
                           unsigned vbit, unsigned probe, double time_us)
{
    double pos=time_us*rate/1e6;
    if (!rate || !vbit || !probe || !(pos>=0 && pos<=MSO19_SAMPLES-1)) return NAN;
    unsigned i=(unsigned)pos;
    double a=waveform_voltage(samples[i].analog_raw,vbit,probe);
    if(i==MSO19_SAMPLES-1) return a;
    double b=waveform_voltage(samples[i+1].analog_raw,vbit,probe);
    return a+(b-a)*(pos-i);
}

int waveform_region(const mso19_sample samples[MSO19_SAMPLES], unsigned rate,
                    unsigned vbit, unsigned probe, double start_us, double end_us,
                    waveform_report *r)
{
    *r=(waveform_report){.mean=NAN,.min=NAN,.max=NAN,.pp=NAN,.median=NAN,
                        .hz=NAN,.period_ms=NAN,.duty=NAN,.rise_ms=NAN,.fall_ms=NAN};
    if (!rate || !vbit || !probe || !isfinite(start_us) || !isfinite(end_us)) return 0;
    double first=fmin(start_us,end_us)*rate/1e6, last=fmax(start_us,end_us)*rate/1e6;
    if (last<0 || first>MSO19_SAMPLES-1) return 0;
    unsigned lo=(unsigned)ceil(fmax(0,first-1e-9));
    unsigned hi=(unsigned)floor(fmin(MSO19_SAMPLES-1,last)+1e-9);
    if(lo>hi) return 0;
    unsigned hist[1024]={0}, min=1023,max=0,sum=0,n=hi-lo+1;
    for(unsigned i=lo;i<=hi;i++) {
        unsigned raw=samples[i].analog_raw;
        if(raw>1023) return 0;
        hist[raw]++; sum+=raw;
        if(raw<min) min=raw;
        if(raw>max) max=raw;
    }
    r->min=waveform_voltage(max,vbit,probe);
    r->max=waveform_voltage(min,vbit,probe);
    r->mean=(512.0-(double)sum/n)*(vbit/1e7)*probe;
    r->pp=r->max-r->min;
    unsigned cumulative=0,m1=0,m2=0;
    for(unsigned i=0;i<1024;i++) {
        cumulative+=hist[i];
        if(cumulative>(n-1)/2) {m1=i; break;}
    }
    cumulative=0;
    for(unsigned i=0;i<1024;i++) {
        cumulative+=hist[i];
        if(cumulative>n/2) {m2=i; break;}
    }
    r->median=(waveform_voltage(m1,vbit,probe)+waveform_voltage(m2,vbit,probe))/2;
    if(max-min<20 || min==0 || max==1023 || n<4) return 1;
    /* Positive-going normalized voltage. Schmitt state requires traversal
     * of 40%–60% before confirming a transition. */
    double mid=(min+max)/2.0, hyst=(max-min)*.1;
    int state=0; double rise=-1, fall=-1, first_rise=-1,last_rise=-1, high_sum=0;
    unsigned complete=0;
    double up_start=-1,down_start=-1,up_sum=0,down_sum=0;
    unsigned ups=0,downs=0;
    r->counts_valid=1;
    double p=max-samples[lo].analog_raw, amp=max-min;
    if(samples[lo].analog_raw>=mid+hyst) state=-1;
    else if(samples[lo].analog_raw<=mid-hyst) state=1;
    for(unsigned i=lo+1;i<=hi;i++) {
        double q=max-samples[i].analog_raw;
        if(p<=amp*.1 && q>amp*.1) up_start=i-1+(amp*.1-p)/(q-p);
        if(p>=amp*.9 && q<amp*.9) down_start=i-1+(amp*.9-p)/(q-p);
        if(p<amp*.9 && q>=amp*.9 && up_start>=0) {
            double t=i-1+(amp*.9-p)/(q-p)-up_start;
            if(t>=1) {up_sum+=t;ups++;}
            up_start=-1;
        }
        if(p>amp*.1 && q<=amp*.1 && down_start>=0) {
            double t=i-1+(amp*.1-p)/(q-p)-down_start;
            if(t>=1) {down_sum+=t;downs++;}
            down_start=-1;
        }
        if(q<amp*.1) up_start=-1;
        if(q>amp*.9) down_start=-1;
        p=q;
        unsigned raw=samples[i].analog_raw;
        if(raw>=mid+hyst) {
            if(state==1 && rise>=0) {
                fall=i;
                if(fall-rise>=2) r->pulses++;
                else r->counts_valid=0;
            }
            state=-1;
        } else if(raw<=mid-hyst) {
            if(state==-1) {
                if(first_rise<0) first_rise=i;
                if(rise>=0 && fall>rise && fall-rise>=2 && i-fall>=2) {
                    r->cycles++;
                    high_sum+=fall-rise;
                    last_rise=i;
                    if(complete==0) first_rise=rise;
                    complete++;
                } else if(rise>=0) {
                    /* Reject a region with unresolved high or low intervals. */
                    r->counts_valid=0;
                }
                rise=i; fall=-1;
            }
            state=1;
        }
    }
    if(r->counts_valid && complete && last_rise>first_rise) {
        r->hz=complete*rate/(last_rise-first_rise);
        r->period_ms=1000/r->hz;
        r->duty=100*high_sum/(last_rise-first_rise);
    }
    if(ups) r->rise_ms=up_sum/ups*1000/rate;
    if(downs) r->fall_ms=down_sum/downs*1000/rate;
    return 1;
}

size_t waveform_intervals(const mso19_sample samples[MSO19_SAMPLES], unsigned bit,
                          int inverted, waveform_interval out[MSO19_SAMPLES])
{
    if(bit>=8) return 0;
    unsigned start=0; size_t n=0;
    int previous=((samples[0].digital>>bit)&1u)^!!inverted;
    for(unsigned i=1;i<MSO19_SAMPLES;i++) {
        int current=((samples[i].digital>>bit)&1u)^!!inverted;
        if(current==previous) continue;
        if(start) {
            out[n++]=(waveform_interval){start,i,0,previous};
            if(n>=2) out[n-2].next=i;
        }
        start=i; previous=current;
    }
    return n;
}
