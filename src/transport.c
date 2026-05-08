#define _POSIX_C_SOURCE 200809L

#include "transport.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

static double monot_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

int hid_open_maxwell(struct hid_dev *dev)
{
    DIR *d = opendir("/dev");
    if (!d) return -errno;

    int found_fd = -1;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "hidraw", 6) != 0) continue;
        char path[280];
        snprintf(path, sizeof path, "/dev/%s", ent->d_name);
        int fd = open(path, O_RDWR | O_NONBLOCK);
        if (fd < 0) continue;
        struct hidraw_devinfo info;
        if (ioctl(fd, HIDIOCGRAWINFO, &info) == 0
            && (uint16_t)info.vendor  == MAXWELL_VID
            && (uint16_t)info.product == MAXWELL_PID) {
            found_fd = fd;
            break;
        }
        close(fd);
    }
    closedir(d);

    if (found_fd < 0) return -ENODEV;
    dev->fd = found_fd;
    return 0;
}

void hid_close(struct hid_dev *dev)
{
    if (dev->fd >= 0) close(dev->fd);
    dev->fd = -1;
}

int hid_send_race(struct hid_dev *dev, const uint8_t *race_bytes, size_t len)
{
    if (len > HID_REPORT_LEN - 3) return -EMSGSIZE;
    uint8_t buf[HID_REPORT_LEN] = {0};
    buf[0] = HID_OUT_REPORT_ID;
    buf[1] = (uint8_t)(len & 0xFF);
    buf[2] = (uint8_t)((len >> 8) & 0xFF);
    memcpy(buf + 3, race_bytes, len);
    ssize_t w = write(dev->fd, buf, sizeof buf);
    if (w < 0) return -errno;
    if (w != (ssize_t)sizeof buf) return -EIO;
    return 0;
}

/* One synchronous control GET_REPORT for input report 0x07. Returns the inner
 * race-data length (from the outer wrapper) on success, 0 if device returned
 * an empty (zero-length) report, -errno on hard error. */
static int do_get_input_report(struct hid_dev *dev, uint8_t *out, size_t out_cap)
{
    uint8_t buf[HID_REPORT_LEN];
    memset(buf, 0, sizeof buf);
    buf[0] = HID_IN_REPORT_ID;
    int n = ioctl(dev->fd, HIDIOCGINPUT(sizeof buf), buf);
    if (n < 0) return -errno;
    if (n < 3 || buf[0] != HID_IN_REPORT_ID) return 0;
    uint16_t len = (uint16_t)(buf[1] | ((uint16_t)buf[2] << 8));
    if (len == 0) return 0;
    if ((size_t)len > out_cap) return -EMSGSIZE;
    if ((size_t)len > (size_t)(n - 3)) return -EPROTO;
    memcpy(out, buf + 3, len);
    return (int)len;
}

void hid_flush_input(struct hid_dev *dev)
{
    uint8_t scratch[HID_REPORT_LEN];
    /* Drain interrupt-IN buffer */
    for (int i = 0; i < 8; i++) {
        ssize_t r = read(dev->fd, scratch, sizeof scratch);
        if (r <= 0) break;
    }
    /* Drain pending GET_REPORT data (race-toolkit pattern). */
    for (int i = 0; i < 3; i++) {
        int n = do_get_input_report(dev, scratch, sizeof scratch);
        if (n <= 0) break;
    }
}

int hid_recv_race(struct hid_dev *dev, uint8_t *out, size_t out_cap, int timeout_ms)
{
    double t0 = monot_ms();
    for (;;) {
        int n = do_get_input_report(dev, out, out_cap);
        if (n > 0) return n;
        if (n < 0) return n;
        if (monot_ms() - t0 >= (double)timeout_ms) return 0;
        struct timespec ts = { 0, 50 * 1000 * 1000 }; /* 50 ms */
        nanosleep(&ts, NULL);
    }
}
