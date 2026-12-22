/**
 * b2_client.c - HW7 Bai 2 : TCP login / logout client.
 *
 *   $ ./client_b2 <server_ip> <port>
 *
 * The window keeps its own state: it can hold at most one signed in
 * account at a time, while the same account may be signed in from many
 * other windows on the server side.
 */
#include "common.h"
#include "hw7_auth_protocol.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#define close_socket(s) closesocket(s)
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#define close_socket(s) close(s)
#endif

/* Read one line from stdin and trim the surrounding whitespace */
static int read_stdin_line(char *buf, int buf_size) {
    if (fgets(buf, buf_size, stdin) == NULL) return 0;

    /* Skip a UTF-8 BOM: PowerShell pipes prepend one to native programs. */
    unsigned char *p = (unsigned char *)buf;
    if (p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) {
        memmove(buf, buf + 3, strlen(buf + 3) + 1);
    }

    size_t n = strlen(buf);
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) {
        buf[--n] = '\0';
    }
    while (n > 0 && isspace((unsigned char)buf[0])) {
        memmove(buf, buf + 1, n);
        n--;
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
    printf(signed_in ? "hw7-b2> " : "login> ");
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

    hw7_socket_t sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == (hw7_socket_t)INVALID_SOCKET) {
        fprintf(stderr, "socket() failed: %d\n", WSAGetLastError());
        WSACleanup();
        return APP_NETWORK_ERROR;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons((u_short)port);
    if (inet_pton(AF_INET, ip, &addr.sin_addr) != 1) {
        fprintf(stderr, "Error: bad IP address '%s'\n", ip);
        close_socket(sock);
        WSACleanup();
        return APP_USAGE_ERROR;
    }

    if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) == SOCKET_ERROR) {
        fprintf(stderr, "connect() failed: %d\n", WSAGetLastError());
        close_socket(sock);
        WSACleanup();
        return APP_NETWORK_ERROR;
    }

    printf("Connected to %s:%d\n", ip, port);
    printf("Commands: LOGIN <userid> <password> | LOGOUT | QUIT\n");
    printf("One window holds one account at a time; the same account may\n");
    printf("be signed in from several windows at the same time.\n\n");

    int  signed_in = 0;
    char line[AUTH_LINE_MAX];
    char resp[AUTH_LINE_MAX];

    while (1) {
        print_prompt(signed_in);
        if (read_stdin_line(line, sizeof(line)) == 0) {
            printf("\nEOF on stdin, closing.\n");
            break;
        }
        if (line[0] == '\0') continue;

        /* Parse the verb locally so an invalid command never reaches
           the server. */
        char tmp[AUTH_LINE_MAX];
        strncpy(tmp, line, sizeof(tmp) - 1);
        tmp[sizeof(tmp) - 1] = '\0';

        char *tokens[4];
        int   n = auth_split(tmp, tokens, 4);
        if (n == 0) continue;

        if (strcmp(tokens[0], "LOGIN") == 0) {
            if (signed_in) {
                printf("[client] already signed in, LOGOUT first\n");
                continue;
            }
            if (n < 3) {
                printf("[client] usage: LOGIN <userid> <password>\n");
                continue;
            }
            char req[AUTH_LINE_MAX];
            snprintf(req, sizeof(req), "LOGIN %s %s", tokens[1], tokens[2]);
            if (auth_send_line(sock, req) != 0) {
                printf("[client] cannot send the request\n");
                break;
            }
        } else if (strcmp(tokens[0], "LOGOUT") == 0) {
            if (!signed_in) {
                printf("[client] not signed in yet\n");
                continue;
            }
            if (auth_send_line(sock, "LOGOUT") != 0) {
                printf("[client] cannot send the request\n");
                break;
            }
        } else if (strcmp(tokens[0], "QUIT") == 0) {
            auth_send_line(sock, "QUIT");
            break;
        } else {
            printf("[client] unknown command '%s'\n", tokens[0]);
            continue;
        }

        int r = auth_recv_line(sock, resp, sizeof(resp));
        if (r <= 0) {
            printf("[client] the server closed the connection\n");
            break;
        }
        printf("server> %s\n", resp);

        if (strncmp(resp, "OK welcome ", 11) == 0) {
            signed_in = 1;
        } else if (strncmp(resp, "BYE ", 4) == 0) {
            signed_in = 0;
        }
    }

    close_socket(sock);
    WSACleanup();
    return APP_OK;
}
