/**
 * b2_protocol.c - helpers for the UDP file-transfer protocol.
 */
#include "b2_protocol.h"

#include <string.h>

/* ------------------------------------------------------------------
 *  Byte order conversions
 * ------------------------------------------------------------------ */
static uint16_t bswap16(uint16_t v) {
    return (uint16_t)((v << 8) | (v >> 8));
}
static uint32_t bswap32(uint32_t v) {
    return ((v & 0x000000FFu) << 24) |
           ((v & 0x0000FF00u) << 8)  |
           ((v & 0x00FF0000u) >> 8)  |
           ((v & 0xFF000000u) >> 24);
}

void b2_header_init(b2_header_t *h, uint8_t op, uint8_t flags,
                    uint32_t session_id, uint32_t seq_or_size,
                    uint32_t ack_or_offset) {
    h->magic         = B2_MAGIC;
    h->op            = op;
    h->flags         = flags;
    h->session_id    = session_id;
    h->seq_or_size   = seq_or_size;
    h->ack_or_offset = ack_or_offset;
    h->payload_len   = 0;
    h->checksum      = 0;
}

void b2_header_hton(b2_header_t *h) {
    h->magic         = bswap16(h->magic);
    h->session_id    = bswap32(h->session_id);
    h->seq_or_size   = bswap32(h->seq_or_size);
    h->ack_or_offset = bswap32(h->ack_or_offset);
    h->payload_len   = bswap32(h->payload_len);
    h->checksum      = bswap32(h->checksum);
}

int b2_header_ntoh(b2_header_t *h) {
    h->magic         = bswap16(h->magic);
    h->session_id    = bswap32(h->session_id);
    h->seq_or_size   = bswap32(h->seq_or_size);
    h->ack_or_offset = bswap32(h->ack_or_offset);
    h->payload_len   = bswap32(h->payload_len);
    h->checksum      = bswap32(h->checksum);
    return (h->magic == B2_MAGIC) ? 0 : -1;
}

/* ------------------------------------------------------------------
 *  CRC32 (IEEE 802.3 polynomial 0xEDB88320, reflected)
 * ------------------------------------------------------------------ */
static uint32_t crc32_table[256];
static int      crc32_table_built = 0;

static void crc32_build_table(void) {
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) {
            c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
        crc32_table[i] = c;
    }
    crc32_table_built = 1;
}

uint32_t b2_crc32(const void *data, size_t len) {
    if (!crc32_table_built) crc32_build_table();
    const uint8_t *p = (const uint8_t *)data;
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        c = crc32_table[(c ^ p[i]) & 0xFFu] ^ (c >> 8);
    }
    return c ^ 0xFFFFFFFFu;
}

/* ------------------------------------------------------------------
 *  REQ payload helpers (host order)
 * ------------------------------------------------------------------ */
void b2_req_payload_pack(b2_req_payload_t *out, int direction,
                         const char *name) {
    memset(out, 0, sizeof(*out));
    out->direction = (uint8_t)direction;
    if (name != NULL) {
        strncpy(out->name, name, sizeof(out->name) - 1);
    }
}

int b2_req_payload_unpack(const b2_req_payload_t *in, char *name,
                          size_t name_size) {
    if (in == NULL) return -1;
    if (name != NULL && name_size > 0) {
        strncpy(name, in->name, name_size - 1);
        name[name_size - 1] = '\0';
    }
    return in->direction;
}
