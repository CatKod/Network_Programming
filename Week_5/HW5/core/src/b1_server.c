/**
 * b1_server.c - TCP login server for HW5 - Bai 1.
 *
 *   $ ./server_b1 <port>
 *
 * One thread per accepted connection.  The thread owns the socket
 * and frees it on exit.
 */
#include "common.h"
#include "account.h"
#include "b1_protocol.h"
#include "logger.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#include <winsock2.h>
#include <ws2tcpip.h>

#define BACKLOG 16

typedef struct {
    SOCKET sock;
    int    id;            /* debug identifier, monotonic */
} client_ctx_t;

/* ------------------------------------------------------------------ */
static void send_err(SOCKET s, int code, const char *msg) {
    char buf[B1_LINE_MAX + 64];   /* extra room for safety */
    snprintf(buf, sizeof(buf), "ERR %d %s", code, msg ? msg : "");
    /* Trim to B1_LINE_MAX-1 (+'\0') so the protocol stays within spec. */
    if (strlen(buf) > B1_LINE_MAX - 1) buf[B1_LINE_MAX - 1] = '\0';
    b1_write_line((int)s, buf);
}

static void send_ok_welcome(SOCKET s, const char *user_id) {
    char buf[B1_LINE_MAX];
    snprintf(buf, sizeof(buf), "OK welcome %s", user_id);
    b1_write_line((int)s, buf);
}

static void send_locked(SOCKET s, const char *user_id) {
    char buf[B1_LINE_MAX];
    snprintf(buf, sizeof(buf), "LOCKED %s", user_id);
    b1_write_line((int)s, buf);
}

static void send_bye(SOCKET s, const char *user_id) {
    char buf[B1_LINE_MAX];
    snprintf(buf, sizeof(buf), "BYE %s", user_id);
    b1_write_line((int)s, buf);
}

/* ------------------------------------------------------------------ */
static void handle_client(client_ctx_t *ctx) {
    SOCKET s = ctx->sock;
    int    cid = ctx->id;
    int    signed_in = 0;
    char   current_user[ACCOUNT_ID_MAX_LEN] = {0};

    fprintf(stderr, "[srv] client #%d connected\n", cid);

    while (1) {
        char line[B1_LINE_MAX];
        int n = b1_read_line((int)s, line, sizeof(line));
        if (n <= 0) {
            fprintf(stderr, "[srv] client #%d disconnected (n=%d)\n",
                    cid, n);
            break;
        }

        /* Drop the trailing '\n' artefacts (none, but be safe). */
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
            line[--n] = '\0';
        }
        if (n == 0) continue;

        /* Tokenize the command. */
        char *verb = strtok(line, " \t");
        if (verb == NULL) {
            send_err(s, 15, "bad request format");
            continue;
        }

        if (strcmp(verb, "LOGIN") == 0) {
            if (signed_in) {
                send_err(s, 11, "already signed in");
                continue;
            }
            char *uid = strtok(NULL, " \t");
            char *pwd = strtok(NULL, " \t");
            if (uid == NULL || pwd == NULL) {
                send_err(s, 15, "bad request format");
                continue;
            }
            account_t *a = account_find(uid);
            if (a == NULL) {
                write_log("B1_LOGIN", uid, LOG_RESULT_ERR);
                send_err(s, 12, "account not found");
                continue;
            }
            if (a->status == ACCOUNT_STATUS_LOCKED) {
                write_log("B1_LOGIN", uid, LOG_RESULT_ERR);
                send_locked(s, uid);
                continue;
            }
            if (account_login(uid, pwd) == 0) {
                signed_in = 1;
                strncpy(current_user, uid, sizeof(current_user) - 1);
                current_user[sizeof(current_user) - 1] = '\0';
                write_log("B1_LOGIN", uid, LOG_RESULT_OK);
                send_ok_welcome(s, current_user);
                continue;
            }
            /* Wrong password */
            int attempts = account_register_failure(uid);
            write_log("B1_LOGIN", uid, LOG_RESULT_ERR);
            if (attempts >= MAX_LOGIN_ATTEMPTS) {
                send_locked(s, uid);
            } else {
                char msg[B1_LINE_MAX];
                snprintf(msg, sizeof(msg), "wrong password (attempt %d/%d)",
                         attempts, MAX_LOGIN_ATTEMPTS);
                send_err(s, 13, msg);
            }
        }
        else if (strcmp(verb, "LOGOUT") == 0) {
            if (!signed_in) {
                send_err(s, 10, "not signed in");
                continue;
            }
            account_logout(current_user);
            write_log("B1_LOGOUT", current_user, LOG_RESULT_OK);
            send_bye(s, current_user);
            signed_in = 0;
            current_user[0] = '\0';
        }
        else if (strcmp(verb, "QUIT") == 0) {
            break;
        }
        else {
            send_err(s, 15, "bad request format");
        }
    }

    if (signed_in) {
        account_logout(current_user);
    }
    closesocket(s);
    fprintf(stderr, "[srv] client #%d done\n", cid);
    free(ctx);
}

static DWORD WINAPI client_thread(LPVOID arg) {
    client_ctx_t *ctx = (client_ctx_t *)arg;
    handle_client(ctx);
    return 0;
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
    int port = HW5_B1_DEFAULT_PORT;
    if (argc >= 2) {
        if (parse_port(argv[1], &port) != 0) {
            fprintf(stderr, "Usage: %s [port]\n", argv[0]);
            return APP_USAGE_ERROR;
        }
    }

    int loaded = account_load(ACCOUNT_FILE_PATH);
    if (loaded <= 0) {
        fprintf(stderr, "Error: failed to load account file '%s'\n",
                ACCOUNT_FILE_PATH);
        return APP_FILE_ERROR;
    }
    fprintf(stderr, "[srv] loaded account file (%d users)\n", loaded);

    WSADATA wsad;
    if (WSAStartup(MAKEWORD(2, 2), &wsad) != 0) {
        fprintf(stderr, "WSAStartup failed\n");
        return APP_NETWORK_ERROR;
    }

    SOCKET listen_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listen_sock == INVALID_SOCKET) {
        fprintf(stderr, "socket() failed: %d\n", WSAGetLastError());
        WSACleanup();
        return APP_NETWORK_ERROR;
    }

    int yes = 1;
    setsockopt(listen_sock, SOL_SOCKET, SO_REUSEADDR,
               (const char *)&yes, sizeof(yes));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons((u_short)port);

    if (bind(listen_sock, (struct sockaddr *)&addr, sizeof(addr)) ==
        SOCKET_ERROR) {
        fprintf(stderr, "bind() failed: %d\n", WSAGetLastError());
        closesocket(listen_sock);
        WSACleanup();
        return APP_NETWORK_ERROR;
    }
    if (listen(listen_sock, BACKLOG) == SOCKET_ERROR) {
        fprintf(stderr, "listen() failed: %d\n", WSAGetLastError());
        closesocket(listen_sock);
        WSACleanup();
        return APP_NETWORK_ERROR;
    }

    fprintf(stderr,
            "[srv] HW5 B1 server listening on 0.0.0.0:%d (Ctrl+C to stop)\n",
            port);

    int next_id = 1;
    while (1) {
        SOCKET cli = accept(listen_sock, NULL, NULL);
        if (cli == INVALID_SOCKET) {
            fprintf(stderr, "accept() failed: %d\n", WSAGetLastError());
            continue;
        }
        client_ctx_t *ctx = (client_ctx_t *)malloc(sizeof(*ctx));
        if (ctx == NULL) {
            closesocket(cli);
            continue;
        }
        ctx->sock = cli;
        ctx->id   = next_id++;

        HANDLE th = CreateThread(NULL, 0, client_thread, ctx, 0, NULL);
        if (th == NULL) {
            fprintf(stderr, "CreateThread failed\n");
            closesocket(cli);
            free(ctx);
            continue;
        }
        CloseHandle(th);
    }

    closesocket(listen_sock);
    WSACleanup();
    return APP_OK;
}
