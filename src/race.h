/* race.h — Airoha Race packet codec for Audeze Maxwell.
 *
 * Race packet on the wire (little-endian, packed):
 *   [head:1] [type:1] [length:2 LE] [cmd_id:2 LE] [payload:N]
 * length = N + 2 (counts the cmd_id field).
 */

#ifndef AU_DN_RACE_H
#define AU_DN_RACE_H

#include <stddef.h>
#include <stdint.h>

#define RACE_HEAD_DEFAULT  0x05
#define RACE_HEAD_FOTA     0x15

enum race_type {
    RACE_TYPE_CMD_EXPECTS_RESPONSE    = 0x5A,
    RACE_TYPE_RESPONSE                = 0x5B,
    RACE_TYPE_CMD_EXPECTS_NO_RESPONSE = 0x5C,
    RACE_TYPE_INDICATION              = 0x5D,
};

enum race_cmd_id {
    RACE_CMD_GET_BATTERY               = 0x0CD6,
    RACE_CMD_GET_AWS_ROLE              = 0x0CC4,
    RACE_CMD_GET_AGENT_CLIENT_VERSION  = 0x1C07,
    RACE_CMD_CHECK_CONN_STATE          = 0x2C80,
    RACE_CMD_GET_MMI_STATE             = 0x2C80, /* shared opcode w/ check-conn */
    RACE_CMD_READ_NV                   = 0x0A0C,
};

struct race_packet {
    uint8_t  head;
    uint8_t  type;
    uint16_t cmd_id;
    uint16_t payload_len;
    const uint8_t *payload;       /* borrowed, not owned */
};

/* Encode a Race packet into `out`. Returns total bytes written, or -1 on overflow. */
int race_pack(const struct race_packet *p, uint8_t *out, size_t out_cap);

/* Decode the next Race packet from `in[..in_len]`. On success, fills `*p` with
 * fields pointing into `in` (zero-copy) and returns total bytes consumed.
 * Returns 0 if `in` doesn't contain a complete packet (malformed/truncated). */
int race_unpack(const uint8_t *in, size_t in_len, struct race_packet *p);

#endif /* AU_DN_RACE_H */
