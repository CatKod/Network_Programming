/**
 * hw7_auth_protocol.c - line oriented helpers for HW7 - Bai 2.
 */
#include "hw7_auth_protocol.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#define sock_errno()  WSAGetLastError()
#define ERR_INTR      WSAEINTR
#else
#include <sys/socket.h>
#include <errno.h>
#define sock_errno()  errno
#define ERR_INTR      EINTR
#endif

int auth_send_line(hw7_socket_t fd, const char *line) {
    if (line == NULL) return -1;

    size_t len = strlen(line);
    if (len > AUTH_LINE_MAX) len = AUTH_LINE_MAX;

    char tmp[AUTH_LINE_MAX + 2];
    memcpy(tmp, line, len);
    if (len == 0 || tmp[len - 1] != '\n') tmp[len++] = '\n';

    size_t sent = 0;
    while (sent < len) {
#ifdef _WIN32
        int n = send((SOCKET)fd, tmp + sent, (int)(len - sent), 0);
#else
        ssize_t n = send((int)fd, tmp + sent, len - sent, 0);
#endif
        if (n > 0) {
            sent += (size_t)n;
            continue;
        }
        if (n < 0 && sock_errno() == ERR_INTR) continue;
        return -1;
    }
    return 0;
}

int auth_recv_line(hw7_socket_t fd, char *buf, int buf_size) {
    if (buf == NULL || buf_size <= 0) return -1;

    int idx = 0;
    while (idx < buf_size - 1) {
        char c;
#ifdef _WIN32
        int n = recv((SOCKET)fd, &c, 1, 0);
#else
        ssize_t n = recv((int)fd, &c, 1, 0);
#endif
        if (n == 0) {                       /* peer closed the connection */
            buf[idx] = '\0';
            return (idx == 0) ? 0 : idx;
        }
        if (n < 0) {
            if (sock_errno() == ERR_INTR) continue;
            buf[idx] = '\0';
            return -1;
        }
        if (c == '\n') break;
        if (c == '\r') continue;
        buf[idx++] = c;
    }
    buf[idx] = '\0';
    return idx;
}

int auth_split(char *line, char **tokens, int max_tokens) {
    if (line == NULL || tokens == NULL || max_tokens <= 0) return 0;

    int count = 0;
    char *tok = strtok(line, " \t");

    while (tok != NULL && count < max_tokens) {
        tokens[count++] = tok;
        tok = strtok(NULL, " \t");
    }
    return count;
}
