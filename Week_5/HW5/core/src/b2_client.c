/**
 * b2_client.c - UDP file-transfer client for HW5 - Bai 2.
 *
 *   $ ./client_b2 <server_ip> <port> upload   <local_file>
 *   $ ./client_b2 <server_ip> <port> download <remote_name> <out_file>
 *
 * Uses a sliding window of B2_WIN_SIZE chunks, retransmitting on
 * timeout up to B2_MAX_RETRIES times per chunk.
 */
#include "common.h"
#include "b2_protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>

#include <winsock2.h>
#include <ws2tcpip.h>

typedef struct {
    int     in_use;
    uint32_t seq;
    uint8_t data[B2_CHUNK_SIZE];
    uint32_t len;
    int     retries;
} pending_chunk_t;

/* ------------------------------------------------------------------ */
static int send_packet(SOCKET sock, const struct sockaddr_in *peer,
                       int peer_len, const b2_header_t *h,
                       const void *payload, uint32_t payload_len) {
    char buf[B2_HEADER_LEN + B2_CHUNK_SIZE];
    b2_header_t tmp = *h;
    tmp.payload_len = payload_len;
    tmp.checksum    = 0;
    /* The receiver computes the CRC over the bytes as they appear on
       the wire (i.e. in network byte order), so we must do the same
       here. Build the network-order header, append the payload, then
       CRC32 the whole thing. The checksum field itself stays 0 while
       computing CRC. */
    b2_header_t onwire = tmp;
    b2_header_hton(&onwire);
    memcpy(buf, &onwire, B2_HEADER_LEN);
    if (payload_len > 0) memcpy(buf + B2_HEADER_LEN, payload, payload_len);
    uint32_t crc = b2_crc32(buf, B2_HEADER_LEN + payload_len);
    /* Patch the checksum into the on-wire header (big endian).
       Layout (packed): magic[0..2) op[2] flags[3] session_id[4..8)
       seq_or_size[8..12) ack_or_offset[12..16) payload_len[16..20)
       checksum[20..24) */
    buf[20] = (char)((crc >> 24) & 0xFF);
    buf[21] = (char)((crc >> 16) & 0xFF);
    buf[22] = (char)((crc >>  8) & 0xFF);
    buf[23] = (char)( crc        & 0xFF);
    int sent = sendto(sock, buf, (int)(B2_HEADER_LEN + payload_len), 0,
                      (const struct sockaddr *)peer, peer_len);
    return (sent == B2_HEADER_LEN + (int)payload_len) ? 0 : -1;
}

static int recv_packet(SOCKET sock, b2_header_t *h_out, uint8_t *payload,
                       uint32_t *payload_len, struct sockaddr_in *peer,
                       int *peer_len, int timeout_ms) {
    if (h_out) memset(h_out, 0, sizeof(*h_out));
    if (payload_len) *payload_len = 0;
    DWORD t = (DWORD)timeout_ms;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&t, sizeof(t));
    char buf[B2_HEADER_LEN + B2_CHUNK_SIZE + sizeof(b2_req_payload_t)];
    int n = 0;
    struct sockaddr_in dummy_peer;
    int dummy_len = sizeof(dummy_peer);
    struct sockaddr *ppeer = (peer != NULL) ? (struct sockaddr *)peer
                                            : (struct sockaddr *)&dummy_peer;
    int *ppeer_len = (peer != NULL) ? peer_len : &dummy_len;
    /* Retry briefly to ride out a transient ECONNRESET (WSAECONNRESET) that
       Windows delivers when the previous request's socket was closed and
       the kernel reports an ICMP error for a queued datagram. */
    for (int retry = 0; retry < 5; ++retry) {
        n = recvfrom(sock, buf, sizeof(buf), 0, ppeer, ppeer_len);
        if (n != SOCKET_ERROR) break;
        int e = WSAGetLastError();
        if (e == WSAETIMEDOUT) return 0;
        if (e != WSAECONNRESET && e != WSAEINTR) return -1;
        Sleep(20);
    }
    if (n == SOCKET_ERROR) return -1;
    if (n < B2_HEADER_LEN) return -1;
    b2_header_t h;
    memcpy(&h, buf, B2_HEADER_LEN);
    if (b2_header_ntoh(&h) != 0) return -1;
    if (h.payload_len > 0) {
        if ((int)h.payload_len > n - B2_HEADER_LEN) return -1;
        /* Recompute CRC over the wire bytes with the checksum field
           forced to zero (same convention the sender uses). */
        buf[20] = buf[21] = buf[22] = buf[23] = 0;
        uint32_t expected = b2_crc32(buf, B2_HEADER_LEN + h.payload_len);
        if (h.checksum != expected) return -1;
        memcpy(payload, buf + B2_HEADER_LEN, h.payload_len);
    }
    *payload_len = h.payload_len;
    *h_out = h;
    return 1;
}

static int parse_port(const char *s, int *out) {
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || v <= 0 || v > 65535) return -1;
    *out = (int)v;
    return 0;
}

/* ------------------------------------------------------------------
 *  Upload
 * ------------------------------------------------------------------ */

static int do_upload(SOCKET sock, const struct sockaddr_in *peer, int peer_len,
                     const char *name, const char *local_path) {
    FILE *fp = fopen(local_path, "rb");
    if (fp == NULL) {
        fprintf(stderr, "Error: cannot open '%s'\n", local_path);
        return -1;
    }
    fseek(fp, 0, SEEK_END);
    long fsize = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (fsize < 0) fsize = 0;
    uint32_t total_chunks = (uint32_t)((fsize + B2_CHUNK_SIZE - 1) / B2_CHUNK_SIZE);

    /* Send only the file's basename, not the full local path. */
    const char *slash = strrchr(name, '\\');
    if (slash == NULL) slash = strrchr(name, '/');
    const char *remote_name = (slash != NULL) ? slash + 1 : name;

    b2_req_payload_t req;
    b2_req_payload_pack(&req, B2_DIR_UPLOAD, remote_name);

    b2_header_t h;
    b2_header_init(&h, B2_OP_REQ, 0, 0, (uint32_t)fsize, 0);
    int sr = send_packet(sock, peer, peer_len, &h, &req, (uint32_t)sizeof(req));
    fprintf(stderr, "[cli] sendto REQ -> %d (last_err=%d)\n", sr, WSAGetLastError());
    if (sr != 0) {
        fclose(fp);
        return -1;
    }
    printf("[cli] REQ upload %s (%ld bytes, %u chunks) sent\n",
           remote_name, fsize, total_chunks);

    b2_header_t rep;
    uint8_t     pl[B2_CHUNK_SIZE];
    uint32_t    pl_len = 0;
    if (recv_packet(sock, &rep, pl, &pl_len, NULL, NULL, 5000) <= 0 ||
        rep.op != B2_OP_READY) {
        fprintf(stderr, "Error: no READY from server\n");
        fclose(fp);
        return -1;
    }
    uint32_t sid = rep.session_id;
    printf("[cli] READY sid=%u size=%u\n", sid, rep.seq_or_size);

    pending_chunk_t win[B2_WIN_SIZE];
    memset(win, 0, sizeof(win));
    uint32_t next_seq      = 0;
    uint32_t highest_sent  = 0;
    uint32_t highest_acked = 0;
    int      finished      = 0;

    while (!finished) {
        /* Fill the window */
        while (highest_sent < total_chunks &&
               (next_seq - highest_acked) < B2_WIN_SIZE) {
            int slot = (int)(next_seq % B2_WIN_SIZE);
            if (!win[slot].in_use) {
                win[slot].in_use  = 1;
                win[slot].seq     = next_seq;
                size_t n = fread(win[slot].data, 1, B2_CHUNK_SIZE, fp);
                win[slot].len     = (uint32_t)n;
                win[slot].retries = 0;
                uint8_t flags = ((next_seq + 1) >= total_chunks)
                                    ? B2_FLAG_EOB : 0;
                b2_header_init(&h, B2_OP_DATA, flags, sid, next_seq, 0);
                send_packet(sock, peer, peer_len, &h,
                            win[slot].data, win[slot].len);
                printf("[cli] DATA seq=%u len=%u%s\n",
                       next_seq, (unsigned)n,
                       (flags & B2_FLAG_EOB) ? " EOB" : "");
                highest_sent = next_seq + 1;
            }
            next_seq++;
        }

        /* Wait for an ACK */
        b2_header_t ack;
        uint8_t     apl[B2_CHUNK_SIZE];
        uint32_t    apl_len = 0;
        int got = recv_packet(sock, &ack, apl, &apl_len, NULL, NULL,
                              B2_TIMEOUT_MS);
        if (got < 0) continue;
        if (got == 0) {
            /* timeout: retransmit in-flight chunks */
            for (int i = 0; i < B2_WIN_SIZE; ++i) {
                if (win[i].in_use) {
                    win[i].retries++;
                    if (win[i].retries > B2_MAX_RETRIES) {
                        fprintf(stderr, "Error: chunk seq=%u timed out\n",
                                win[i].seq);
                        fclose(fp);
                        return -1;
                    }
                    uint8_t flags = ((win[i].seq + 1) >= total_chunks)
                                        ? B2_FLAG_EOB : 0;
                    b2_header_init(&h, B2_OP_DATA, flags, sid, win[i].seq, 0);
                    send_packet(sock, peer, peer_len, &h,
                                win[i].data, win[i].len);
                    printf("[cli] RTM seq=%u retry=%d\n",
                           win[i].seq, win[i].retries);
                }
            }
            continue;
        }
        if (ack.op == B2_OP_ACK) {
            uint32_t acked = ack.ack_or_offset;
            for (int i = 0; i < B2_WIN_SIZE; ++i) {
                if (win[i].in_use && win[i].seq < acked) {
                    win[i].in_use = 0;
                }
            }
            highest_acked = acked;
            if (highest_acked >= total_chunks) finished = 1;
        } else if (ack.op == B2_OP_ERROR) {
            fprintf(stderr, "Error from server: code=%u\n",
                    ack.ack_or_offset);
            fclose(fp);
            return -1;
        }
    }
    fclose(fp);

    b2_header_init(&h, B2_OP_FIN, 0, sid, 0, 0);
    send_packet(sock, peer, peer_len, &h, NULL, 0);
    printf("[cli] FIN sent\n");
    return 0;
}

/* ------------------------------------------------------------------
 *  Download
 * ------------------------------------------------------------------ */
static int do_download(SOCKET sock, const struct sockaddr_in *peer,
                       int peer_len, const char *name, const char *out_path) {
    b2_req_payload_t req;
    b2_req_payload_pack(&req, B2_DIR_DOWNLOAD, name);

    b2_header_t h;
    b2_header_init(&h, B2_OP_REQ, 0, 0, 0, 0);
    if (send_packet(sock, peer, peer_len, &h, &req, (uint32_t)sizeof(req)) != 0) {
        return -1;
    }
    printf("[cli] REQ download %s sent\n", name);

    b2_header_t rep;
    uint8_t     pl[B2_CHUNK_SIZE];
    uint32_t    pl_len = 0;
    if (recv_packet(sock, &rep, pl, &pl_len, NULL, NULL, 5000) <= 0 ||
        rep.op != B2_OP_READY) {
        fprintf(stderr, "Error: no READY from server\n");
        return -1;
    }
    uint32_t sid  = rep.session_id;
    uint32_t size = rep.seq_or_size;
    printf("[cli] READY sid=%u size=%u\n", sid, size);

    if (size == 0) {
        printf("[cli] remote file is empty\n");
        FILE *fp0 = fopen(out_path, "wb");
        if (fp0 != NULL) fclose(fp0);
        b2_header_init(&h, B2_OP_FIN, 0, sid, 0, 0);
        send_packet(sock, peer, peer_len, &h, NULL, 0);
        return 0;
    }

    /* The server waits for our first ACK before pushing any DATA
       (see docs/PROTOCOL_DESIGN.md). Send a "start from 0" ACK so
       it knows we are ready. */
    b2_header_init(&h, B2_OP_ACK, 0, sid, 0, 0);
    send_packet(sock, peer, peer_len, &h, NULL, 0);

    FILE *fp = fopen(out_path, "wb");
    if (fp == NULL) {
        fprintf(stderr, "Error: cannot create '%s'\n", out_path);
        return -1;
    }

    uint32_t bytes_seen = 0;
    int      finished   = 0;
    int      no_progress_count = 0;

    while (!finished) {
        b2_header_t dh;
        uint8_t     dpl[B2_CHUNK_SIZE];
        uint32_t    dpl_len = 0;
        int r = recv_packet(sock, &dh, dpl, &dpl_len, NULL, NULL, 3000);
        if (r < 0) continue;
        if (r == 0) {
            /* No packet within 3s - either file fully received or
               server stalled. If we already have all bytes, finish. */
            if (bytes_seen >= size) { finished = 1; break; }
            if (++no_progress_count > 3) {
                fprintf(stderr, "Error: download timeout after %u bytes\n",
                        bytes_seen);
                fclose(fp);
                return -1;
            }
            continue;
        }
        if (dh.op == B2_OP_ERROR) {
            fprintf(stderr, "Error: server code %u\n", dh.ack_or_offset);
            fclose(fp);
            return -1;
        }
        if (dh.op != B2_OP_DATA) continue;

        no_progress_count = 0;
        fwrite(dpl, 1, dpl_len, fp);
        bytes_seen += dpl_len;
        b2_header_init(&h, B2_OP_ACK, 0, sid, 0, dh.seq_or_size + 1);
        send_packet(sock, peer, peer_len, &h, NULL, 0);
        printf("[cli] DATA seq=%u len=%u%s bytes=%u/%u\n",
               dh.seq_or_size, dpl_len,
               (dh.flags & B2_FLAG_EOB) ? " EOB" : "",
               bytes_seen, size);
        if ((dh.flags & B2_FLAG_EOB) || bytes_seen >= size) finished = 1;
    }

    fclose(fp);
    printf("[cli] download done (%u bytes)\n", bytes_seen);

    b2_header_init(&h, B2_OP_FIN, 0, sid, 0, 0);
    send_packet(sock, peer, peer_len, &h, NULL, 0);
    printf("[cli] FIN sent\n");
    return 0;
}

/* ------------------------------------------------------------------ */
int main(int argc, char *argv[]) {
    if (argc < 5) {
        fprintf(stderr,
                "Usage:\n"
                "  %s <ip> <port> upload   <local_file>\n"
                "  %s <ip> <port> download <remote_name> <out_file>\n",
                argv[0], argv[0]);
        return APP_USAGE_ERROR;
    }
    const char *ip   = argv[1];
    int port = 0;
    if (parse_port(argv[2], &port) != 0) {
        fprintf(stderr, "Error: bad port '%s'\n", argv[2]);
        return APP_USAGE_ERROR;
    }
    const char *verb = argv[3];

    WSADATA wsad;
    if (WSAStartup(MAKEWORD(2, 2), &wsad) != 0) return APP_NETWORK_ERROR;

    SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) {
        fprintf(stderr, "socket() failed: %d\n", WSAGetLastError());
        WSACleanup();
        return APP_NETWORK_ERROR;
    }
    /* Bind explicitly to an ephemeral port so the kernel does not pick
       a different port than what was used to send the REQ. */
    struct sockaddr_in local; memset(&local, 0, sizeof(local));
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    local.sin_port = 0;
    if (bind(sock, (struct sockaddr *)&local, sizeof(local)) == SOCKET_ERROR) {
        fprintf(stderr, "bind() failed: %d\n", WSAGetLastError());
        closesocket(sock);
        WSACleanup();
        return APP_NETWORK_ERROR;
    }
    struct sockaddr_in peer;
    memset(&peer, 0, sizeof(peer));
    peer.sin_family = AF_INET;
    peer.sin_port   = htons((u_short)port);
    if (inet_pton(AF_INET, ip, &peer.sin_addr) != 1) {
        fprintf(stderr, "Error: bad IP '%s'\n", ip);
        closesocket(sock);
        WSACleanup();
        return APP_USAGE_ERROR;
    }
    int peer_len = sizeof(peer);

    int rc = -1;
    if (strcmp(verb, "upload") == 0) {
        fprintf(stderr, "[cli] sending upload REQ to %s:%d file=%s\n",
                ip, port, argv[4]);
        rc = do_upload(sock, &peer, peer_len, argv[4], argv[4]);
    } else if (strcmp(verb, "download") == 0 && argc >= 6) {
        rc = do_download(sock, &peer, peer_len, argv[4], argv[5]);
    } else {
        fprintf(stderr, "Error: bad verb '%s' or missing arg\n", verb);
        rc = APP_USAGE_ERROR;
    }
    closesocket(sock);
    WSACleanup();
    return rc;
}
