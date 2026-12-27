/*
 * MSO-19 for Linux
 * tests/waveform.c - Waveform calculation tests
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

#include "waveform.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
int main(void)
{
    assert(fabs(waveform_voltage(512,42963,1)) < 1e-9);
    assert(fabs(waveform_voltage(120,42963,1)-1.6841496)<1e-8);
    assert(fabs(waveform_voltage(903,42963,1)+1.6798533)<1e-8);
    assert(fabs(waveform_voltage(120,42963,10)-16.841496)<1e-8);
    unsigned raw;
    assert(waveform_trigger_raw(0,42963,1,&raw)==0 && raw==512);
    assert(waveform_trigger_raw(1.6,42963,10,&raw)==0 && raw==475);
    assert(waveform_trigger_raw(-1.6,42963,10,&raw)==0 && raw==549);
    assert(waveform_trigger_raw(3.3,42963,1,&raw)<0);
    assert(waveform_trigger_raw(NAN,42963,1,&raw)<0);
    assert(waveform_trigger_raw(1,0,1,&raw)<0);
    assert(waveform_time_us(1023,500000)==2046.0);
    assert(waveform_time_us(1023,250000)==4092.0);
    assert(waveform_time_us(1023,1000000)==1023.0);
    assert(waveform_auto_rate(0)==500000);
    assert(waveform_auto_rate(100)==1000000);
    assert(waveform_auto_rate(200)==500000);
    assert(waveform_auto_rate(500)==200000);
    assert(waveform_auto_rate(2000)==50000);
    assert(waveform_auto_rate(10000)==10000);
    assert(waveform_auto_rate(20000)==5000);
    assert(waveform_auto_rate(100000)==1000);
    assert(waveform_auto_rate(1000000)==100);
    assert(waveform_auto_rate(2000000)==100);
    assert(waveform_view_has_data(waveform_viewport(100,1000000,50)));
    assert(!waveform_timebase_fits(100,2000000));
    assert(waveform_view_has_data(waveform_viewport(100,2000000,50)));
    assert(waveform_viewport(100,2000000,50).span_us==10230000);
    /* Reported bench regression: 250 kS/s with 5 ms/div. Keep real
     * 4.092 ms span instead of a tiny fragment on a 50 ms axis. */
    assert(!waveform_timebase_fits(250000,5000));
    assert(waveform_auto_rate(5000)==20000);
    assert(waveform_timebase_fits(20000,5000));
    assert(waveform_viewport(20000,5000,50).span_us==50000);
    waveform_view incompatible=waveform_viewport(250000,5000,50);
    assert(incompatible.span_us==4092 && incompatible.start_us==0);
    assert(waveform_x_fraction(0,250000,incompatible)==0);
    assert(waveform_x_fraction(1023,250000,incompatible)==1);
    /* Verify every available timebase and clock combination, at both
     * pan extremes, and with extreme stabilization adjustments. */
    const unsigned clocks[]={1000000,500000,250000,200000,100000,50000,25000,20000,10000,5000,2500,1000,500,250,100};
    const double times[]={0,10,20,50,100,200,500,1000,2000,5000,10000,20000,50000,100000,200000,500000,1000000};
    for(size_t t=0;t<sizeof times/sizeof *times;t++) {
        assert(waveform_timebase_fits(waveform_auto_rate(times[t]),times[t]));
        for(size_t k=0;k<sizeof clocks/sizeof *clocks;k++) for(int pan=0;pan<=100;pan+=50) {
            unsigned rate=clocks[k];
            waveform_view v=waveform_viewport(rate,times[t],pan);
            waveform_view g=waveform_guarded_viewport(rate,times[t],pan);
            assert(waveform_view_has_data(v) && waveform_view_has_data(g));
            assert(v.span_us<=v.record_us && v.span_us>0);
            for(int edge=3;edge<=1020;edge+=1017) {
                waveform_view aligned=waveform_align_position(g,rate,(waveform_edge){1,edge},503);
                assert(waveform_view_has_data(aligned));
            }
        }
    }
    assert(waveform_auto_rate_stable(0)==500000);
    assert(waveform_auto_rate_stable(10)==1000000);
    assert(waveform_auto_rate_stable(200)==500000);
    assert(waveform_auto_rate_stable(500)==200000);
    assert(waveform_auto_rate_stable(1000)==100000);
    assert(waveform_auto_rate_stable(2000)==50000);
    assert(waveform_auto_rate_stable(10000)==10000);
    /* Two alternate hardware trigger phases, e.g. a 250 Hz triangle
     * at 25 kS/s. No samples lost at either display end for any pan. */
    for (int p=0;p<=100;p+=25) {
        waveform_view guarded=waveform_guarded_viewport(25000,2000,p);
        assert(guarded.span_us==20000.0);
        assert(guarded.start_us>=10230);
        for (int shift=-50;shift<=50;shift+=100) {
            waveform_edge e={1,511.5+shift};
            waveform_view aligned=waveform_align_view(guarded,25000,e);
            assert(waveform_view_has_data(aligned));
            assert(waveform_x_fraction(0,25000,aligned)<=0);
            assert(waveform_x_fraction(1023,25000,aligned)>=1);
            assert(fabs((aligned.start_us-e.index*40.0)-(guarded.start_us-511.5*40.0))<1e-9);
        }
    }
    /* 500 us/div with a 100 kS/s record: opposite triangle phases
     * differ by 200 samples at 250 Hz. Guard both ends even when
     * panned fully in either direction. */
    for (int p=0;p<=100;p+=100) {
        waveform_view guarded=waveform_guarded_viewport(100000,500,p);
        for (int shift=-200;shift<=200;shift+=400) {
            waveform_view aligned=waveform_align_view(guarded,100000,(waveform_edge){1,511.5+shift});
            assert(waveform_view_has_data(aligned));
        }
    }
    { /* Frequency and duty on a 1 kHz square wave at 500 kS/s. */
        mso19_sample q[MSO19_SAMPLES]={{0,0}};
        for (unsigned i=0;i<MSO19_SAMPLES;i++) q[i].analog_raw=(i%500)<125?300:700;
        double hz,duty;
        assert(waveform_frequency(q,500000,&hz,&duty));
        assert(fabs(hz-1000.0)<0.01 && fabs(duty-25.0)<0.01);
    }
    /* Cursor positions are independent of the trigger reference and amplitude. */
    waveform_view cv=waveform_viewport(500000,0,50);
    double tref=cv.start_us+cv.span_us*.5;
    assert(fabs(waveform_cursor_time(cv,.5,tref))<1e-9);
    double delta=waveform_cursor_time(cv,.3,tref)-waveform_cursor_time(cv,.7,tref);
    assert(fabs(delta-(waveform_cursor_time(cv,.3,100)-waveform_cursor_time(cv,.7,100)))<1e-9);
    assert(fabs(waveform_cursor_voltage(.25,1,.5)-2)<1e-9);
    assert(fabs(waveform_cursor_voltage(.25,1,1)-3)<1e-9);
    assert(waveform_cursor_position(cv,500000,0)==3);
    assert(waveform_cursor_position(cv,500000,1)==1020);
    assert(waveform_cursor_position(cv,500000,.5)==512);
    waveform_view custom=waveform_align_position(waveform_viewport(500000,100,0),500000,
                                                 (waveform_edge){1,680},650);
    assert(fabs(custom.start_us-60)<1e-9);
    assert(waveform_align_position(cv,500000,(waveform_edge){1,680},650).start_us==0);
    waveform_view limited=waveform_guarded_viewport(50000,2000,0);
    assert(waveform_guarded_pan_span(limited)==0);
    assert(waveform_view_has_data(waveform_align_view(limited,50000,(waveform_edge){1,600})));
    waveform_view full=waveform_guarded_viewport(500000,0,0);
    assert(full.span_us==2046 && full.start_us==0);
    assert(waveform_view_has_data(full));

    waveform_view view=waveform_viewport(500000,100,50);
    assert(view.span_us==1000 && view.start_us==523 && view.record_us==2046);
    assert(fabs(waveform_x_fraction(500,500000,view)-0.477)<1e-9);
    view=waveform_viewport(500000,100,100);
    assert(view.start_us==1046);
    assert(waveform_x_fraction(1023,500000,view)==1.0);
    view=waveform_viewport(500000,0,50);
    assert(view.start_us==0 && view.span_us==2046);
    view=waveform_viewport(500000,500,50);
    assert(view.start_us==0 && view.span_us==2046);
    assert(waveform_x_fraction(0,500000,view)==0 && waveform_x_fraction(1023,500000,view)==1);
    assert(waveform_y_fraction(1,1,0.5)==0.5);
    assert(waveform_y_fraction(3,1,0.5)==0);
    assert(waveform_y_fraction(-1,1,0.5)==1);
    assert(waveform_axis_voltage(0,3,0.5)==5);
    assert(waveform_axis_voltage(4,3,0.5)==3);
    assert(waveform_axis_voltage(8,3,0.5)==1);
    mso19_sample samples[MSO19_SAMPLES];
    for(unsigned i=0;i<MSO19_SAMPLES;i++){
        samples[i].analog_raw=i%2?120:903;
        samples[i].digital=i%2?0x55:0xaa;
    }
    waveform_stats s;
    waveform_measure(samples,42963,1,&s);
    assert(fabs(s.min_v+1.6798533)<1e-8);
    assert(fabs(s.max_v-1.6841496)<1e-8);
    assert(fabs(s.mean_v-0.00214815)<1e-8);
    assert(fabs(s.pp_v-3.3640029)<1e-8);
    assert(s.logic_or==0xff&&s.logic_and==0);
    assert(s.clipped_positive==0 && s.clipped_negative==0);
    samples[0].analog_raw=0;
    samples[1].analog_raw=1023;
    samples[2].analog_raw=0;
    waveform_measure(samples,42963,10,&s);
    assert(s.clipped_positive==2 && s.clipped_negative==1);
    assert(fabs(s.max_v-21.997056)<1e-6);
    assert(fabs(s.min_v+21.954093)<1e-6);
    /* Opposite slope near the hardware trigger, requested edge farther away.
     * ADC is inverted: descending codes mean rising voltage. */
    for (unsigned i=0;i<MSO19_SAMPLES;++i) {
        samples[i].analog_raw=(i>=100 && i<500)||(i>=650 && i<950)?430:540;
        samples[i].digital=(i>=100 && i<500)||(i>=650 && i<950)?1:0;
    }
    waveform_edge rise=waveform_find_edge(samples,480,0,2,503);
    waveform_edge fall=waveform_find_edge(samples,480,1,2,503);
    assert(rise.found && fabs(rise.index-(649+60.0/110.0))<1e-9);
    assert(fall.found && fabs(fall.index-(499+50.0/110.0))<1e-9);
    view=waveform_viewport(500000,0,50);
    view=waveform_align_view(view,500000,rise);
    /* A full record cannot translate without leaving empty space. The
     * detected trigger is shown where it actually occurred. No wrap. */
    assert(view.start_us==0 && waveform_view_has_data(view));
    assert(waveform_x_fraction(0,500000,view)==0);
    assert(waveform_x_fraction(1023,500000,view)==1);
    /* 250 Hz 5-bit staircase at 50 kS/s: verify selected slope with
     * opposite-slope hardware phase and repeated periods. */
    for (unsigned i=0;i<MSO19_SAMPLES;i++) {
        unsigned ph=i%200;
        unsigned dac=(ph<100?ph:199-ph)*31/99;
        samples[i].analog_raw=(uint16_t)(512-(dac*24+5)/10);
        samples[i].digital=ph<100;
    }
    rise=waveform_find_edge(samples,475,0,3,550);
    fall=waveform_find_edge(samples,475,1,3,550);
    assert(rise.found && fall.found);
    assert(fabs(fall.index-550)<8);
    assert(fabs(rise.index-550)>90);
    for (unsigned i=0;i<MSO19_SAMPLES;i++) samples[i].analog_raw=i%2?479:481;
    assert(!waveform_find_edge(samples,480,0,2,503).found);
    assert(!waveform_find_edge(samples,480,1,2,503).found);
    for (unsigned i=0;i<MSO19_SAMPLES;i++) samples[i].analog_raw=480;
    assert(!waveform_find_edge(samples,480,0,2,503).found);
    waveform_report report;
    for(unsigned i=0;i<MSO19_SAMPLES;i++) {
        samples[i].analog_raw=i%100<40?200:800;
        samples[i].digital=(i%100<40)?1:0;
    }
    assert(waveform_region(samples,10000,10000,1,0,102300,&report));
    assert(report.counts_valid && fabs(report.hz-100)<1e-9 && fabs(report.duty-40)<1e-9);
    assert(report.cycles==9 && report.pulses==9 && fabs(report.median+.288)<1e-9);
    assert(isnan(report.rise_ms) && isnan(report.fall_ms)); /* under-resolved */
    assert(waveform_region(samples,10000,10000,1,0,3900,&report));
    assert(fabs(report.mean-.312)<1e-9 && report.pp==0 && isnan(report.hz));
    assert(waveform_region(samples,10000,10000,1,3900,0,&report));
    assert(!waveform_region(samples,10000,10000,1,-500,-100,&report));
    assert(isnan(waveform_voltage_at(samples,10000,10000,1,-1)));
    assert(fabs(waveform_voltage_at(samples,10000,10000,1,3950)-.012)<1e-9);
    waveform_interval intervals[MSO19_SAMPLES];
    size_t count=waveform_intervals(samples,0,0,intervals);
    assert(count>3 && intervals[0].first==40 && intervals[0].end==100 && intervals[0].next==140 && !intervals[0].high);
    assert(waveform_intervals(samples,0,1,intervals)==count && intervals[0].high);
    assert(waveform_intervals(samples,1,0,intervals)==0);
    for(unsigned i=0;i<MSO19_SAMPLES;i++) {
        unsigned ph=i%100;
        samples[i].analog_raw=ph<50?800-ph*12:200+(ph-50)*12;
    }
    assert(waveform_region(samples,10000,10000,1,0,102300,&report));
    assert(fabs(report.rise_ms-4)<1e-9 && fabs(report.fall_ms-4)<1e-9);
    puts("PASS: waveform voltage, polarity, probe attenuation, time and measurements");
}
