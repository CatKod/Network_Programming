/**
 * b2_server.c - UDP file-transfer server for HW5 - Bai 2.
 *
 *   $ ./server_b2 <port>     (default HW5_B2_DEFAULT_PORT)
 *
 * Implements the protocol documented in docs/PROTOCOL_DESIGN.md.
 * One thread per UDP session is not needed; we use a select() loop
 * and keep a small session table.
 */
#include "common.h"
#include "logger.h"
#include "b2_protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>

#include <winsock2.h>
#include <ws2tcpip.h>

#define B2_MAX_SESSIONS 32

typedef struct {
    int      in_use;
    uint32_t session_id;
    SOCKET   sock;
    struct sockaddr_in peer;
    int      peer_len;

    int      direction;   /* B2_DIR_UPLOAD / B2_DIR_DOWNLOAD */
    char     name[B2_MAX_NAME];
    uint32_t size;        /* expected bytes (upload) or file size (download) */
    uint32_t next_seq;    /* upload: seq to send; download: seq to expect */

    FILE    *fp;
    uint32_t bytes_seen;  /* upload only */
} session_t;

static session_t g_sessions[B2_MAX_SESSIONS];
static uint32_t  g_next_sid = 1;

/* ------------------------------------------------------------------ */
static session_t *find_session(uint32_t sid) {
    for (int i = 0; i < B2_MAX_SESSIONS; ++i) {
        if (g_sessions[i].in_use && g_sessions[i].session_id == sid) {
            return &g_sessions[i];
        }
    }
    return NULL;
}

static session_t *alloc_session(void) {
    for (int i = 0; i < B2_MAX_SESSIONS; ++i) {
        if (!g_sessions[i].in_use) {
            memset(&g_sessions[i], 0, sizeof(g_sessions[i]));
            g_sessions[i].in_use = 1;
            g_sessions[i].session_id = g_next_sid++;
            if (g_next_sid == 0) g_next_sid = 1;   /* skip 0 */
            return &g_sessions[i];
        }
    }
    return NULL;
}

static void close_session(session_t *s) {
    if (s == NULL) return;
    if (s->fp != NULL) { fclose(s->fp); s->fp = NULL; }
    s->in_use = 0;
}

/* ------------------------------------------------------------------ */
static int send_packet(SOCKET sock, const struct sockaddr_in *peer,
                       int peer_len, const b2_header_t *h,
                       const void *payload, uint32_t payload_len) {
    char buf[B2_HEADER_LEN + B2_CHUNK_SIZE];
    b2_header_t tmp = *h;
    tmp.payload_len = payload_len;
    tmp.checksum    = 0;
    /* Receiver checks CRC over the on-wire (network order) bytes, so
       we must do the same: build the on-wire header, append payload,
       compute CRC, patch it into the header bytes. */
    b2_header_t onwire = tmp;
    b2_header_hton(&onwire);
    memcpy(buf, &onwire, B2_HEADER_LEN);
    if (payload_len > 0) {
        memcpy(buf + B2_HEADER_LEN, payload, payload_len);
    }
    uint32_t crc = b2_crc32(buf, B2_HEADER_LEN + payload_len);
    /* Layout (packed): see b2_protocol.h. Checksum is at offset 20. */
    buf[20] = (char)((crc >> 24) & 0xFF);
    buf[21] = (char)((crc >> 16) & 0xFF);
    buf[22] = (char)((crc >>  8) & 0xFF);
    buf[23] = (char)( crc        & 0xFF);
    int sent = sendto(sock, buf, (int)(B2_HEADER_LEN + payload_len), 0,
                      (const struct sockaddr *)peer, peer_len);
    return (sent == B2_HEADER_LEN + (int)payload_len) ? 0 : -1;
}

static void send_error(SOCKET sock, const struct sockaddr_in *peer,
                       int peer_len, uint32_t sid, uint32_t code) {
    b2_header_t h;
    b2_header_init(&h, B2_OP_ERROR, 0, sid, 0, code);
    send_packet(sock, peer, peer_len, &h, NULL, 0);
}

/* ------------------------------------------------------------------ */
/* Forward declarations */
static int  handle_req(SOCKET sock, const struct sockaddr_in *peer,
                       int peer_len, const b2_header_t *h,
                       const uint8_t *payload);
static void handle_data_upload(session_t *s, const b2_header_t *h,
                               const uint8_t *payload);
static void handle_data_download(session_t *s, const b2_header_t *h);
static void handle_fin(SOCKET sock, const struct sockaddr_in *peer,
                       int peer_len, const b2_header_t *h);

static int handle_req(SOCKET sock, const struct sockaddr_in *peer,
                      int peer_len, const b2_header_t *h,
                      const uint8_t *payload) {
    if (payload == NULL || h->payload_len < sizeof(b2_req_payload_t)) {
        send_error(sock, peer, peer_len, 0, B2_ERR_BAD_PACKET);
        return -1;
    }
    b2_req_payload_t req;
    memcpy(&req, payload, sizeof(req));
    int dir = b2_req_payload_unpack(&req, NULL, 0);

    session_t *s = alloc_session();
    if (s == NULL) {
        send_error(sock, peer, peer_len, 0, B2_ERR_PROTOCOL);
        return -1;
    }
    s->sock      = sock;
    s->peer      = *peer;
    s->peer_len  = peer_len;
    s->direction = dir;
    /* req.name is a fixed-size buffer; copy the whole field. */
    memcpy(s->name, req.name, sizeof(s->name));
    s->name[sizeof(s->name) - 1] = '\0';
    s->size      = h->seq_or_size;

    char path[512];
    if (dir == B2_DIR_UPLOAD) {
        /* Save uploads under server_storage/ */
        snprintf(path, sizeof(path), "%s/%s", SERVER_STORAGE_DIR, s->name);
        s->fp = fopen(path, "wb");
        if (s->fp == NULL) {
            send_error(sock, peer, peer_len, s->session_id, B2_ERR_ACCESS_DENIED);
            close_session(s);
            return -1;
        }
    } else {
        /* Download = read from server_storage/ */
        snprintf(path, sizeof(path), "%s/%s", SERVER_STORAGE_DIR, s->name);
        s->fp = fopen(path, "rb");
        if (s->fp == NULL) {
            send_error(sock, peer, peer_len, s->session_id,
                       B2_ERR_FILE_NOT_FOUND);
            close_session(s);
            return -1;
        }
        fseek(s->fp, 0, SEEK_END);
        long fsize = ftell(s->fp);
        fseek(s->fp, h->ack_or_offset, SEEK_SET);
        s->size = (fsize > 0) ? (uint32_t)fsize : 0;
    }
    s->next_seq = 0;

    /* Reply READY with sid and size */
    b2_header_t rep;
    b2_header_init(&rep, B2_OP_READY, 0, s->session_id,
                   s->size, h->ack_or_offset);
    send_packet(sock, peer, peer_len, &rep, NULL, 0);
    fprintf(stderr,
            "[b2-srv] REQ from peer accepted sid=%u dir=%d name='%s' size=%u\n",
            s->session_id, s->direction, s->name, s->size);
    return 0;
}

static void handle_data_upload(session_t *s, const b2_header_t *h,
                               const uint8_t *payload) {
    if (h->seq_or_size != s->next_seq) {
        /* out-of-order or duplicate - re-ACK what we expect */
        b2_header_t ack;
        b2_header_init(&ack, B2_OP_ACK, 0, s->session_id, 0, s->next_seq);
        send_packet(s->sock, &s->peer, s->peer_len, &ack, NULL, 0);
        return;
    }
    if (payload != NULL && h->payload_len > 0 && s->fp != NULL) {
        fwrite(payload, 1, h->payload_len, s->fp);
    }
    s->next_seq++;
    s->bytes_seen += h->payload_len;

    b2_header_t ack;
    b2_header_init(&ack, B2_OP_ACK, 0, s->session_id, 0, s->next_seq);
    send_packet(s->sock, &s->peer, s->peer_len, &ack, NULL, 0);

    if ((h->flags & B2_FLAG_EOB) || s->bytes_seen >= s->size) {
        fclose(s->fp);
        s->fp = NULL;
    }
}

static void handle_data_download(session_t *s, const b2_header_t *h) {
    /* Server is the sender here. We get ACK from the client. */
    if (h->ack_or_offset > s->next_seq) {
        s->next_seq = h->ack_or_offset;   /* advance window */
    }
    if (s->next_seq * B2_CHUNK_SIZE >= s->size || s->fp == NULL) {
        fprintf(stderr, "[b2-srv] handle_data_download: done (next=%u size=%u fp=%p)\n",
                s->next_seq, s->size, (void*)s->fp);
        return;   /* done */
    }
    uint8_t chunk[B2_CHUNK_SIZE];
    size_t  n = fread(chunk, 1, B2_CHUNK_SIZE, s->fp);
    if (n == 0 && s->next_seq * B2_CHUNK_SIZE < s->size) {
        send_error(s->sock, &s->peer, s->peer_len, s->session_id,
                   B2_ERR_PROTOCOL);
        return;
    }
    uint8_t flags = (s->next_seq * B2_CHUNK_SIZE + n >= s->size)
                        ? B2_FLAG_EOB : 0;
    b2_header_t dh;
    b2_header_init(&dh, B2_OP_DATA, flags, s->session_id,
                   s->next_seq, 0);
    send_packet(s->sock, &s->peer, s->peer_len, &dh, chunk, (uint32_t)n);
    s->next_seq++;   /* speculative; corrected by next ACK */
}

static void handle_fin(SOCKET sock, const struct sockaddr_in *peer,
                       int peer_len, const b2_header_t *h) {
    session_t *s = find_session(h->session_id);
    if (s == NULL) {
        send_error(sock, peer, peer_len, h->session_id,
                   B2_ERR_UNKNOWN_SESSION);
        return;
    }
    b2_header_t rep;
    b2_header_init(&rep, B2_OP_FIN_ACK, 0, s->session_id, 0, 0);
    send_packet(sock, peer, peer_len, &rep, NULL, 0);
    close_session(s);
}

/* ------------------------------------------------------------------ */
static int parse_port(const char *s, int *out) {
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || v <= 0 || v > 65535) return -1;
    *out = (int)v;
    return 0;
}

int main(int argc, char *argv[]) {
    int port = HW5_B2_DEFAULT_PORT;
    if (argc >= 2) {
        if (parse_port(argv[1], &port) != 0) {
            fprintf(stderr, "Usage: %s [port]\n", argv[0]);
            return APP_USAGE_ERROR;
        }
    }

    WSADATA wsad;
    if (WSAStartup(MAKEWORD(2, 2), &wsad) != 0) {
        fprintf(stderr, "WSAStartup failed\n");
        return APP_NETWORK_ERROR;
    }

    SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) {
        fprintf(stderr, "socket() failed: %d\n", WSAGetLastError());
        WSACleanup();
        return APP_NETWORK_ERROR;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons((u_short)port);
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) ==
        SOCKET_ERROR) {
        fprintf(stderr, "bind() failed: %d\n", WSAGetLastError());
        closesocket(sock);
        WSACleanup();
        return APP_NETWORK_ERROR;
    }
    fprintf(stderr, "[b2-srv] UDP file server on 0.0.0.0:%d\n", port);

    /* Make recv blocking with a small timeout so we can periodically
       service the download path. */
    DWORD timeout = 200;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout,
               sizeof(timeout));
    fprintf(stderr, "[b2-srv] SO_RCVTIMEO set to %u ms\n", (unsigned)timeout);

    while (1) {
        char buf[B2_HEADER_LEN + B2_CHUNK_SIZE + sizeof(b2_req_payload_t)];
        struct sockaddr_in peer;
        int peer_len = sizeof(peer);
        int n = recvfrom(sock, buf, sizeof(buf), 0,
                         (struct sockaddr *)&peer, &peer_len);
        if (n == SOCKET_ERROR) {
            int e = WSAGetLastError();
            if (e == WSAETIMEDOUT || e == WSAEINTR) continue;
            fprintf(stderr, "recvfrom() failed: %d (n=%d)\n", e, n);
            continue;
        }
        if (n < B2_HEADER_LEN) {
            send_error(sock, &peer, peer_len, 0, B2_ERR_BAD_PACKET);
            continue;
        }

        b2_header_t h;
        memcpy(&h, buf, B2_HEADER_LEN);
        if (b2_header_ntoh(&h) != 0) {
            send_error(sock, &peer, peer_len, 0, B2_ERR_BAD_PACKET);
            continue;
        }
        if (h.payload_len > B2_CHUNK_SIZE + sizeof(b2_req_payload_t)) {
            send_error(sock, &peer, peer_len, 0, B2_ERR_BAD_PACKET);
            continue;
        }
        uint8_t payload[B2_CHUNK_SIZE + sizeof(b2_req_payload_t)];
        if (h.payload_len > 0) {
            memcpy(payload, buf + B2_HEADER_LEN, h.payload_len);
            /* Sender computed CRC with checksum=0 on the wire, so we
               must do the same here before validating. */
            char tmp_buf[B2_HEADER_LEN + B2_CHUNK_SIZE + sizeof(b2_req_payload_t)];
            memcpy(tmp_buf, buf, B2_HEADER_LEN + h.payload_len);
            memset(tmp_buf + 20, 0, 4);
            uint32_t expected = b2_crc32(tmp_buf, B2_HEADER_LEN + h.payload_len);
            if (h.checksum != expected) {
                send_error(sock, &peer, peer_len, h.session_id,
                           B2_ERR_BAD_PACKET);
                continue;
            }
        }

        char peerstr[64];
        snprintf(peerstr, sizeof(peerstr), "%s:%d",
                 inet_ntoa(peer.sin_addr), ntohs(peer.sin_port));
        fprintf(stderr, "[b2-srv] from %s op=%u sid=%u seq=%u ack=%u plen=%u\n",
                peerstr, h.op, h.session_id, h.seq_or_size,
                h.ack_or_offset, h.payload_len);
        (void)peerstr;

        switch (h.op) {
        case B2_OP_REQ: {
            int rc = handle_req(sock, &peer, peer_len, &h,
                                (h.payload_len > 0) ? payload : NULL);
            if (rc != 0) {
                fprintf(stderr, "[b2-srv] handle_req returned %d\n", rc);
            }
            break;
        }
        case B2_OP_DATA: {
            session_t *s = find_session(h.session_id);
            if (s == NULL) {
                send_error(sock, &peer, peer_len, h.session_id,
                           B2_ERR_UNKNOWN_SESSION);
                break;
            }
            if (s->direction == B2_DIR_UPLOAD) {
                handle_data_upload(s, &h,
                    (h.payload_len > 0) ? payload : NULL);
            } else {
                handle_data_download(s, &h);
            }
            break;
        }
        case B2_OP_FIN:
            handle_fin(sock, &peer, peer_len, &h);
            break;
        case B2_OP_ACK: {
            session_t *s = find_session(h.session_id);
            if (s != NULL && s->direction == B2_DIR_DOWNLOAD) {
                handle_data_download(s, &h);
            }
            break;
        }
        default:
            /* ignore other ops in the demo server */
            break;
        }
    }
    /* never reached */
    closesocket(sock);
    WSACleanup();
    return APP_OK;
}
