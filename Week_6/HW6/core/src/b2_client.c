/**
 * client.c - TCP login client for HW6 - Bai 2.
 *
 *   $ ./client <server_ip> <port>
 *
 * Features:
 *   - One account per client window
 *   - Commands: LOGIN <userid> <password>, LOGOUT, QUIT
 */
#include "common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#include <sys/unistd.h>
#endif

#define B2_LINE_MAX 256

/* Read one full line from stdin */
static int read_stdin_line(char *buf, int buf_size) {
    if (fgets(buf, buf_size, stdin) == NULL) return 0;
    size_t n = strlen(buf);
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) {
        buf[--n] = '\0';
    }
    /* Trim leading whitespace */
    while (n > 0 && isspace((unsigned char)buf[0])) {
        memmove(buf, buf + 1, n);
        n--;
    }
    return (int)n;
}

/* Read one '\n'-terminated line from TCP socket */
static int read_line(SOCKET sock, char *buf, int buf_size) {
    if (buf == NULL || buf_size <= 0) return -1;

    int idx = 0;
    while (idx < buf_size - 1) {
        char c;
#ifdef _WIN32
        int n = recv(sock, &c, 1, 0);
#else
        ssize_t n = recv(sock, &c, 1, 0);
#endif
        if (n == 0) {
            if (idx == 0) return 0;
            break;
        }
        if (n < 0) {
#ifdef _WIN32
            if (WSAGetLastError() == WSAEINTR) continue;
#else
            if (errno == EINTR) continue;
#endif
            return -1;
        }
        if (c == '\n') {
            buf[idx] = '\0';
            return idx;
        }
        if (c == '\r') continue;
        buf[idx++] = c;
    }
    buf[idx] = '\0';
    return idx;
}

/* Write one '\n'-terminated line */
static int write_line(SOCKET sock, const char *buf) {
    if (buf == NULL) return -1;
    size_t len = strlen(buf);
    char tmp[B2_LINE_MAX + 2];
    if (len > B2_LINE_MAX) len = B2_LINE_MAX;
    memcpy(tmp, buf, len);
    if (len == 0 || tmp[len - 1] != '\n') {
        tmp[len++] = '\n';
    }

    size_t sent = 0;
    while (sent < len) {
#ifdef _WIN32
        int n = send(sock, tmp + sent, (int)(len - sent), 0);
#else
        ssize_t n = send(sock, tmp + sent, len - sent, 0);
#endif
        if (n < 0) {
#ifdef _WIN32
            if (WSAGetLastError() == WSAEINTR) continue;
#else
            if (errno == EINTR) continue;
#endif
            return -1;
        }
        sent += n;
    }
    return 0;
}

/* Parse port number */
static int parse_port(const char *s, int *out) {
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || v <= 0 || v > 65535) return -1;
    *out = (int)v;
    return 0;
}

/* Print prompt */
static void print_prompt(int signed_in) {
    if (signed_in) printf("hw6-b2> ");
    else          printf("login> ");
    fflush(stdout);
}

int main(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <server_ip> <port>\n", argv[0]);
        return APP_USAGE_ERROR;
    }

    const char *ip = argv[1];
    int port = 0;
    if (parse_port(argv[2], &port) != 0) {
        fprintf(stderr, "Error: bad port '%s'\n", argv[2]);
        return APP_USAGE_ERROR;
    }

    WSADATA wsad;
    if (WSAStartup(MAKEWORD(2, 2), &wsad) != 0) {
        fprintf(stderr, "WSAStartup failed\n");
        return APP_NETWORK_ERROR;
    }

    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == INVALID_SOCKET) {
        fprintf(stderr, "socket() failed: %d\n", WSAGetLastError());
        WSACleanup();
        return APP_NETWORK_ERROR;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons((u_short)port);
    if (inet_pton(AF_INET, ip, &addr.sin_addr) != 1) {
        fprintf(stderr, "Error: bad IP '%s'\n", ip);
        closesocket(sock);
        WSACleanup();
        return APP_USAGE_ERROR;
    }

    if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) == SOCKET_ERROR) {
        fprintf(stderr, "connect() failed: %d\n", WSAGetLastError());
        closesocket(sock);
        WSACleanup();
        return APP_NETWORK_ERROR;
    }

    printf("Connected to %s:%d\n", ip, port);
    printf("Commands: LOGIN <userid> <password> | LOGOUT | QUIT\n\n");

    int signed_in = 0;
    char line[B2_LINE_MAX];
    char resp[B2_LINE_MAX];

    while (1) {
        print_prompt(signed_in);
        if (read_stdin_line(line, sizeof(line)) == 0) {
            printf("\nEOF on stdin, closing.\n");
            break;
        }

        if (line[0] == '\0') continue;

        /* Parse verb locally */
        char tmp[B2_LINE_MAX];
        strncpy(tmp, line, sizeof(tmp) - 1);
        tmp[sizeof(tmp) - 1] = '\0';
        char *verb = strtok(tmp, " \t");

        if (verb == NULL) continue;

        if (strcmp(verb, "LOGIN") == 0) {
            if (signed_in) {
                printf("[client] already signed in, please LOGOUT first\n");
                continue;
            }
            char *uid = strtok(NULL, " \t");
            char *pwd = strtok(NULL, " \t");
            if (uid == NULL || pwd == NULL) {
                printf("[client] usage: LOGIN <userid> <password>\n");
                continue;
            }
            char send_buf[B2_LINE_MAX];
            snprintf(send_buf, sizeof(send_buf), "LOGIN %s %s", uid, pwd);
            write_line(sock, send_buf);
        }
        else if (strcmp(verb, "LOGOUT") == 0) {
            if (!signed_in) {
                printf("[client] not signed in yet\n");
                continue;
            }
            write_line(sock, "LOGOUT");
        }
        else if (strcmp(verb, "QUIT") == 0) {
            write_line(sock, "QUIT");
            break;
        }
        else {
            printf("[client] unknown command '%s'\n", verb);
            continue;
        }

        int n = read_line(sock, resp, sizeof(resp));
        if (n <= 0) {
            printf("[client] server closed the connection\n");
            break;
        }
        printf("server> %s\n", resp);

        if (strncmp(resp, "OK welcome ", 11) == 0) signed_in = 1;
        else if (strncmp(resp, "BYE ", 4) == 0) signed_in = 0;
    }

    closesocket(sock);
    WSACleanup();
    return APP_OK;
}
