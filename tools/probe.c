/* au_dn/probe.c — direct hidraw probe for Audeze Maxwell Race protocol RE.
 *
 * Opens a hidraw node, writes one 62-byte HID output report
 * (1 byte Report ID 0x06 + 61 byte payload), then for ~3s tries TWO
 * reception strategies in parallel:
 *   - read(fd, ...)                — interrupt IN
 *   - ioctl(HIDIOCGINPUT(N), buf)  — synchronous control GET_REPORT poll
 *     (this is what HidD_GetInputReport on Windows maps to)
 * Polls Report IDs 0x07 (61B reply), 0x03 (13B event), 0x04 (1B event).
 *
 * usage:  probe <hidraw_path> <hex_payload>
 * build:  cc -O2 -Wall -Wextra -o probe probe.c
 */

#include <errno.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define REPORT_OUT_ID   0x06
#define PAYLOAD_LEN     61
#define BUF_LEN         (1 + PAYLOAD_LEN)
#define READ_WINDOW_MS  3000
#define IOCTL_PERIOD_MS 200

static int hex_nibble(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int parse_hex(const char *s, uint8_t *out, size_t cap)
{
    size_t n = 0;
    while (*s && n < cap) {
        if (*s == ' ' || *s == ':' || *s == ',') { s++; continue; }
        int hi = hex_nibble(s[0]); if (hi < 0) return -1;
        int lo = hex_nibble(s[1]); if (lo < 0) return -1;
        out[n++] = (uint8_t)((hi << 4) | lo);
        s += 2;
    }
    return (int)n;
}

static void hexdump(const char *tag, const uint8_t *p, size_t n)
{
    printf("%s[%zu]", tag, n);
    for (size_t i = 0; i < n; i++) {
        if (i % 16 == 0) printf("\n  %04zx ", i);
        printf("%02x ", p[i]);
    }
    putchar('\n');
}

static double monot_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

/* Try GET_REPORT for one report ID. Returns bytes read (>0 if interesting), 0 if empty/error. */
static int try_get_input(int fd, uint8_t rpt_id, uint8_t *buf, size_t buf_len)
{
    memset(buf, 0, buf_len);
    buf[0] = rpt_id;
    /* HIDIOCGINPUT(len): control GET_REPORT for INPUT reports. Buffer's first
     * byte is the report ID, written by caller; after success, full report
     * (including leading ID) sits in the buffer. */
    int n = ioctl(fd, HIDIOCGINPUT(buf_len), buf);
    return n > 0 ? n : 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s <hidraw_path> <hex_payload>\n", argv[0]);
        return 2;
    }
    uint8_t out[BUF_LEN] = {0};
    out[0] = REPORT_OUT_ID;
    int n = parse_hex(argv[2], out + 1, PAYLOAD_LEN);
    if (n < 0) { fprintf(stderr, "bad hex\n"); return 2; }

    int fd = open(argv[1], O_RDWR | O_NONBLOCK);
    if (fd < 0) { perror("open"); return 1; }

    hexdump("TX ", out, BUF_LEN);
    ssize_t w = write(fd, out, BUF_LEN);
    if (w < 0) { perror("write"); close(fd); return 1; }
    printf("wrote %zd bytes\n\n--- listening ---\n", w);

    /* Try one immediate ioctl GET_REPORT for each input report ID before polling. */
    static const uint8_t IN_IDS[] = { 0x07, 0x03, 0x04 };
    for (size_t i = 0; i < sizeof IN_IDS; i++) {
        uint8_t in[BUF_LEN];
        int r = try_get_input(fd, IN_IDS[i], in, sizeof in);
        if (r > 0) {
            printf("\nGET_REPORT id=0x%02x →", IN_IDS[i]);
            hexdump("", in, (size_t)r);
        } else {
            printf("GET_REPORT id=0x%02x: %s\n", IN_IDS[i], strerror(errno));
        }
    }

    double t0 = monot_ms();
    double last_ioctl = t0;
    while (monot_ms() - t0 < READ_WINDOW_MS) {
        struct pollfd pfd = { fd, POLLIN, 0 };
        int pr = poll(&pfd, 1, 50);
        if (pr < 0) { perror("poll"); break; }
        if (pr > 0 && (pfd.revents & POLLIN)) {
            uint8_t in[BUF_LEN];
            ssize_t r = read(fd, in, sizeof in);
            if (r > 0) {
                printf("\nINTR-IN +%.0fms id=0x%02x", monot_ms() - t0, in[0]);
                hexdump("", in, (size_t)r);
            }
        }
        /* periodic GET_REPORT poll on 0x07 */
        if (monot_ms() - last_ioctl > IOCTL_PERIOD_MS) {
            uint8_t in[BUF_LEN];
            int r = try_get_input(fd, 0x07, in, sizeof in);
            if (r > 0) {
                static uint8_t prev[BUF_LEN]; static int seen = 0;
                if (!seen || memcmp(prev, in, (size_t)r) != 0) {
                    printf("\nGET_REPORT(0x07) +%.0fms", monot_ms() - t0);
                    hexdump("", in, (size_t)r);
                    memcpy(prev, in, (size_t)r); seen = 1;
                }
            }
            last_ioctl = monot_ms();
        }
    }

    close(fd);
    return 0;
}
