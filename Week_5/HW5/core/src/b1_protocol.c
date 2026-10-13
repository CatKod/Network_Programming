/**
 * b1_protocol.c - Minimal line-based helper for the TCP login server.
 */
#include "b1_protocol.h"

#include <string.h>
#include <sys/types.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#include <unistd.h>
#include <errno.h>
#endif

int b1_read_line(int sock, char *buf, int buf_size) {
    if (buf == NULL || buf_size <= 0) return -1;

    int idx = 0;
    while (idx < buf_size - 1) {
        char c;
        ssize_t n = recv(sock, &c, 1, 0);
        if (n == 0) {                 /* peer closed */
            if (idx == 0) return 0;
            break;
        }
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (c == '\n') {
            buf[idx] = '\0';
            return idx;
        }
        if (c == '\r') continue;     /* tolerate CR before LF */
        buf[idx++] = c;
    }
    buf[idx] = '\0';
    return idx;
}

int b1_write_line(int sock, const char *buf) {
    if (buf == NULL) return -1;
    size_t len = strlen(buf);
    /* Make sure the line always ends with '\n'. */
    char tmp[B1_LINE_MAX + 2];
    if (len > B1_LINE_MAX) len = B1_LINE_MAX;
    memcpy(tmp, buf, len);
    if (len == 0 || tmp[len - 1] != '\n') {
        tmp[len++] = '\n';
    }
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(sock, tmp + sent, len - sent, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}
