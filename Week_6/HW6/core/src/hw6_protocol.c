/**
 * hw6_protocol.c - Protocol helpers for HW6 Bai 1 (TCP file encryption).
 */
#include "hw6_protocol.h"
#include "common.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#define sock_errno()   WSAGetLastError()
#define ERR_INTR       WSAEINTR
#else
#include <sys/socket.h>
#include <unistd.h>
#include <netinet/in.h>
#include <errno.h>
#define sock_errno()   errno
#define ERR_INTR       EINTR
#endif

void caesar_transform_buffer(uint8_t *data, size_t len, int key, int decrypt) {
    for (size_t i = 0; i < len; i++) {
        data[i] = (uint8_t)caesar_transform((char)data[i], key, decrypt);
    }
}

int send_protocol_message(int sock, uint8_t opcode, const void *payload, uint16_t length) {
    /* Build header: 1 byte opcode + 2 bytes length (big-endian) */
    uint8_t header[HW6_HEADER_LEN];
    header[0] = opcode;
    header[1] = (uint8_t)((length >> 8) & 0xFF);
    header[2] = (uint8_t)(length & 0xFF);

    /* Send header */
    size_t sent = 0;
    while (sent < HW6_HEADER_LEN) {
#ifdef _WIN32
        int n = send(sock, (const char *)header + sent, (int)(HW6_HEADER_LEN - sent), 0);
#else
        ssize_t n = send(sock, (const char *)header + sent, HW6_HEADER_LEN - sent, 0);
#endif
        if (n < 0) {
            if (sock_errno() == ERR_INTR) continue;
            return -1;
        }
        if (n == 0) return -1;          /* the peer is gone */
        sent += (size_t)n;
    }

    /* Send payload if any */
    if (payload != NULL && length > 0) {
        sent = 0;
        while (sent < length) {
#ifdef _WIN32
            int n = send(sock, (const char *)payload + sent, (int)(length - sent), 0);
#else
            ssize_t n = send(sock, (const char *)payload + sent, length - sent, 0);
#endif
            if (n < 0) {
                if (sock_errno() == ERR_INTR) continue;
                return -1;
            }
            if (n == 0) return -1;
            sent += (size_t)n;
        }
    }

    return 0;
}

int recv_protocol_header(int sock, uint8_t *opcode, uint16_t *length) {
    uint8_t header[HW6_HEADER_LEN];
    size_t received = 0;

    while (received < HW6_HEADER_LEN) {
#ifdef _WIN32
        int n = recv(sock, (char *)header + received, (int)(HW6_HEADER_LEN - received), 0);
#else
        ssize_t n = recv(sock, (char *)header + received, HW6_HEADER_LEN - received, 0);
#endif
        if (n == 0) return 0;  /* EOF */
        if (n < 0) {
            if (sock_errno() == ERR_INTR) continue;
            return -1;
        }
        received += (size_t)n;
    }

    *opcode = header[0];
    *length = (uint16_t)(((uint16_t)header[1] << 8) | (uint16_t)header[2]);

    return (int)received;
}

int recv_payload(int sock, void *buf, uint16_t len) {
    if (len == 0) return 0;

    uint8_t *p = (uint8_t *)buf;
    size_t received = 0;

    while (received < len) {
#ifdef _WIN32
        int n = recv(sock, (char *)p + received, (int)(len - received), 0);
#else
        ssize_t n = recv(sock, (char *)p + received, len - received, 0);
#endif
        if (n == 0) return 0;  /* EOF */
        if (n < 0) {
            if (sock_errno() == ERR_INTR) continue;
            return -1;
        }
        received += (size_t)n;
    }

    return (int)received;
}

int parse_key_from_payload(const void *payload, uint16_t length, int *key_out) {
    if (payload == NULL || length == 0 || key_out == NULL) {
        return -1;
    }

    /* Copy payload to a null-terminated buffer for parsing */
    char key_str[HW6_KEY_MAX_LEN + 1];
    size_t copy_len = (length < HW6_KEY_MAX_LEN) ? length : HW6_KEY_MAX_LEN;
    memcpy(key_str, payload, copy_len);
    key_str[copy_len] = '\0';

    /* Parse the integer key */
    char *end = NULL;
    long key = strtol(key_str, &end, 10);
    if (end == key_str || *end != '\0') {
        /* Key is not a valid number */
        return -1;
    }

    *key_out = (int)key;
    return 0;
}
