#include "race.h"

#include <string.h>

static inline void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

static inline uint16_t get_le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

int race_pack(const struct race_packet *p, uint8_t *out, size_t out_cap)
{
    size_t total = (size_t)6 + p->payload_len;
    if (total > out_cap) return -1;
    out[0] = p->head;
    out[1] = p->type;
    put_le16(out + 2, (uint16_t)(p->payload_len + 2));
    put_le16(out + 4, p->cmd_id);
    if (p->payload_len) {
        memcpy(out + 6, p->payload, p->payload_len);
    }
    return (int)total;
}

int race_unpack(const uint8_t *in, size_t in_len, struct race_packet *p)
{
    if (in_len < 6) return 0;
    uint16_t length_field = get_le16(in + 2);
    /* length field counts the cmd_id (2 bytes) + payload */
    if (length_field < 2) return 0;
    size_t total = (size_t)4 + length_field;
    if (total > in_len) return 0;

    p->head        = in[0];
    p->type        = in[1];
    p->cmd_id      = get_le16(in + 4);
    p->payload_len = (uint16_t)(length_field - 2);
    p->payload     = (p->payload_len > 0) ? in + 6 : NULL;
    return (int)total;
}
