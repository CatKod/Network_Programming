/**
 * hw7_protocol.c - Protocol helpers for HW7 Bai 1 (TCP file encryption).
 *
 * Everything that can block uses poll() so the server can multiplex many
 * clients on a single thread.
 */
#include "hw7_protocol.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#define sock_errno()   WSAGetLastError()
#define ERR_INTR       WSAEINTR
#define ERR_WOULDBLOCK WSAEWOULDBLOCK
#define ERR_AGAIN      WSAEWOULDBLOCK
#else
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#define sock_errno()   errno
#define ERR_INTR       EINTR
#define ERR_WOULDBLOCK EWOULDBLOCK
#define ERR_AGAIN      EAGAIN
#endif

void caesar_transform_buffer(uint8_t *data, size_t len, int key, int decrypt) {
    for (size_t i = 0; i < len; i++) {
        data[i] = (uint8_t)caesar_transform((char)data[i], key, decrypt);
    }
}

int hw7_parse_header(const uint8_t *header, uint8_t *opcode, uint16_t *length) {
    if (header == NULL || opcode == NULL || length == NULL) return -1;
    *opcode = header[0];
    *length = (uint16_t)(((uint16_t)header[1] << 8) | (uint16_t)header[2]);
    return 0;
}

int hw7_build_header(uint8_t *header, uint8_t opcode, uint16_t length) {
    if (header == NULL) return -1;
    header[0] = opcode;
    header[1] = (uint8_t)((length >> 8) & 0xFF);
    header[2] = (uint8_t)(length & 0xFF);
    return 0;
}

int hw7_parse_key(const void *payload, uint16_t length, int *key_out) {
    if (payload == NULL || length == 0 || key_out == NULL) return -1;

    char key_str[HW7_KEY_MAX_LEN + 1];
    size_t copy_len = (length < HW7_KEY_MAX_LEN) ? length : HW7_KEY_MAX_LEN;
    memcpy(key_str, payload, copy_len);
    key_str[copy_len] = '\0';

    char *end = NULL;
    long key = strtol(key_str, &end, 10);
    if (end == key_str || *end != '\0') return -1;

    *key_out = (int)key;
    return 0;
}

/* ------------------------------------------------------------------ */
/* poll() wrapper: waits for the socket to become ready.                */
/* Returns the revents mask, or -1 on a fatal error.                   */
/* ------------------------------------------------------------------ */
int hw7_poll_wait(hw7_socket_t fd, short events, int timeout_ms) {
#ifdef _WIN32
    WSAPOLLFD pfd;
    pfd.fd     = (SOCKET)fd;
    pfd.events  = events;
    pfd.revents = 0;

    int rc = WSAPoll(&pfd, 1, timeout_ms);
    if (rc == SOCKET_ERROR) {
        int err = WSAGetLastError();
        if (err == WSAEINTR) return 0;   /* interrupted: let the caller retry */
        return -1;
    }
    if (rc == 0) return 0;               /* timeout */
    return (int)pfd.revents;
#else
    struct pollfd pfd;
    pfd.fd      = fd;
    pfd.events  = events;
    pfd.revents = 0;

    int rc = poll(&pfd, 1, timeout_ms);
    if (rc < 0) {
        if (errno == EINTR) return 0;
        return -1;
    }
    if (rc == 0) return 0;               /* timeout */
    return (int)pfd.revents;
#endif
}

int hw7_send_all(hw7_socket_t fd, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t sent = 0;

    while (sent < len) {
#ifdef _WIN32
        int n = send((SOCKET)fd, (const char *)p + sent, (int)(len - sent), 0);
#else
#ifdef MSG_NOSIGNAL
        ssize_t n = send(fd, p + sent, len - sent, MSG_NOSIGNAL);
#else
        ssize_t n = send(fd, p + sent, len - sent, 0);
#endif
#endif
        if (n > 0) {
            sent += (size_t)n;
            continue;
        }
        if (n == 0) return -1;           /* the peer is gone */

        int err = sock_errno();
        if (err == ERR_INTR) continue;
        if (err == ERR_WOULDBLOCK || err == ERR_AGAIN) {
            /* Socket buffer full: wait until it drains. */
            int r = hw7_poll_wait(fd, POLLOUT, 5000);
            if (r < 0) return -1;
            if (r == 0) return -1;       /* timeout */
            if (r & (POLLERR | POLLHUP | POLLNVAL)) return -1;
            continue;
        }
        return -1;
    }
    return 0;
}

int hw7_recv_exact(hw7_socket_t fd, void *buf, size_t len, int timeout_ms) {
    uint8_t *p = (uint8_t *)buf;
    size_t got = 0;

    while (got < len) {
#ifdef _WIN32
        int n = recv((SOCKET)fd, (char *)p + got, (int)(len - got), 0);
#else
        ssize_t n = recv(fd, p + got, len - got, 0);
#endif
        if (n > 0) {
            got += (size_t)n;
            continue;
        }
        if (n == 0) return 0;            /* EOF before any byte */

        int err = sock_errno();
        if (err == ERR_INTR) continue;
        if (err == ERR_WOULDBLOCK || err == ERR_AGAIN) {
            int r = hw7_poll_wait(fd, POLLIN, timeout_ms);
            if (r < 0) return -1;
            if (r == 0) return -1;       /* timeout */
            if (r & (POLLERR | POLLHUP | POLLNVAL)) {
                /* The peer may have closed after sending the last bytes;
                   try one more read to detect EOF. */
#ifdef _WIN32
                int extra = recv((SOCKET)fd, (char *)p + got, (int)(len - got), 0);
#else
                ssize_t extra = recv(fd, p + got, len - got, 0);
#endif
                if (extra > 0) { got += (size_t)extra; continue; }
                return 0;
            }
            continue;
        }
        return -1;
    }
    return 1;
}

int hw7_send_message(hw7_socket_t fd, uint8_t opcode, const void *payload,
                     uint16_t length) {
    uint8_t header[HW7_HEADER_LEN];
    hw7_build_header(header, opcode, length);

    if (hw7_send_all(fd, header, sizeof(header)) != 0) return -1;

    if (payload != NULL && length > 0) {
        if (hw7_send_all(fd, payload, length) != 0) return -1;
    }
    return 0;
}

int hw7_recv_message(hw7_socket_t fd, uint8_t *opcode, void *payload,
                     uint16_t *length, uint16_t max_payload, int timeout_ms) {
    uint8_t header[HW7_HEADER_LEN];

    int r = hw7_recv_exact(fd, header, sizeof(header), timeout_ms);
    if (r <= 0) return (r == 0) ? 1 : -1;   /* 1 = EOF, -1 = error */

    hw7_parse_header(header, opcode, length);

    if (*length > 0) {
        if (payload == NULL || *length > max_payload) {
            /* The payload does not fit: drain it so the stream stays sane. */
            uint8_t sink[4096];
            uint16_t left = *length;
            while (left > 0) {
                uint16_t step = (left > sizeof(sink)) ? (uint16_t)sizeof(sink) : left;
                if (hw7_recv_exact(fd, sink, step, timeout_ms) <= 0) return -1;
                left = (uint16_t)(left - step);
            }
            return -1;
        }
        if (hw7_recv_exact(fd, payload, *length, timeout_ms) <= 0) return -1;
    }
    return 0;
}
