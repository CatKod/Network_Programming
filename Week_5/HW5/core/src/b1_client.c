/**
 * b1_client.c - TCP login client for HW5 - Bai 1.
 *
 *   $ ./client_b1 <ip> <port>
 *
 * The client reads commands from stdin.  Per the spec, a single client
 * window can log in at most one account during its lifetime.
 */
#include "common.h"
#include "b1_protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <winsock2.h>
#include <ws2tcpip.h>

/* Read one full line from stdin (up to buf_size-1 chars + '\0'). */
static int read_stdin_line(char *buf, int buf_size) {
    if (fgets(buf, buf_size, stdin) == NULL) return 0;
    size_t n = strlen(buf);
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) {
        buf[--n] = '\0';
    }
    return (int)n;
}

static int parse_port(const char *s, int *out) {
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || v <= 0 || v > 65535) return -1;
    *out = (int)v;
    return 0;
}

static void print_prompt(int signed_in) {
    if (signed_in) printf("hw5> ");
    else          printf("login> ");
    fflush(stdout);
}

int main(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <ip> <port>\n", argv[0]);
        return APP_USAGE_ERROR;
    }
    const char *ip   = argv[1];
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
    if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) ==
        SOCKET_ERROR) {
        fprintf(stderr, "connect() failed: %d\n", WSAGetLastError());
        closesocket(sock);
        WSACleanup();
        return APP_NETWORK_ERROR;
    }

    printf("Connected to %s:%d\n", ip, port);
    printf("Type LOGIN <userid> <password> | LOGOUT | QUIT\n");

    int signed_in = 0;
    char line[B1_LINE_MAX];
    char resp[B1_LINE_MAX];

    while (1) {
        print_prompt(signed_in);
        if (read_stdin_line(line, sizeof(line)) == 0) {
            printf("\nEOF on stdin, closing.\n");
            break;
        }
        if (line[0] == '\0') continue;

        /* Parse the verb locally so we can apply the "1 account per
           window" rule before sending anything to the server. */
        char tmp[B1_LINE_MAX];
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
            char send_buf[B1_LINE_MAX];
            snprintf(send_buf, sizeof(send_buf), "LOGIN %s %s", uid, pwd);
            b1_write_line((int)sock, send_buf);
        }
        else if (strcmp(verb, "LOGOUT") == 0) {
            if (!signed_in) {
                printf("[client] not signed in yet\n");
                continue;
            }
            b1_write_line((int)sock, "LOGOUT");
        }
        else if (strcmp(verb, "QUIT") == 0) {
            b1_write_line((int)sock, "QUIT");
            break;
        }
        else {
            printf("[client] unknown command '%s'\n", verb);
            continue;
        }

        int n = b1_read_line((int)sock, resp, sizeof(resp));
        if (n <= 0) {
            printf("[client] server closed the connection\n");
            break;
        }
        printf("server> %s\n", resp);

        if (strncmp(resp, "OK welcome ", 11) == 0) signed_in = 1;
        else if (strncmp(resp, "BYE ", 4) == 0)       signed_in = 0;
    }

    closesocket(sock);
    WSACleanup();
    return APP_OK;
}
