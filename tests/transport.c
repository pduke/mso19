/*
 * MSO-19 for Linux
 * tests/transport.c - Instrument transport test client
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

#include "mso19.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int cancel_now(void *unused) { (void)unused; return 1; }
static int cancel_after_polls(void *data) { return ++*(unsigned *)data>120; }
int main(int argc, char **argv)
{
    if ((argc != 3 && argc != 4) || ((!strcmp(argv[2],"rate") || !strcmp(argv[2],"switch")) && argc != 4)) return 2;
    mso19_device d = {.fd = -1};
    if (mso19_open(&d, argv[1], 500) < 0) { perror("open"); return 2; }
    int rc = 0;
    if (!strncmp(argv[2],"triggered",9)) {
        mso19_capture_report r;
        mso19_sample samples[MSO19_SAMPLES];
        unsigned checks=0;
        rc=mso19_prepare_auto(&d,344,&r);
        if (rc) goto done;
        if (!strcmp(argv[2],"triggered-cancel")) {
            d.cancel_capture=cancel_after_polls; d.cancel_data=&checks;
        }
        rc=mso19_triggered_capture(&d,samples,&r);
        if (r.forced) return 3;
        if (!rc) {
            for (unsigned j=0;j<MSO19_SAMPLES;j++)
                if (samples[j].analog_raw!=j || samples[j].digital!=(j&255)) return 3;
            puts("triggered capture OK");
        } else if (!strcmp(argv[2],"triggered-cancel") &&
                   (errno!=ECANCELED || !d.auto_configured)) return 3;
        else if (strcmp(argv[2],"triggered-cancel") && d.auto_configured) return 3;
    } else if (!strcmp(argv[2],"live-reconfigure") || !strcmp(argv[2],"cancel-busy")) {
        mso19_capture_report r;
        mso19_sample samples[MSO19_SAMPLES];
        rc=mso19_prepare_auto_rate(&d,344,512,0,100,&r);
        if(rc) goto done;
        d.cancel_capture=cancel_now;
        rc=mso19_auto_capture(&d,samples,&r);
        if(!strcmp(argv[2],"cancel-busy")) {
            if(rc>=0 || errno!=EPROTO || d.auto_configured) return 3;
            goto done;
        }
        if(rc>=0 || errno!=ECANCELED || !d.auto_configured) return 3;
        d.cancel_capture=NULL;
        rc=mso19_auto_set_rate(&d,100000,&r);
        if(rc) goto done;
        rc=mso19_auto_set_digital_trigger(&d,1,0xfe,1,&r);
        if(rc) goto done;
        d.ac_coupling=1;
        rc=mso19_auto_capture(&d,samples,&r);
        if(rc) goto done;
        rc=mso19_auto_set_digital_trigger(&d,0,0xfe,0,&r);
        if(rc) goto done;
        d.ac_coupling=0;
        rc=mso19_auto_capture(&d,samples,&r);
        if(rc) goto done;
        rc=mso19_auto_set_trigger(&d,475,1,&r);
        if(rc) goto done;
        rc=mso19_auto_capture(&d,samples,&r);
        if(!rc) {
            for(unsigned j=0;j<MSO19_SAMPLES;j++)
                if(samples[j].analog_raw!=j || samples[j].digital!=(j&255)) return 3;
            puts("live reconfiguration OK");
        }
    } else if (!strcmp(argv[2], "auto") || !strcmp(argv[2], "edge") || !strcmp(argv[2], "rate") || !strcmp(argv[2], "switch") || !strcmp(argv[2], "trigger") ||
        !strcmp(argv[2], "trigger-invalid") || !strcmp(argv[2], "switch-both") || !strcmp(argv[2], "position") || !strcmp(argv[2], "position-invalid") || !strcmp(argv[2], "position-edge") || !strcmp(argv[2], "switch-from-slow") || !strcmp(argv[2], "cancel")) {
        mso19_capture_report r;
        mso19_sample samples[MSO19_SAMPLES];
        if (!strcmp(argv[2], "rate"))
            rc = mso19_prepare_auto_rate(&d,344,512,0,(unsigned)strtoul(argv[3],NULL,10),&r);
        else if (!strcmp(argv[2], "switch-from-slow") || !strcmp(argv[2], "cancel"))
            rc=mso19_prepare_auto_rate(&d,344,512,0,100,&r);
        else if (!strcmp(argv[2], "edge")) rc = mso19_prepare_auto_edge(&d,344,475,1,&r);
        else rc = mso19_prepare_auto(&d,344,&r);
        for (unsigned n = 0; n < 2 && !rc; n++) {
            if (n == 1 && (!strcmp(argv[2], "switch") || !strcmp(argv[2], "switch-both") || !strcmp(argv[2], "switch-from-slow"))) {
                rc = mso19_auto_set_rate(&d,argc==4?(unsigned)strtoul(argv[3],NULL,10):100000,&r);
                if (rc) break;
            }
            if (n==1 && (!strcmp(argv[2],"trigger") || !strcmp(argv[2],"switch-both"))) {
                rc=mso19_auto_set_trigger(&d,475,1,&r);
                if (rc) break;
            }
            if (n==1 && !strcmp(argv[2],"trigger-invalid")) {
                rc=mso19_auto_set_trigger(&d,1024,0,&r);
                if (rc) break;
            }
            if (n==1 && (!strcmp(argv[2],"position") || !strcmp(argv[2],"position-invalid") || !strcmp(argv[2],"position-edge"))) {
                unsigned position=!strcmp(argv[2],"position-invalid")?2:!strcmp(argv[2],"position-edge")?1020:650;
                rc=mso19_auto_set_position(&d,position,&r);
                if (rc) break;
                if (d.trigger_position!=position) return 3;
            }
            if (!strcmp(argv[2],"cancel")) d.cancel_capture=cancel_now;
            rc = mso19_auto_capture(&d, samples, &r);
            if (!rc) {
                for (unsigned j = 0; j < MSO19_SAMPLES; j++) {
                    if (samples[j].analog_raw != j || samples[j].digital != (j & 255)) {
                        mso19_close(&d); return 3;
                    }
                }
                printf("frame %u forced=%u\n", n+1, r.forced);
            }
        }
    } else if (!strcmp(argv[2], "buffer") || !strcmp(argv[2], "capture")) {
        mso19_sample samples[MSO19_SAMPLES];
        if (!strcmp(argv[2], "capture")) {
            mso19_capture_report r;
            rc = mso19_capture_1mhz(&d, argc == 4 ? (unsigned)strtoul(argv[3], NULL, 10) : 344, samples, &r);
        } else rc = mso19_read_capture(&d, samples);
        if (!rc) {
            for (unsigned j = 0; j < MSO19_SAMPLES; j++) {
                if (samples[j].analog_raw != j || samples[j].digital != (j & 255)) {
                    mso19_close(&d); return 3;
                }
            }
            puts("capture OK");
        }
    } else {
        uint8_t s;
        rc = mso19_status(&d, &s);
        if (!rc) printf("status %02x\n", (unsigned)s);
    }
done:;
    int saved = errno;
    mso19_close(&d);
    if (rc < 0) { printf("errno %d\n", saved); return 1; }
    return 0;
}
