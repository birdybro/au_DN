/* audezectl — CLI for the Audeze Maxwell control plane on Linux.
 *
 * Usage:
 *   audezectl battery            Read battery level (returns 0-4 scale, Airoha standard)
 *   audezectl version            Read agent client/protocol version
 *   audezectl role               Read AWS role (primary/partner)
 *   audezectl raw <hex>          Send arbitrary Race packet, hex-dump the response
 */

#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "race.h"
#include "transport.h"

#define MAX_RACE_BYTES 512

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

/* Send a query, then walk the response looking for a packet matching `cmd_id`
 * with type=RESPONSE. Writes its payload into `out` and returns the length.
 * Returns -ETIMEDOUT if no matching response, -errno on hard error. */
static int query_cmd(struct hid_dev *dev, uint16_t cmd_id, uint8_t *out, size_t out_cap)
{
    struct race_packet req = {
        .head        = RACE_HEAD_DEFAULT,
        .type        = RACE_TYPE_CMD_EXPECTS_RESPONSE,
        .cmd_id      = cmd_id,
        .payload_len = 0,
        .payload     = NULL,
    };
    uint8_t tx[MAX_RACE_BYTES];
    int tx_len = race_pack(&req, tx, sizeof tx);
    if (tx_len < 0) return -EMSGSIZE;

    hid_flush_input(dev);

    int rc = hid_send_race(dev, tx, (size_t)tx_len);
    if (rc < 0) return rc;

    /* Poll for up to 1s, walking each input report looking for our reply. */
    uint8_t rx[MAX_RACE_BYTES];
    for (int attempt = 0; attempt < 5; attempt++) {
        int n = hid_recv_race(dev, rx, sizeof rx, 300);
        if (n <= 0) continue;

        size_t off = 0;
        while (off + 6 <= (size_t)n) {
            struct race_packet rp;
            int consumed = race_unpack(rx + off, (size_t)n - off, &rp);
            if (consumed <= 0) break;
            if (rp.cmd_id == cmd_id && rp.type == RACE_TYPE_RESPONSE) {
                if (rp.payload_len > out_cap) return -EMSGSIZE;
                if (rp.payload_len) memcpy(out, rp.payload, rp.payload_len);
                return (int)rp.payload_len;
            }
            off += (size_t)consumed;
        }
    }
    return -ETIMEDOUT;
}

static void hexdump(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) printf("%02x%s", p[i], i + 1 < n ? " " : "");
    putchar('\n');
}

static int cmd_battery(struct hid_dev *dev)
{
    uint8_t pl[16];
    int n = query_cmd(dev, RACE_CMD_GET_BATTERY, pl, sizeof pl);
    if (n < 0) { fprintf(stderr, "battery: %s\n", strerror(-n)); return 1; }
    if (n < 1) { fprintf(stderr, "battery: empty payload\n"); return 1; }
    /* Maxwell reports 0-4 scale (Airoha convention). */
    printf("%u/4\n", pl[0]);
    return 0;
}

static int cmd_version(struct hid_dev *dev)
{
    uint8_t pl[16];
    int n = query_cmd(dev, RACE_CMD_GET_AGENT_CLIENT_VERSION, pl, sizeof pl);
    if (n < 0) { fprintf(stderr, "version: %s\n", strerror(-n)); return 1; }
    printf("agent-client-version=");
    hexdump(pl, (size_t)n);
    return 0;
}

static int cmd_role(struct hid_dev *dev)
{
    uint8_t pl[16];
    int n = query_cmd(dev, RACE_CMD_GET_AWS_ROLE, pl, sizeof pl);
    if (n < 0) { fprintf(stderr, "role: %s\n", strerror(-n)); return 1; }
    printf("aws-role=");
    hexdump(pl, (size_t)n);
    return 0;
}

static int cmd_raw(struct hid_dev *dev, const char *hex)
{
    uint8_t race[MAX_RACE_BYTES];
    int n = parse_hex(hex, race, sizeof race);
    if (n < 0) { fprintf(stderr, "raw: bad hex\n"); return 2; }

    hid_flush_input(dev);
    int rc = hid_send_race(dev, race, (size_t)n);
    if (rc < 0) { fprintf(stderr, "raw: send: %s\n", strerror(-rc)); return 1; }

    uint8_t rx[MAX_RACE_BYTES];
    int got = hid_recv_race(dev, rx, sizeof rx, 1000);
    if (got <= 0) { fprintf(stderr, "raw: no response\n"); return 1; }

    /* Print every Race packet we can parse out of the response. */
    size_t off = 0;
    while (off < (size_t)got) {
        struct race_packet rp;
        int consumed = race_unpack(rx + off, (size_t)got - off, &rp);
        if (consumed <= 0) {
            printf("trailing %zu bytes: ", (size_t)got - off);
            hexdump(rx + off, (size_t)got - off);
            break;
        }
        printf("packet head=0x%02x type=0x%02x cmd=0x%04x payload[%u]=",
               rp.head, rp.type, rp.cmd_id, rp.payload_len);
        if (rp.payload_len) hexdump(rp.payload, rp.payload_len);
        else putchar('\n');
        off += (size_t)consumed;
    }
    return 0;
}

static int usage(void)
{
    fputs("usage: audezectl <battery|version|role|raw <hex>>\n", stderr);
    return 2;
}

int main(int argc, char **argv)
{
    if (argc < 2) return usage();

    struct hid_dev dev = {.fd = -1};
    int rc = hid_open_maxwell(&dev);
    if (rc < 0) {
        fprintf(stderr, "open: %s (is the dongle connected and udev rule installed?)\n",
                strerror(-rc));
        return 1;
    }

    int ec;
    if      (strcmp(argv[1], "battery") == 0) ec = cmd_battery(&dev);
    else if (strcmp(argv[1], "version") == 0) ec = cmd_version(&dev);
    else if (strcmp(argv[1], "role")    == 0) ec = cmd_role(&dev);
    else if (strcmp(argv[1], "raw")     == 0) ec = (argc >= 3) ? cmd_raw(&dev, argv[2]) : usage();
    else                                      ec = usage();

    hid_close(&dev);
    return ec;
}
