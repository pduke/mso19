/*
 * MSO-19 for Linux
 * lib/mso19.c - Native MSO-19 instrument library
 *
 * Author: Paul Duke
 * Copyright (c) 2026 Paul Duke
 * SPDX-License-Identifier: MIT
 * See LICENSE in the repository root.
 */

#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "mso19.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static unsigned digits(const char *s, size_t n)
{
    unsigned value = 0;
    while (n--) value = value * 10 + (unsigned)(*s++ - '0');
    return value;
}

int mso19_parse_serial(const char *serial, mso19_info *info)
{
    if (!info || !serial) { errno = EINVAL; return -1; }
    info->calibration_valid = 0;
    if (strlen(serial) != 19) { errno = EPROTO; return -1; }
    for (size_t i = 0; i < 19; i++) {
        if (!isdigit((unsigned char)serial[i])) { errno = EPROTO; return -1; }
    }
    info->vbit_raw = digits(serial, 5);
    info->dac_offset = digits(serial + 5, 3);
    info->offset_range = digits(serial + 8, 3);
    info->model = digits(serial + 11, 1);
    info->revision = digits(serial + 12, 1);
    info->serial_number = digits(serial + 13, 6);
    info->calibration_valid = 1;
    return 0;
}

static int attribute(const char *dir, const char *name, char *out, size_t size)
{
    char path[PATH_MAX];
    if (snprintf(path, sizeof path, "%s/%s", dir, name) >= (int)sizeof path) {
        errno = ENAMETOOLONG; return -1;
    }
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    int ok = fgets(out, (int)size, f) != NULL;
    fclose(f);
    if (!ok) { errno = EIO; return -1; }
    out[strcspn(out, "\r\n")] = 0;
    return 0;
}

int mso19_identify(const char *port, mso19_info *info)
{
    char resolved[PATH_MAX], path[PATH_MAX], sys[PATH_MAX];
    char vid[32], pid[32];
    if (!port || !info) { errno = EINVAL; return -1; }
    memset(info, 0, sizeof *info);
    if (!realpath(port, resolved)) return -1;
    const char *name = strrchr(resolved, '/');
    if (!name || strncmp(name + 1, "ttyUSB", 6)) {
        errno = ENODEV; return -1;
    }
    if (snprintf(sys, sizeof sys, "/sys/class/tty/%s/device", name + 1)
         >= (int)sizeof sys) { errno = ENAMETOOLONG; return -1; }
    if (!realpath(sys, path)) return -1;
    for (;;) {
        if (attribute(path, "idVendor", vid, sizeof vid) == 0 &&
            attribute(path, "idProduct", pid, sizeof pid) == 0) {
            if (strcmp(vid, "3195") || strcmp(pid, "f190")) {
                errno = ENODEV; return -1;
            }
            snprintf(info->port, sizeof info->port, "%s", resolved);
            if (attribute(path, "serial", info->usb_serial,
                          sizeof info->usb_serial) == 0)
                (void)mso19_parse_serial(info->usb_serial, info);
            return 0;
        }
        char *slash = strrchr(path, '/');
        if (!slash || slash == path) break;
        *slash = 0;
    }
    errno = ENODEV;
    return -1;
}

int mso19_discover(mso19_info *devices, size_t capacity)
{
    DIR *dir = opendir("/sys/class/tty");
    if (!dir) return -1;
    int count = 0;
    struct dirent *entry;
    for (;;) {
        errno = 0;
        entry = readdir(dir);
        if (!entry) {
            int saved = errno;
            closedir(dir);
            if (saved) { errno = saved; return -1; }
            return count;
        }
        if (strncmp(entry->d_name, "ttyUSB", 6)) continue;
        char port[PATH_MAX];
        mso19_info info;
        if (snprintf(port, sizeof port, "/dev/%s", entry->d_name)
            >= (int)sizeof port) continue;
        if (mso19_identify(port, &info) == 0) {
            if ((size_t)count < capacity && devices) devices[count] = info;
            count++;
        }
    }
}

uint16_t mso19_encode_register(uint8_t a, uint8_t v)
{
    unsigned data = v;
    return (uint16_t)((data & 0x3f) | ((data & 0xc0) << 6) |
          (((unsigned)a & 0xf) << 8) | (((data ^ 0x20) & 0x20) << 1) |
          (((data ^ 0x80) & 0x80) << 7));
}

int mso19_decode_samples(const uint8_t *raw, size_t length,
                         mso19_sample samples[MSO19_SAMPLES])
{
    if (!raw || !samples || length != MSO19_BUFFER_BYTES) {
        errno = EINVAL; return -1;
    }
    for (size_t i = 0; i < length; i++) {
        if (!(raw[i] & 0x40)) { errno = EPROTO; return -1; }
    }
    for (size_t i = 0; i < MSO19_SAMPLES; i++) {
        const uint8_t *p = raw + i * 3;
        samples[i].analog_raw = (uint16_t)((p[0] & 0x3f) | ((p[1] & 0xf) << 6));
        samples[i].digital = (uint8_t)(((p[1] >> 4) & 3) | ((p[2] & 0x3f) << 2));
    }
    return 0;
}

int mso19_open(mso19_device *device, const char *port, int timeout_ms)
{
    if (!device || !port || timeout_ms <= 0) { errno = EINVAL; return -1; }
    if (device->fd >= 0) { errno = EBUSY; return -1; }
    int fd = open(port, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;
    struct termios t;
    if (ioctl(fd, TIOCEXCL) < 0 || tcgetattr(fd, &t) < 0) goto fail;
    cfmakeraw(&t);
    t.c_cflag &= ~(CSIZE | PARENB | CSTOPB | CRTSCTS);
    t.c_cflag |= CS8 | CLOCAL | CREAD;
    t.c_iflag &= ~(IXON | IXOFF | IXANY);
    t.c_iflag |= IGNPAR;
    t.c_cc[VSTART] = 0x11;
    t.c_cc[VSTOP] = 0x13;
    t.c_cc[VMIN] = 1;
    t.c_cc[VTIME] = 0;
    if (cfsetispeed(&t, B460800) || cfsetospeed(&t, B460800) ||
        tcsetattr(fd, TCSANOW, &t) || tcflush(fd, TCIOFLUSH)) goto fail;
    device->fd = fd;
    device->timeout_ms = timeout_ms;
    device->auto_configured = 0;
    return 0;
fail: {
    int saved = errno;
    close(fd);
    errno = saved;
    return -1;
}
}

void mso19_close(mso19_device *device)
{
    if (device && device->fd >= 0) {
        (void)ioctl(device->fd, TIOCNXCL);
        close(device->fd);
        device->fd = -1;
        device->auto_configured = 0;
    }
}

static int64_t now_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) < 0) return -1;
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int transfer(int fd, uint8_t *buf, size_t n, int sending, int64_t deadline)
{
    while (n) {
        int64_t now = now_ms();
        if (now < 0) return -1;
        if (now >= deadline) { errno = ETIMEDOUT; return -1; }
        int64_t left = deadline - now;
        struct pollfd pfd = { .fd = fd, .events = sending ? POLLOUT : POLLIN };
        int rc = poll(&pfd, 1, left > INT_MAX ? INT_MAX : (int)left);
        if (rc < 0 && errno == EINTR) continue;
        if (rc < 0) return -1;
        if (!rc) { errno = ETIMEDOUT; return -1; }
        if (!(pfd.revents & pfd.events)) { errno = EIO; return -1; }
        ssize_t done = sending ? write(fd, buf, n) : read(fd, buf, n);
        if (done < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (done < 0) return -1;
        if (!done) { errno = EIO; return -1; }
        buf += done;
        n -= (size_t)done;
    }
    return 0;
}

static int request(mso19_device *d, uint8_t reg, uint8_t *reply, size_t length)
{
    if (!d || d->fd < 0 || !reply) { errno = EINVAL; return -1; }
    /* Vendor PiMSO19 uses zero data for both status and buffer requests. */
    uint16_t word = mso19_encode_register(reg, 0);
    uint8_t frame[] = {0x40, 0x4c, 0x44, 0x53, 0x7e,
                       (uint8_t)(word >> 8), (uint8_t)word, 0x7e};
    int64_t start = now_ms();
    if (start < 0) return -1;
    int64_t deadline = start + d->timeout_ms;
    if (transfer(d->fd, frame, sizeof frame, 1, deadline) < 0) return -1;
    return transfer(d->fd, reply, length, 0, deadline);
}

int mso19_status(mso19_device *d, uint8_t *status)
{
    if (request(d, 2, status, 1) < 0) return -1;
    if (*status & 0x40) { errno = EPROTO; return -1; }
    return 0;
}

const char *mso19_status_name(uint8_t status)
{
    switch (status & 0xf) {
    case 1: return "idle";
    case 3: return "armed, ADC not enabled (unverified)";
    case 4: return "armed";
    case 5: return "trigger fired";
    case 6: return "data ready";
    default: return "unknown";
    }
}

int mso19_read_capture(mso19_device *d, mso19_sample samples[MSO19_SAMPLES])
{
    uint8_t status, raw[MSO19_BUFFER_BYTES];
    if (!samples) { errno = EINVAL; return -1; }
    if (mso19_status(d, &status) < 0) return -1;
    if ((status & 0xf) != 6) { errno = EAGAIN; return -1; }
    if (request(d, 1, raw, sizeof raw) < 0) return -1;
    return mso19_decode_samples(raw, sizeof raw, samples);
}

/* Register writes have no reply. Only use documented acquisition-bank
 * registers; no pattern generator commands are issued. */
struct reg_value { uint8_t reg, value; };

static int write_registers(mso19_device *d, const struct reg_value *ops, size_t n)
{
    uint8_t frame[5 + 2 * 16 + 1] = {0x40, 0x4c, 0x44, 0x53, 0x7e};
    if (!d || d->fd < 0 || !ops || !n || n > 16) { errno = EINVAL; return -1; }
    for (size_t i = 0; i < n; i++) {
        uint8_t value = ops[i].value;
        /* Vendor software: register 14 bit 7 set = DC, clear = AC. */
        if (ops[i].reg == 14 && d->ac_coupling) value &= 0x7f;
        uint16_t word = mso19_encode_register(ops[i].reg, value);
        frame[5 + 2*i] = (uint8_t)(word >> 8);
        frame[6 + 2*i] = (uint8_t)word;
    }
    frame[5 + 2*n] = 0x7e;
    int64_t start = now_ms();
    if (start < 0) return -1;
    return transfer(d->fd, frame, 6 + 2*n, 1, start + d->timeout_ms);
}

static void pause_ms(unsigned ms)
{
    struct timespec t = { .tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000 };
    while (nanosleep(&t, &t) < 0 && errno == EINTR) {}
}

/* Wait for an idle controller after a reset. A valid data-ready state may
 * instead be returned to the caller for explicit buffer disposal. */
static int wait_reset_state(mso19_device *d,uint8_t *status,unsigned *valid,
                            int accept_ready)
{
    int64_t start=now_ms();
    if (start<0) return -1;
    for (;;) {
        /* Preserve the actual received byte, including malformed replies. */
        if (request(d,2,status,1)<0) return -1;
        *valid=1;
        unsigned state=*status&0xf;
        if (*status&0x40) { errno=EPROTO; return -1; }
        if (state==1) return 0;
        if (accept_ready && (*status&0x1f)==0x16) return 1;
        if (state<3 || state>6) { errno=EPROTO; return -1; }
        int64_t now=now_ms();
        if (now<0) return -1;
        if (now-start>=500) { errno=EPROTO; return -1; }
        pause_ms(20);
    }
}

/* Caller has observed ready + ADC enabled (e.g. 0x36). Consume exactly
 * one old buffer, validate its framing, and prove idle. Some controller
 * states may retain the ready flag until the already-used FSM reset. */
static int discard_pending_capture(mso19_device *d,mso19_capture_report *r)
{
    uint8_t raw[MSO19_BUFFER_BYTES];
    mso19_sample discarded[MSO19_SAMPLES];
    r->stage="discard pending ready buffer";
    if (request(d,1,raw,sizeof raw)<0 ||
        mso19_decode_samples(raw,sizeof raw,discarded)<0) return -1;
    r->stage="verify idle after pending buffer";
    if (mso19_status(d,&r->last_status)<0) return -1;
    r->polls++;
    if ((r->last_status&0xf)!=1) {
        if ((r->last_status&0x1f)!=0x16) { errno=EPROTO; return -1; }
        /* Same two control writes used by cooperative cancellation. */
        const struct reg_value reset_fsm[]={{14,0x91},{14,0x90}};
        r->stage="clear retained data-ready state";
        if (write_registers(d,reset_fsm,2)<0) return -1;
        pause_ms(10);
        r->stage="verify idle after controller reset";
        unsigned valid=0;
        if (wait_reset_state(d,&r->last_status,&valid,0)<0) {
            if (valid) r->polls++;
            return -1;
        }
        r->polls++;
    }
    r->discarded_ready++;
    return 0;
}

static int configure_capture(mso19_device *d, unsigned dac_offset,
                         unsigned trigger_pos, unsigned trigger_word, unsigned clock_word, unsigned slow, mso19_capture_report *r)
{
    if (!d || d->fd < 0 || !r || dac_offset > 1023) {
        errno = EINVAL; return -1;
    }
    d->auto_configured = 0;
    memset(r, 0, sizeof *r);
    r->stage = "initial status";
    if (mso19_status(d, &r->initial_status) < 0) return -1;
    r->initial_valid = 1;
    /* A previous session may have left an unread ready record. Never
     * configure a busy controller, and do not publish a stale record. */
    if ((r->initial_status&0x1f)==0x16) {
        if (discard_pending_capture(d,r)<0) return -1;
    } else if ((r->initial_status&0xf)!=1) {
        errno=EBUSY; return -1;
    }

    const struct reg_value reset[] = {{15, 0}, {14, 0x50}, {14, 0x10}};
    r->stage = "select acquisition bank and reset ADC";
    if (write_registers(d, reset, sizeof reset / sizeof reset[0]) < 0) return -1;
    pause_ms(10);
    r->stage = "post-reset status";
    /* Status 0x36 is a legitimate ready buffer, not just a slow reset.
     * Dispose of it rather than polling a latched ready flag indefinitely. */
    int reset_state=wait_reset_state(d,&r->reset_status,&r->reset_valid,1);
    if (reset_state<0) return -1;
    if (reset_state==1 && discard_pending_capture(d,r)<0) return -1;

    /* Keep configuration in the acquisition bank. The default 0x03c6
     * clock setting measured 500 kS/s on the physical MSO-19.2. */
    const struct reg_value clock[] = {{9, (uint8_t)(clock_word >> 8)}, {10, (uint8_t)clock_word}, {15,0x20}};
    r->stage = "configure sample clock";
    if (write_registers(d, clock, slow?3:2) < 0) return -1;
    const struct reg_value dac[] = {
        {12, (uint8_t)(dac_offset >> 8)}, {13, (uint8_t)dac_offset},
        {14, 0x30}
    };
    r->stage = "load analog DAC";
    if (write_registers(d, dac, sizeof dac / sizeof dac[0]) < 0) return -1;
    pause_ms(20);
    /* Vendor logic threshold command, 3.3 V logic family. This selects a
     * threshold DAC channel, not a digital output. */
    const struct reg_value logic[] = {{12, 0x8f}, {13, 0xff}, {14, 0x30}};
    r->stage = "load digital threshold DAC";
    if (write_registers(d, logic, sizeof logic / sizeof logic[0]) < 0) return -1;
    pause_ms(20);
    const struct reg_value config[] = {
        {3, (uint8_t)trigger_word}, {4, (uint8_t)(trigger_word >> 8)}, {5, 0}, {6, 0xff},
        {7, (uint8_t)trigger_pos}, {8, (uint8_t)(trigger_pos >> 8)}, {11, 4}
    };
    r->stage = "configure trigger";
    if (write_registers(d, config, sizeof config / sizeof config[0]) < 0) return -1;
    r->stage = "configuration complete";
    return 0;
}

enum capture_policy { CAPTURE_FORCE, CAPTURE_AUTO, CAPTURE_TRIGGERED };

static int acquire_capture(mso19_device *d, mso19_sample samples[MSO19_SAMPLES],
                        mso19_capture_report *r, enum capture_policy policy)
{
    /* Bit 7 selects DC coupling per vendor ArmMSO implementation. */
    const struct reg_value arm[] = {{14, 0x91}, {14, 0x92}, {14, 0x90}};
    r->stage = "arm";
    if (write_registers(d, arm, sizeof arm / sizeof arm[0]) < 0) return -1;
    pause_ms(3);
    const struct reg_value force[] = {{14, 0x98}, {14, 0x90}};
    if (policy==CAPTURE_FORCE) {
        r->stage = "force trigger";
        if (write_registers(d, force, sizeof force / sizeof force[0]) < 0) return -1;
        r->forced = 1;
    }
    r->stage = "wait for acquisition";
    int64_t start = now_ms();
    if (start < 0) return -1;
    /* A slow record can take more than ten seconds. Keep the ordinary
     * per-transaction timeout; only extend the overall acquisition deadline. */
    int64_t capture_timeout=d->timeout_ms;
    if (d->sample_rate && d->sample_rate<10000)
        capture_timeout+=(1000LL*MSO19_SAMPLES+d->sample_rate-1)/d->sample_rate*2;
    int64_t fired_at=-1;
    while (1) {
        if (d->cancel_capture && d->cancel_capture(d->cancel_data)) {
            const struct reg_value cancel[]={{14,0x91},{14,0x90}};
            r->stage="cancel acquisition";
            if (write_registers(d,cancel,2)<0) return -1;
            pause_ms(10);
            r->stage="verify canceled acquisition idle";
            if (mso19_status(d,&r->last_status)<0) return -1;
            if ((r->last_status&0xf)!=1) {errno=EPROTO; return -1;}
            r->stage="canceled acquisition idle";
            errno=ECANCELED;
            return -1;
        }
        int64_t now = now_ms();
        if (now < 0) return -1;
        /* Normal/Single can remain armed indefinitely. Once a hardware
         * trigger is observed, bound the time allowed to fill the record.
         * Individual serial requests always retain their normal deadline. */
        if ((policy!=CAPTURE_TRIGGERED && now-start>=capture_timeout) ||
            (policy==CAPTURE_TRIGGERED && fired_at>=0 && now-fired_at>=capture_timeout)) {
            errno=ETIMEDOUT; return -1;
        }
        if (mso19_status(d, &r->last_status) < 0) return -1;
        r->polls++;
        unsigned state=r->last_status&0xf;
        if (state == 6) {
            /* The vendor checks the low five bits, including ADC enable. */
            if (policy!=CAPTURE_FORCE && (r->last_status & 0x1f) != 0x16) {
                errno = EPROTO; return -1;
            }
            break;
        }
        if (policy==CAPTURE_TRIGGERED) {
            if (state==5 && fired_at<0) fired_at=now;
            /* States 3/4 indicate armed; 5 indicates triggered. A brief
             * idle during arm is tolerated, but a controller that never
             * reports an armed/triggered state must not appear to wait forever. */
            if (state!=3 && state!=4 && state!=5 &&
                (state!=1 || now-start>=capture_timeout)) {
                errno=EPROTO; return -1;
            }
        }
        /* Auto alone may force. Do not force a record already filling. */
        if (policy==CAPTURE_AUTO && !r->forced && now - start >= 50 &&
            state != 5) {
            r->stage = "auto force trigger";
            if (write_registers(d, force, sizeof force / sizeof force[0]) < 0) return -1;
            r->forced = 1;
            r->stage = "wait for forced acquisition";
        }
        pause_ms(5);
    }

    uint8_t raw[MSO19_BUFFER_BYTES];
    r->stage = "read 3072-byte sample buffer";
    if (request(d, 1, raw, sizeof raw) < 0) return -1;
    r->stage = "decode sample buffer";
    if (mso19_decode_samples(raw, sizeof raw, samples) < 0) return -1;
    r->stage = "complete";
    return 0;
}


int mso19_capture_1mhz(mso19_device *d, unsigned dac_offset,
                       mso19_sample samples[MSO19_SAMPLES],
                       mso19_capture_report *r)
{
    if (!samples) { errno = EINVAL; return -1; }
    if (configure_capture(d, dac_offset, 0, 512, 0x03c6, 0, r) < 0) return -1;
    d->sample_rate=MSO19_DEFAULT_RATE;
    return acquire_capture(d, samples, r, CAPTURE_FORCE);
}

int mso19_prepare_auto(mso19_device *d, unsigned dac_offset,
                       mso19_capture_report *r)
{
    return mso19_prepare_auto_edge(d, dac_offset, 512, 0, r);
}

int mso19_prepare_auto_edge(mso19_device *d, unsigned dac_offset,
                             unsigned raw_threshold, int falling,
                             mso19_capture_report *r)
{
    return mso19_prepare_auto_rate(d, dac_offset, raw_threshold, falling, MSO19_DEFAULT_RATE, r);
}

static int rate_clock_word(unsigned sample_rate, unsigned *clock_word)
{
    switch (sample_rate) {
    /* Vendor CalcRateMSBLSB slow-clock words. Effective MSO-19.2 rates
     * assume the same factor-of-two observed at normal clock rates;
     * these slow values are estimates pending a physical timing check. */
    case 100: *clock_word = 0x9f0e; break;
    case 250: *clock_word = 0x3f9e; break;
    case 500: *clock_word = 0x1fce; break;
    case 1000: *clock_word = 0x0fe6; break;
    case 2500: *clock_word = 0x078e; break;
    case 5000: *clock_word = 0x03c6; break;
    case 10000: *clock_word = 0x9f0e; break; /* provisional */
    case 25000: *clock_word = 0x3f9e; break; /* provisional */
    case 50000: *clock_word = 0x1fce; break; /* provisional */
    case 100000: *clock_word = 0x0fe6; break; /* visually checked */
    case 250000: *clock_word = 0x078e; break; /* visually checked */
    case 20000: *clock_word = 0x4f86; break; /* vendor value, unverified */
    case 200000: *clock_word = 0x07f2; break; /* vendor value, unverified */
    case 500000: *clock_word = 0x03c6; break; /* physically verified */
    case 1000000: *clock_word = 0x0362; break; /* visually checked */
    default: errno = EINVAL; return -1;
    }
    return 0;
}

int mso19_prepare_auto_rate(mso19_device *d, unsigned dac_offset,
                             unsigned raw_threshold, int falling,
                             unsigned sample_rate, mso19_capture_report *r)
{
    unsigned clock_word;
    if (rate_clock_word(sample_rate, &clock_word) < 0) return -1;
    if (raw_threshold > 1023 || (falling != 0 && falling != 1)) {
        errno = EINVAL; return -1;
    }
    /* Inverted ADC threshold; bit 10 selects falling voltage edge.
     * Keep the same centered trigger position for these initial clock settings. */
    unsigned word = raw_threshold | (falling ? 0x400u : 0u);
    if (configure_capture(d, dac_offset,
                          d->trigger_position ? d->trigger_position : 503, word, clock_word, sample_rate<10000, r) < 0) return -1;
    const struct reg_value dc[] = {{14, 0x90}};
    r->stage = "enable DC coupling before settling";
    if (write_registers(d, dc, sizeof dc / sizeof dc[0]) < 0) return -1;
    /* One initial settle, based on the successful 2-second bench test.
     * No such delay or DAC writes between waveform acquisitions. */
    pause_ms(2000);
    d->sample_rate=sample_rate;
    d->auto_configured = 1;
    r->stage = "auto configuration complete";
    return 0;
}

int mso19_auto_set_rate(mso19_device *d, unsigned sample_rate,
                        mso19_capture_report *r)
{
    unsigned word;
    if (!d || d->fd < 0 || !d->auto_configured || !r) {
        errno = EINVAL; return -1;
    }
    memset(r, 0, sizeof *r);
    r->stage = "validate new sample rate";
    if (rate_clock_word(sample_rate, &word) < 0) return -1;
    r->stage = "clock change initial status";
    if (mso19_status(d, &r->initial_status) < 0) goto fail;
    r->initial_valid = 1;
    if ((r->initial_status & 0xf) != 1) {
        errno = EBUSY; goto fail;
    }
    const struct reg_value clock[] = {{9, (uint8_t)(word >> 8)}, {10, (uint8_t)word},
                                       {15, sample_rate<10000?0x20:0x00}};
    int mode_change=(d->sample_rate<10000)!=(sample_rate<10000);
    r->stage = "change sample clock";
    if (write_registers(d, clock, mode_change?3:2) < 0) goto fail;
    /* Brief settling interval after changing only the divider. */
    pause_ms(30);
    r->stage = "clock change final status";
    if (mso19_status(d, &r->last_status) < 0) goto fail;
    r->polls = 1;
    if ((r->last_status & 0xf) != 1) {
        errno = EPROTO; goto fail;
    }
    d->sample_rate=sample_rate;
    r->stage = "sample clock changed";
    return 0;
fail:
    d->auto_configured = 0;
    return -1;
}

int mso19_auto_set_position(mso19_device *d, unsigned position,
                            mso19_capture_report *r)
{
    if (!d || d->fd < 0 || !d->auto_configured || !r ||
        position < 3 || position > 1020) {
        errno = EINVAL;
        return -1;
    }
    memset(r, 0, sizeof *r);
    r->stage = "position change initial status";
    if (mso19_status(d, &r->initial_status) < 0) goto fail;
    r->initial_valid = 1;
    if ((r->initial_status & 0xf) != 1) { errno = EBUSY; goto fail; }
    const struct reg_value regs[] = {{7, (uint8_t)position},
                                     {8, (uint8_t)(position >> 8)}};
    r->stage = "change trigger position";
    if (write_registers(d, regs, sizeof regs / sizeof regs[0]) < 0) goto fail;
    pause_ms(10);
    r->stage = "position change final status";
    if (mso19_status(d, &r->last_status) < 0) goto fail;
    r->polls = 1;
    if ((r->last_status & 0xf) != 1) { errno = EPROTO; goto fail; }
    d->trigger_position = position;
    r->stage = "trigger position changed";
    return 0;
fail:
    d->auto_configured = 0;
    return -1;
}

int mso19_auto_set_trigger(mso19_device *d, unsigned raw_threshold, int falling,
                           mso19_capture_report *r)
{
    if (!d || d->fd < 0 || !d->auto_configured || !r) {
        errno = EINVAL; return -1;
    }
    memset(r, 0, sizeof *r);
    r->stage = "validate new trigger";
    if (raw_threshold > 1023 || (falling != 0 && falling != 1)) {
        errno = EINVAL; return -1;
    }
    unsigned word = raw_threshold | (falling ? 0x400u : 0u);
    r->stage = "trigger change initial status";
    if (mso19_status(d, &r->initial_status) < 0) goto fail;
    r->initial_valid = 1;
    if ((r->initial_status & 0xf) != 1) {
        errno = EBUSY; goto fail;
    }
    const struct reg_value trigger[] = {{3, (uint8_t)word}, {4, (uint8_t)(word >> 8)}};
    r->stage = "change analog trigger";
    if (write_registers(d, trigger, sizeof trigger / sizeof trigger[0]) < 0) goto fail;
    pause_ms(10);
    r->stage = "trigger change final status";
    if (mso19_status(d, &r->last_status) < 0) goto fail;
    r->polls = 1;
    if ((r->last_status & 0xf) != 1) {
        errno = EPROTO; goto fail;
    }
    r->stage = "analog trigger changed";
    return 0;
fail:
    d->auto_configured = 0;
    return -1;
}

int mso19_auto_set_digital_trigger(mso19_device *d, uint8_t pattern,
                                   uint8_t ignore_mask, int slope_rising,
                                   mso19_capture_report *r)
{
    if (!d || d->fd < 0 || !d->auto_configured || !r ||
        (slope_rising != 0 && slope_rising != 1)) {
        errno = EINVAL; return -1;
    }
    memset(r, 0, sizeof *r);
    r->stage = "digital trigger initial status";
    if (mso19_status(d, &r->initial_status) < 0) goto fail;
    r->initial_valid = 1;
    if ((r->initial_status & 0xf) != 1) { errno = EBUSY; goto fail; }
    /* Original vendor ConfigureTriggerHardware19(): LA = 0xe000,
     * bit 10 chooses rising; registers 5/6 hold pattern and ignore mask.
     * Do not modify trigger output source or alternate register pages. */
    unsigned word = 0xe000u | (slope_rising ? 0x0400u : 0u);
    const struct reg_value regs[] = {
        {5, pattern}, {6, ignore_mask},
        {3, (uint8_t)word}, {4, (uint8_t)(word >> 8)}
    };
    r->stage = "program digital trigger";
    if (write_registers(d, regs, sizeof regs / sizeof regs[0]) < 0) goto fail;
    pause_ms(10);
    r->stage = "digital trigger final status";
    if (mso19_status(d, &r->last_status) < 0) goto fail;
    r->polls = 1;
    if ((r->last_status & 0xf) != 1) { errno = EPROTO; goto fail; }
    r->stage = "digital trigger changed";
    return 0;
fail:
    d->auto_configured = 0;
    return -1;
}

static int prepared_capture(mso19_device *d, mso19_sample samples[MSO19_SAMPLES],
                            mso19_capture_report *r, enum capture_policy policy)
{
    if (!d || d->fd < 0 || !d->auto_configured || !samples || !r) {
        errno = EINVAL; return -1;
    }
    memset(r, 0, sizeof *r);
    if (acquire_capture(d, samples, r, policy) < 0) {
        /* A cooperative cancellation checked idle after the FSM reset.
         * Its clock, trigger and DAC configuration are still reusable. */
        if (errno!=ECANCELED) d->auto_configured = 0;
        return -1;
    }
    return 0;
}


int mso19_auto_capture(mso19_device *d, mso19_sample samples[MSO19_SAMPLES],
                      mso19_capture_report *r)
{
    return prepared_capture(d,samples,r,CAPTURE_AUTO);
}

int mso19_triggered_capture(mso19_device *d, mso19_sample samples[MSO19_SAMPLES],
                           mso19_capture_report *r)
{
    return prepared_capture(d,samples,r,CAPTURE_TRIGGERED);
}
