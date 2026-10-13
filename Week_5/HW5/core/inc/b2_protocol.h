#ifndef HW5_B2_PROTOCOL_H
#define HW5_B2_PROTOCOL_H

/* ============================================================
 *  HW5 - Bai 2 : UDP file-transfer protocol (wire format)
 * ============================================================ */

#include <stdint.h>

/* Wire constants ---------------------------------------------------- */
#define B2_MAGIC        0xC0DEu
#define B2_HEADER_LEN   24
#define B2_CHUNK_SIZE   1024
#define B2_MAX_NAME     128
#define B2_WIN_SIZE     16
#define B2_TIMEOUT_MS   1000
#define B2_MAX_RETRIES  10
#define B2_NAME_MAX_LEN B2_MAX_NAME

/* Op codes --------------------------------------------------------- */
enum {
    B2_OP_REQ     = 1,
    B2_OP_READY   = 2,
    B2_OP_DATA    = 3,
    B2_OP_ACK     = 4,
    B2_OP_FIN     = 5,
    B2_OP_FIN_ACK = 6,
    B2_OP_ERROR   = 7,
    B2_OP_PING    = 8
};

/* Direction flag carried in REQ ------------------------------------ */
enum {
    B2_DIR_UPLOAD   = 1,
    B2_DIR_DOWNLOAD = 2
};

/* Flag bits -------------------------------------------------------- */
#define B2_FLAG_EOB    0x01   /* last data chunk of the body        */
#define B2_FLAG_RST    0x02   /* reset the session                   */
#define B2_FLAG_NEED_ACK 0x04 /* request a reply (used by REQ, FIN) */

/* Error codes returned via op=ERROR -------------------------------- */
enum {
    B2_ERR_UNKNOWN_SESSION = 1,
    B2_ERR_FILE_NOT_FOUND  = 2,
    B2_ERR_FILE_EXISTS     = 3,
    B2_ERR_ACCESS_DENIED   = 4,
    B2_ERR_BAD_PACKET      = 5,
    B2_ERR_PROTOCOL        = 6,
    B2_ERR_TIMEOUT         = 7
};

/* On-wire header (network byte order) ----------------------------- */
/* Packed to guarantee no compiler-inserted padding; the on-disk
   layout must match B2_HEADER_LEN byte for byte. */
#if defined(_MSC_VER)
#pragma pack(push, 1)
#endif
typedef struct {
    uint16_t magic;          /* 0xC0DE */
    uint8_t  op;
    uint8_t  flags;
    uint32_t session_id;
    uint32_t seq_or_size;    /* seq for DATA/ACK, size for REQ/READY */
    uint32_t ack_or_offset;  /* ack for ACK, offset for REQ (download) */
    uint32_t payload_len;    /* 0..B2_CHUNK_SIZE */
    uint32_t checksum;       /* CRC32 of header+payload, 0 if no payload */
} b2_header_t;
#if defined(_MSC_VER)
#pragma pack(pop)
#endif

/* Per-REQ extra payload (network byte order) ----------------------- */
#if defined(_MSC_VER)
#pragma pack(push, 1)
#endif
typedef struct {
    uint8_t  direction;      /* B2_DIR_UPLOAD / B2_DIR_DOWNLOAD */
    char     name[B2_MAX_NAME];  /* NUL-terminated filename */
} b2_req_payload_t;
#if defined(_MSC_VER)
#pragma pack(pop)
#endif

/* Helper prototypes ----------------------------------------------- */

/* Initialise a header in host byte order. */
void b2_header_init(b2_header_t *h, uint8_t op, uint8_t flags,
                    uint32_t session_id, uint32_t seq_or_size,
                    uint32_t ack_or_offset);

/* Convert header from host to network byte order. */
void b2_header_hton(b2_header_t *h);

/* Convert header from network to host byte order. Returns 0 on
   success, -1 on bad magic. */
int  b2_header_ntoh(b2_header_t *h);

/* Compute CRC32 over a buffer. */
uint32_t b2_crc32(const void *data, size_t len);

/* Build a REQ payload in network byte order. */
void b2_req_payload_pack(b2_req_payload_t *out, int direction, const char *name);

/* Unpack a REQ payload (must already be in host byte order). */
int  b2_req_payload_unpack(const b2_req_payload_t *in, char *name, size_t name_size);

#endif /* HW5_B2_PROTOCOL_H */
