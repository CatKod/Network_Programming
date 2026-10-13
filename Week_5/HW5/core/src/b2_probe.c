/* b2_probe.c - Test client that sends a REQ via UDP. */
#include "b2_protocol.h"

#include <stdio.h>
#include <string.h>

#include <winsock2.h>
#include <ws2tcpip.h>

#pragma comment(lib, "ws2_32.lib")

int main(int argc, char *argv[]) {
    const char *ip      = (argc >= 2) ? argv[1] : "127.0.0.1";
    int port            = (argc >= 3) ? atoi(argv[2]) : 5600;
    const char *name    = (argc >= 4) ? argv[3] : "hello.txt";
    uint32_t size       = (argc >= 5) ? (uint32_t)atol(argv[4]) : 5000;
    int direction       = (argc >= 6) ? atoi(argv[5]) : B2_DIR_UPLOAD;
    int extra_acks      = (argc >= 7) ? atoi(argv[6]) : 0;

    WSADATA w;
    if (WSAStartup(MAKEWORD(2, 2), &w) != 0) return 1;

    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) { fprintf(stderr, "socket err\n"); return 1; }

    struct sockaddr_in peer; memset(&peer, 0, sizeof(peer));
    peer.sin_family = AF_INET;
    peer.sin_port   = htons((u_short)port);
    inet_pton(AF_INET, ip, &peer.sin_addr);

    b2_req_payload_t req;
    b2_req_payload_pack(&req, direction, name);

    b2_header_t h;
    b2_header_init(&h, B2_OP_REQ, 0, 0, size, 0);
    h.payload_len = (uint32_t)sizeof(req);

    char buf[B2_HEADER_LEN + sizeof(req)];
    b2_header_t onwire = h;
    b2_header_hton(&onwire);
    memcpy(buf, &onwire, B2_HEADER_LEN);
    memcpy(buf + B2_HEADER_LEN, &req, sizeof(req));
    uint32_t crc = b2_crc32(buf, sizeof(buf));
    buf[20] = (char)((crc >> 24) & 0xFF);
    buf[21] = (char)((crc >> 16) & 0xFF);
    buf[22] = (char)((crc >>  8) & 0xFF);
    buf[23] = (char)( crc        & 0xFF);

    fprintf(stderr, "Sending %d bytes (crc=%08X, payload=%u, dir=%d, size=%u)\n",
            (int)sizeof(buf), crc, h.payload_len, direction, h.seq_or_size);
    fprintf(stderr, "  pre-hton: magic=%X seq_or_size=%u\n", h.magic, h.seq_or_size);
    sendto(s, buf, sizeof(buf), 0, (struct sockaddr *)&peer, sizeof(peer));

    char rbuf[2048];
    struct sockaddr_in rpeer; int rlen = sizeof(rpeer);
    DWORD to = 5000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&to, sizeof(to));

    for (int k = 0; k <= extra_acks; ++k) {
        int n = recvfrom(s, rbuf, sizeof(rbuf), 0,
                         (struct sockaddr *)&rpeer, &rlen);
        if (n <= 0) {
            fprintf(stderr, "no reply (k=%d, n=%d, err=%d)\n", k, n, WSAGetLastError());
            break;
        }
        b2_header_t rh;
        memcpy(&rh, rbuf, B2_HEADER_LEN);
        b2_header_ntoh(&rh);
        fprintf(stderr, "Reply k=%d n=%d op=%u sid=%u seq=%u ack=%u\n",
                k, n, rh.op, rh.session_id, rh.seq_or_size, rh.ack_or_offset);
        if (rh.op == B2_OP_DATA) {
            /* send an ACK so the server pushes the next chunk */
            b2_header_t ack;
            b2_header_init(&ack, B2_OP_ACK, 0, rh.session_id, 0, rh.seq_or_size + 1);
            char abuf[B2_HEADER_LEN];
            b2_header_t aon = ack;
            b2_header_hton(&aon);
            memcpy(abuf, &aon, B2_HEADER_LEN);
            abuf[20] = abuf[21] = abuf[22] = abuf[23] = 0; /* CRC for 0-byte payload */
            uint32_t ac = b2_crc32(abuf, B2_HEADER_LEN);
            abuf[20] = (char)((ac >> 24) & 0xFF);
            abuf[21] = (char)((ac >> 16) & 0xFF);
            abuf[22] = (char)((ac >>  8) & 0xFF);
            abuf[23] = (char)( ac        & 0xFF);
            sendto(s, abuf, B2_HEADER_LEN, 0, (struct sockaddr *)&rpeer, rlen);
        }
    }
    closesocket(s);
    WSACleanup();
    return 0;
}
