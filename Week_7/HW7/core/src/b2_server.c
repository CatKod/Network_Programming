/**
 * b2_server.c - HW7 Bai 2 : TCP login / logout server driven by select().
 *
 *   $ ./server_b2 <port>
 *
 * The server is single process and fully event driven: one select() call
 * multiplexes the listening socket and every client socket, so many client
 * windows are served at the same time without threads.
 *
 * Rules enforced:
 *   - one client window  -> at most one signed in account (ERR 11)
 *   - one account        -> may be signed in from many client windows
 *   - 3 wrong passwords  -> the account is locked and account.txt is
 *                           rewritten with Status = 0
 *   - accounts live in   data/account.txt as "UserID Password Status"
 *                           Status 0 = locked, 1 = active
 */
#include "common.h"
#include "hw7_account.h"
#include "hw7_auth_protocol.h"
#include "logger.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
/* winsock2.h must be included before windows.h */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#define sock_errno()   WSAGetLastError()
#define ERR_INTR       WSAEINTR
#define ERR_AGAIN      WSAEWOULDBLOCK
#define close_socket(s) closesocket(s)
#else
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#define sock_errno()   errno
#define ERR_INTR       EINTR
#define ERR_AGAIN      EWOULDBLOCK
#define close_socket(s) close(s)
#endif

#define BACKLOG          16
#define MAX_CLIENTS      64
#define SELECT_TIMEOUT_MS 1000

/* ------------------------------------------------------------------ */
/* One client connection                                                */
typedef struct {
    hw7_socket_t sock;
    int     id;
    int     active;

    int     signed_in;                 /* 1 when an account is signed in */
    char    user_id[ACCOUNT_ID_MAX_LEN];

    char    in_buf[AUTH_LINE_MAX + 2];  /* partial line accumulator */
    size_t  in_len;
} client_t;

static client_t g_clients[MAX_CLIENTS];
static int      g_next_id = 1;

/* ------------------------------------------------------------------ */
/* The client sockets are non blocking: a client that stops sending must */
/* not freeze the whole server, which is a single process.              */
/* ------------------------------------------------------------------ */
static void set_nonblocking(hw7_socket_t s) {
#ifdef _WIN32
    u_long mode = 1;
    ioctlsocket((SOCKET)s, FIONBIO, &mode);
#else
    int flags = fcntl((int)s, F_GETFL, 0);
    fcntl((int)s, F_SETFL, flags | O_NONBLOCK);
#endif
}

/* ------------------------------------------------------------------ */
/* Replies                                                              */
static void send_reply(client_t *c, const char *text) {
    auth_send_line(c->sock, text);
}

static void send_ok(client_t *c, const char *uid) {
    char b[AUTH_LINE_MAX];
    snprintf(b, sizeof(b), "OK welcome %s", uid);
    send_reply(c, b);
}

static void send_bye(client_t *c, const char *uid) {
    char b[AUTH_LINE_MAX];
    snprintf(b, sizeof(b), "BYE %s", uid);
    send_reply(c, b);
}

static void send_locked(client_t *c, const char *uid) {
    char b[AUTH_LINE_MAX];
    snprintf(b, sizeof(b), "LOCKED %s", uid);
    send_reply(c, b);
}

static void send_err(client_t *c, int code, const char *msg) {
    /* The buffer is bigger than a message so the "ERR <code> " prefix
       never truncates the text that follows it. */
    char b[AUTH_LINE_MAX * 2];
    snprintf(b, sizeof(b), "ERR %d %s", code, msg ? msg : "");
    send_reply(c, b);
}

/* ------------------------------------------------------------------ */
static void close_client(client_t *c) {
    if (!c->active) return;

    if (c->signed_in) {
        account_session_close(c->user_id);
        fprintf(stderr, "[srv-b2] client #%d signed out '%s'\n",
                c->id, c->user_id);
        logger_log(LOG_LEVEL_INFO, "LOGOUT", c->user_id, "session released");
        c->signed_in = 0;
        c->user_id[0] = '\0';
    }

    close_socket(c->sock);
    c->active = 0;
    c->sock   = (hw7_socket_t)-1;
    c->in_len = 0;

    fprintf(stderr, "[srv-b2] client #%d closed\n", c->id);
    logger_log(LOG_LEVEL_INFO, "CLOSE", NULL, "connection closed");
}

/* ------------------------------------------------------------------ */
/* LOGIN <userid> <password>                                            */
static void handle_login(client_t *c, const char *uid, const char *pwd) {
    if (c->signed_in) {
        fprintf(stderr, "[srv-b2] LOGIN %s : already signed in\n", uid);
        send_err(c, AUTH_E_ALREADY_IN, "already signed in");
        return;
    }

    int attempts = 0;
    acc_result_t res = account_authenticate(uid, pwd, &attempts);

    switch (res) {
    case ACC_RES_OK:
        c->signed_in = 1;
        strncpy(c->user_id, uid, sizeof(c->user_id) - 1);
        c->user_id[sizeof(c->user_id) - 1] = '\0';
        account_session_open(c->user_id);

        fprintf(stderr, "[srv-b2] LOGIN %s : OK (client #%d)\n", uid, c->id);
        logger_log(LOG_LEVEL_INFO, "LOGIN", c->user_id, "login accepted");
        send_ok(c, c->user_id);
        break;

    case ACC_RES_NOUSER:
        fprintf(stderr, "[srv-b2] LOGIN %s : unknown user\n", uid);
        logger_log(LOG_LEVEL_WARN, "LOGIN", uid, "account not found");
        send_err(c, AUTH_E_NO_ACCOUNT, "account not found");
        break;

    case ACC_RES_LOCKED:
        fprintf(stderr, "[srv-b2] LOGIN %s : locked\n", uid);
        logger_log(LOG_LEVEL_WARN, "LOGIN", uid, "account locked");
        send_locked(c, uid);
        break;

    case ACC_RES_BAD_PWD:
    default:
        fprintf(stderr, "[srv-b2] LOGIN %s : wrong password (%d/%d)\n",
                uid, attempts, MAX_LOGIN_ATTEMPTS);
        logger_log(LOG_LEVEL_WARN, "LOGIN", uid, "wrong password");
        {
            char msg[AUTH_LINE_MAX];
            snprintf(msg, sizeof(msg), "wrong password (attempt %d/%d)",
                     attempts, MAX_LOGIN_ATTEMPTS);
            send_err(c, AUTH_E_BAD_PASSWORD, msg);
        }
        break;
    }
}

/* ------------------------------------------------------------------ */
/* Process one complete request line.  Returns 0 to keep the            */
/* connection, -1 to close it.                                         */
static int process_line(client_t *c, char *line) {
    char *tokens[4];
    int   n = auth_split(line, tokens, 4);

    if (n == 0) return 0;                       /* empty line, ignore */

    if (strcmp(tokens[0], "LOGIN") == 0) {
        if (n < 3) {
            send_err(c, AUTH_E_BAD_REQUEST, "usage: LOGIN <userid> <password>");
            return 0;
        }
        handle_login(c, tokens[1], tokens[2]);
        return 0;
    }

    if (strcmp(tokens[0], "LOGOUT") == 0) {
        if (!c->signed_in) {
            send_err(c, AUTH_E_NOT_SIGNED_IN, "not signed in");
            return 0;
        }
        char uid[ACCOUNT_ID_MAX_LEN];
        strncpy(uid, c->user_id, sizeof(uid) - 1);
        uid[sizeof(uid) - 1] = '\0';

        account_session_close(uid);
        c->signed_in = 0;
        c->user_id[0] = '\0';

        fprintf(stderr, "[srv-b2] LOGOUT %s\n", uid);
        logger_log(LOG_LEVEL_INFO, "LOGOUT", uid, "logout accepted");
        send_bye(c, uid);
        return 0;
    }

    if (strcmp(tokens[0], "QUIT") == 0) {
        fprintf(stderr, "[srv-b2] QUIT from client #%d\n", c->id);
        return -1;                              /* close the connection */
    }

    send_err(c, AUTH_E_BAD_REQUEST, "unknown command");
    return 0;
}

/* ------------------------------------------------------------------ */
/* Read whatever is available and execute every complete line.          */
/* Returns 0 to keep the connection, -1 to close it.                    */
static int on_client_readable(client_t *c) {
    while (1) {
        if (c->in_len >= sizeof(c->in_buf) - 1) {
            fprintf(stderr, "[srv-b2] client #%d sent an oversized line\n",
                    c->id);
            send_err(c, AUTH_E_BAD_REQUEST, "line too long");
            return -1;
        }

        char tmp[AUTH_LINE_MAX];
#ifdef _WIN32
        int n = recv((SOCKET)c->sock, tmp, (int)sizeof(tmp), 0);
#else
        ssize_t n = recv((int)c->sock, tmp, sizeof(tmp), 0);
#endif
        if (n > 0) {
            for (int i = 0; i < n; ++i) {
                if (tmp[i] == '\n') {
                    c->in_buf[c->in_len] = '\0';
                    char line[AUTH_LINE_MAX];
                    strncpy(line, c->in_buf, sizeof(line) - 1);
                    line[sizeof(line) - 1] = '\0';
                    c->in_len = 0;

                    size_t len = strlen(line);
                    while (len > 0 && isspace((unsigned char)line[len - 1]))
                        line[--len] = '\0';

                    if (len > 0 && process_line(c, line) != 0) return -1;
                } else if (tmp[i] != '\r') {
                    c->in_buf[c->in_len++] = tmp[i];
                }
            }
            continue;                            /* drain the socket */
        }

        if (n == 0) return -1;                  /* peer closed */

        int err = sock_errno();
        if (err == ERR_INTR) continue;
        if (err == ERR_AGAIN) return 0;     /* nothing more to read now */
        return -1;
    }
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
    setvbuf(stderr, NULL, _IONBF, 0);

#ifdef _WIN32
    /* Relocate the CWD to the project root (the parent of bin/) so the
       relative paths under "data/" and "logs/" always resolve. */
    {
        char selfdir[MAX_PATH];
        if (GetModuleFileNameA(NULL, selfdir, MAX_PATH) > 0) {
            char *slash = strrchr(selfdir, '\\');
            if (slash) {
                *slash = '\0';             /* ...\HW7\bin */
                slash = strrchr(selfdir, '\\');
                if (slash) *slash = '\0';  /* ...\HW7 */
            }
            SetCurrentDirectoryA(selfdir);
        }
    }
#endif

    int port = HW7_B2_DEFAULT_PORT;
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <port>\n", argv[0]);
        return APP_USAGE_ERROR;
    }
    if (parse_port(argv[1], &port) != 0) {
        fprintf(stderr, "Error: bad port '%s'\n", argv[1]);
        fprintf(stderr, "Usage: %s <port>\n", argv[0]);
        return APP_USAGE_ERROR;
    }

    mkdir_one("logs");
    mkdir_one("data");

    logger_init(LOG_FILE_PATH);

    int loaded = account_load(ACCOUNT_FILE_PATH);
    if (loaded <= 0) {
        fprintf(stderr, "Error: cannot load the account file '%s'\n",
                ACCOUNT_FILE_PATH);
        logger_close();
        return APP_FILE_ERROR;
    }

    WSADATA wsad;
    if (WSAStartup(MAKEWORD(2, 2), &wsad) != 0) {
        fprintf(stderr, "WSAStartup failed\n");
        logger_close();
        return APP_NETWORK_ERROR;
    }

    hw7_socket_t listen_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listen_sock == (hw7_socket_t)INVALID_SOCKET) {
        fprintf(stderr, "socket() failed\n");
        WSACleanup();
        logger_close();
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

    if (bind(listen_sock, (struct sockaddr *)&addr, sizeof(addr)) == SOCKET_ERROR) {
        fprintf(stderr, "bind() failed\n");
        close_socket(listen_sock);
        WSACleanup();
        logger_close();
        return APP_NETWORK_ERROR;
    }
    if (listen(listen_sock, BACKLOG) == SOCKET_ERROR) {
        fprintf(stderr, "listen() failed\n");
        close_socket(listen_sock);
        WSACleanup();
        logger_close();
        return APP_NETWORK_ERROR;
    }

    for (int i = 0; i < MAX_CLIENTS; i++) {
        g_clients[i].sock   = (hw7_socket_t)-1;
        g_clients[i].active = 0;
    }

    fprintf(stderr, "[srv-b2] HW7 B2 login server on 0.0.0.0:%d (select() mode)\n",
            port);
    fprintf(stderr, "[srv-b2] %d accounts loaded from %s\n",
            loaded, ACCOUNT_FILE_PATH);
    logger_info("B2 server started on port %d with %d accounts", port, loaded);

    /* ---- main event loop: select() over the listen socket + clients ---- */
    while (1) {
        fd_set read_set, write_set;
        FD_ZERO(&read_set);
        FD_ZERO(&write_set);

        FD_SET(listen_sock, &read_set);

        int    max_fd = (int)listen_sock;
        int    slots[MAX_CLIENTS];
        int    nslots = 0;

        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (!g_clients[i].active) continue;
            FD_SET(g_clients[i].sock, &read_set);
            if ((int)g_clients[i].sock > max_fd) max_fd = (int)g_clients[i].sock;
            slots[nslots++] = i;
        }

        struct timeval tv;
        tv.tv_sec  = SELECT_TIMEOUT_MS / 1000;
        tv.tv_usec = (SELECT_TIMEOUT_MS % 1000) * 1000;

        int rc = select(max_fd + 1, &read_set, &write_set, NULL, &tv);
        if (rc < 0) {
            if (sock_errno() == ERR_INTR) continue;
            break;
        }
        if (rc == 0) continue;                 /* timeout, loop again */

        /* ---- the listening socket ---- */
        if (FD_ISSET(listen_sock, &read_set)) {
            hw7_socket_t cli = accept(listen_sock, NULL, NULL);
            if (cli != (hw7_socket_t)INVALID_SOCKET) {
                int slot = -1;
                for (int i = 0; i < MAX_CLIENTS; i++) {
                    if (!g_clients[i].active) { slot = i; break; }
                }
                if (slot < 0) {
                    fprintf(stderr, "[srv-b2] too many clients, refusing\n");
                    close_socket(cli);
                } else {
                    client_t *c = &g_clients[slot];
                    memset(c, 0, sizeof(*c));
                    c->sock   = cli;
                    c->id     = g_next_id++;
                    c->active = 1;
                    set_nonblocking(cli);
                    fprintf(stderr, "[srv-b2] client #%d connected\n", c->id);
                    logger_log(LOG_LEVEL_INFO, "CONNECT", NULL, "client connected");
                }
            }
        }

        /* ---- the client sockets ---- */
        for (int s = 0; s < nslots; ++s) {
            client_t *c = &g_clients[slots[s]];
            if (!c->active) continue;
            if (!FD_ISSET(c->sock, &read_set)) continue;

            if (on_client_readable(c) != 0) close_client(c);
        }
    }

    close_socket(listen_sock);
    WSACleanup();
    logger_close();
    return APP_OK;
}
