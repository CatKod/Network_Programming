/**
 * b2_server.c - TCP login/logout server for HW6 - Bai 2.
 *
 *   $ ./server_b2 <port>
 *
 * Each client is served by its own process: fork() on POSIX, and a
 * re-launch of this very executable through CreateProcess() on Windows, so
 * the source still exercises the "process per connection" model the
 * assignment asks for while remaining buildable with MinGW.
 *
 * Rules enforced:
 *   - one client window  -> at most one logged in account (ERR 11)
 *   - one account        -> may be logged in from many client windows
 *   - 3 wrong passwords  -> the account is locked, account.txt is rewritten
 *   - accounts live in   data/account.txt as "UserID Password Status"
 *                         Status 0 = locked, 1 = active
 *
 * Concurrency between the workers is managed inside account.c with an
 * OS-level lock on LOCK_FILE_PATH, so no inter-process traffic is needed.
 */
#include "common.h"
#include "account.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#define sock_errno()      WSAGetLastError()
#define ERR_INTR          WSAEINTR
#define close_sock(s)     closesocket(s)
#define current_pid()     ((unsigned long)GetCurrentProcessId())
#define BAD_SOCK          INVALID_SOCKET
#define SOCK_FAILED       SOCKET_ERROR
#else
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#define sock_errno()      errno
#define ERR_INTR          EINTR
#define close_sock(s)     close(s)
#define current_pid()     ((unsigned long)getpid())
#define BAD_SOCK          (-1)
#define SOCK_FAILED       (-1)
#endif

#define BACKLOG            16
#define B2_LINE_MAX        256

/* ------------------------------------------------------------------ */
/* Line helpers                                                        */

static int write_line(SOCKET sock, const char *buf) {
    if (buf == NULL) return -1;
    size_t len = strlen(buf);
    char tmp[B2_LINE_MAX + 2];
    if (len > B2_LINE_MAX) len = B2_LINE_MAX;
    memcpy(tmp, buf, len);
    if (len == 0 || tmp[len - 1] != '\n') tmp[len++] = '\n';

    size_t sent = 0;
    while (sent < len) {
#ifdef _WIN32
        int n = send(sock, tmp + sent, (int)(len - sent), 0);
#else
        ssize_t n = send(sock, tmp + sent, len - sent, 0);
#endif
        if (n <= 0) {
            if (sock_errno() == ERR_INTR) continue;
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}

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
        if (n == 0) {                 /* peer closed */
            return (idx == 0) ? 0 : idx;
        }
        if (n < 0) {
            if (sock_errno() == ERR_INTR) continue;
            return -1;
        }
        if (c == '\n') break;
        if (c == '\r') continue;
        buf[idx++] = c;
    }
    buf[idx] = '\0';
    return idx;
}

/* ------------------------------------------------------------------ */
/* Replies to the client                                               */

static void send_err(SOCKET s, int code, const char *msg) {
    char b[B2_LINE_MAX + 64];
    snprintf(b, sizeof(b), "ERR %d %s", code, msg ? msg : "");
    if (strlen(b) > B2_LINE_MAX - 1) b[B2_LINE_MAX - 1] = '\0';
    write_line(s, b);
}
static void send_ok(SOCKET s, const char *uid) {
    char b[B2_LINE_MAX];
    snprintf(b, sizeof(b), "OK welcome %s", uid);
    write_line(s, b);
}
static void send_bye(SOCKET s, const char *uid) {
    char b[B2_LINE_MAX];
    snprintf(b, sizeof(b), "BYE %s", uid);
    write_line(s, b);
}
static void send_lock(SOCKET s, const char *uid) {
    char b[B2_LINE_MAX];
    snprintf(b, sizeof(b), "LOCKED %s", uid);
    write_line(s, b);
}

/* ------------------------------------------------------------------ */
/* Worker side: owns one client connection                             */

static void handle_client(SOCKET cli) {
    int  signed_in = 0;
    char current_user[ACCOUNT_ID_MAX_LEN] = {0};

    fprintf(stderr, "[srv-b2] worker started (pid=%lu)\n", current_pid());

    /* Refresh our own copy of the table so the very first LOGIN sees
     * any locks another worker has just written. */
    account_load(ACCOUNT_FILE_PATH);

    while (1) {
        char line[B2_LINE_MAX];
        int n = read_line(cli, line, sizeof(line));
        if (n <= 0) break;
        while (n > 0 && isspace((unsigned char)line[n - 1])) line[--n] = '\0';
        if (n == 0) continue;

        char tmp[B2_LINE_MAX];
        strncpy(tmp, line, sizeof(tmp) - 1);
        tmp[sizeof(tmp) - 1] = '\0';
        char *verb = strtok(tmp, " \t");
        if (verb == NULL) { send_err(cli, 15, "bad request format"); continue; }

        if (strcmp(verb, "LOGIN") == 0) {
            if (signed_in) { send_err(cli, 11, "already signed in"); continue; }

            char *uid = strtok(NULL, " \t");
            char *pwd = strtok(NULL, " \t");
            if (uid == NULL || pwd == NULL) {
                send_err(cli, 15, "bad request format");
                continue;
            }

            int attempts = 0;
            acc_result_t res = account_authenticate(uid, pwd, &attempts);

            switch (res) {
            case ACC_RES_OK:
                signed_in = 1;
                strncpy(current_user, uid, sizeof(current_user) - 1);
                current_user[sizeof(current_user) - 1] = '\0';
                fprintf(stderr, "[srv-b2] LOGIN %s : OK\n", uid);
                send_ok(cli, current_user);
                break;
            case ACC_RES_NOUSER:
                fprintf(stderr, "[srv-b2] LOGIN %s : unknown user\n", uid);
                send_err(cli, 12, "account not found");
                break;
            case ACC_RES_LOCKED:
                fprintf(stderr, "[srv-b2] LOGIN %s : locked\n", uid);
                send_lock(cli, uid);
                break;
            case ACC_RES_BAD_PWD:
            default:
                if (attempts >= MAX_LOGIN_ATTEMPTS) {
                    fprintf(stderr, "[srv-b2] LOGIN %s : wrong -> LOCKED\n", uid);
                    send_lock(cli, uid);
                } else {
                    fprintf(stderr, "[srv-b2] LOGIN %s : wrong (%d/%d)\n",
                            uid, attempts, MAX_LOGIN_ATTEMPTS);
                    char msg[B2_LINE_MAX];
                    snprintf(msg, sizeof(msg),
                             "wrong password (attempt %d/%d)",
                             attempts, MAX_LOGIN_ATTEMPTS);
                    send_err(cli, 13, msg);
                }
                break;
            }
        }
        else if (strcmp(verb, "LOGOUT") == 0) {
            if (!signed_in) { send_err(cli, 10, "not signed in"); continue; }
            account_logout(current_user);
            fprintf(stderr, "[srv-b2] LOGOUT %s\n", current_user);
            send_bye(cli, current_user);
            signed_in = 0;
            current_user[0] = '\0';
        }
        else if (strcmp(verb, "QUIT") == 0) {
            break;
        }
        else {
            send_err(cli, 15, "bad request format");
        }
    }

    if (signed_in) account_logout(current_user);
    fprintf(stderr, "[srv-b2] worker done (pid=%lu)\n", current_pid());
}

static int parse_port(const char *s, int *out) {
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || v <= 0 || v > 65535) return -1;
    *out = (int)v;
    return 0;
}

/* ================================================================== */
#ifdef _WIN32
/* ---------------- Windows: CreateProcess() per connection ----------- */
/*   server_b2.exe _child <client_sock>                                */

static int spawn_worker_process(SOCKET cli) {
    char self[MAX_PATH];
    if (GetModuleFileNameA(NULL, self, MAX_PATH) == 0) {
        fprintf(stderr, "[srv-b2] GetModuleFileName failed\n");
        return -1;
    }
    char cmd[2 * MAX_PATH + 128];
    snprintf(cmd, sizeof(cmd), "\"%s\" _child %llu",
             self, (unsigned long long)cli);
    fprintf(stderr, "[srv-b2] launching: %s\n", cmd); fflush(stderr);

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));  si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));

    if (!CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
        fprintf(stderr, "[srv-b2] CreateProcess failed: %lu\n", GetLastError());
        return -1;
    }
    fprintf(stderr, "[srv-b2] started worker pid=%lu\n",
            (unsigned long)pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}

int main(int argc, char *argv[]) {
    /* Unbuffered stderr so the log appears immediately even when the
       process is started with a redirected output. */
    setvbuf(stderr, NULL, _IONBF, 0);

    /* Child mode: the parent handed us a TCP socket id. */
    if (argc >= 3 && strcmp(argv[1], "_child") == 0) {
        WSADATA w;
        WSAStartup(MAKEWORD(2, 2), &w);
        SOCKET cli = (SOCKET)_strtoui64(argv[2], NULL, 10);

        /* Worker CWD is wherever cmd.exe happened to be; relocate to
           the project root (the parent of bin/) so data/ and logs/
           are found from there. */
        char selfdir[MAX_PATH];
        if (GetModuleFileNameA(NULL, selfdir, MAX_PATH) > 0) {
            char *slash = strrchr(selfdir, '\\');
            if (slash) {
                *slash = '\0';              /* ...\HW6\bin */
                slash = strrchr(selfdir, '\\');
                if (slash) *slash = '\0';   /* ...\HW6 */
            }
            SetCurrentDirectoryA(selfdir);
        }

        FILE *flog = fopen(LOG_FILE_PATH, "a");
        if (flog) {
            fprintf(flog, "[child %lu] started cli=%llu\n",
                    current_pid(), (unsigned long long)cli);
            fclose(flog);
        }
        handle_client(cli);
        closesocket(cli);
        WSACleanup();
        flog = fopen(LOG_FILE_PATH, "a");
        if (flog) {
            fprintf(flog, "[child %lu] exit\n", current_pid());
            fclose(flog);
        }
        ExitProcess(0);
    }

    /* Parent mode: relocate CWD to the project root (the parent of bin/)
       so the relative paths under "data/" and "logs/" are honoured no
       matter where the operator invoked the binary from. */
    {
        char selfdir[MAX_PATH];
        if (GetModuleFileNameA(NULL, selfdir, MAX_PATH) > 0) {
            char *slash = strrchr(selfdir, '\\');
            if (slash) {
                *slash = '\0';              /* ...\HW6\bin */
                slash = strrchr(selfdir, '\\');
                if (slash) *slash = '\0';   /* ...\HW6 */
            }
            SetCurrentDirectoryA(selfdir);
        }
    }

    int port = HW6_B2_DEFAULT_PORT;
    if (argc >= 2 && parse_port(argv[1], &port) != 0) {
        fprintf(stderr, "Usage: %s <port>\n", argv[0]);
        return APP_USAGE_ERROR;
    }

    WSADATA wsad;
    if (WSAStartup(MAKEWORD(2, 2), &wsad) != 0) {
        fprintf(stderr, "WSAStartup failed\n");
        return APP_NETWORK_ERROR;
    }

    SOCKET listen_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listen_sock == BAD_SOCK) {
        fprintf(stderr, "socket() failed: %d\n", WSAGetLastError());
        WSACleanup();
        return APP_NETWORK_ERROR;
    }
    int one = 1;
    setsockopt(listen_sock, SOL_SOCKET, SO_REUSEADDR,
               (const char *)&one, sizeof(one));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons((u_short)port);
    if (bind(listen_sock, (struct sockaddr *)&addr, sizeof(addr)) == SOCK_FAILED) {
        fprintf(stderr, "bind() failed: %d\n", WSAGetLastError());
        closesocket(listen_sock);
        WSACleanup();
        return APP_NETWORK_ERROR;
    }
    if (listen(listen_sock, BACKLOG) == SOCK_FAILED) {
        fprintf(stderr, "listen() failed: %d\n", WSAGetLastError());
        closesocket(listen_sock);
        WSACleanup();
        return APP_NETWORK_ERROR;
    }

    int loaded = account_load(ACCOUNT_FILE_PATH);
    if (loaded <= 0) {
        fprintf(stderr, "Error: cannot load %s\n", ACCOUNT_FILE_PATH);
        closesocket(listen_sock);
        WSACleanup();
        return APP_FILE_ERROR;
    }
    fprintf(stderr, "[srv-b2] listening on 0.0.0.0:%d, %d accounts, pid=%lu\n",
            port, loaded, (unsigned long)GetCurrentProcessId());

    while (1) {
        SOCKET cli = accept(listen_sock, NULL, NULL);
        if (cli == BAD_SOCK) {
            fprintf(stderr, "accept() failed: %d\n", WSAGetLastError());
            continue;
        }
        fprintf(stderr, "[srv-b2] accepted new connection\n");
        if (spawn_worker_process(cli) != 0) {
            closesocket(cli);
            continue;
        }
        closesocket(cli);    /* parent has handed the socket to the worker */
    }
    /* never reached */
    closesocket(listen_sock);
    WSACleanup();
    return APP_OK;
}

#else
/* ---------------- POSIX: fork() per connection --------------------- */

int main(int argc, char *argv[]) {
    setvbuf(stderr, NULL, _IONBF, 0);
    int port = HW6_B2_DEFAULT_PORT;
    if (argc >= 2 && parse_port(argv[1], &port) != 0) {
        fprintf(stderr, "Usage: %s <port>\n", argv[0]);
        return APP_USAGE_ERROR;
    }

    SOCKET listen_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listen_sock < 0) { perror("socket"); return APP_NETWORK_ERROR; }
    int one = 1;
    setsockopt(listen_sock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons((u_short)port);
    if (bind(listen_sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind"); return APP_NETWORK_ERROR;
    }
    if (listen(listen_sock, BACKLOG) < 0) {
        perror("listen"); return APP_NETWORK_ERROR;
    }

    int loaded = account_load(ACCOUNT_FILE_PATH);
    if (loaded <= 0) {
        fprintf(stderr, "Error: cannot load %s\n", ACCOUNT_FILE_PATH);
        return APP_FILE_ERROR;
    }
    fprintf(stderr, "[srv-b2] listening on 0.0.0.0:%d, %d accounts, pid=%ld\n",
            port, loaded, (long)getpid());

    signal(SIGCHLD, SIG_IGN);            /* reap workers automatically */

    while (1) {
        SOCKET cli = accept(listen_sock, NULL, NULL);
        if (cli < 0) {
            if (errno == EINTR) continue;
            perror("accept");
            break;
        }

        pid_t pid = fork();
        if (pid < 0) { perror("fork"); close(cli); continue; }

        if (pid == 0) {                 /* worker */
            close(listen_sock);
            handle_client(cli);
            close(cli);
            _exit(0);
        }
        close(cli);                     /* parent keeps no copy */
        fprintf(stderr, "[srv-b2] forked worker pid=%d\n", (int)pid);
    }
    /* never reached */
    return APP_OK;
}
#endif /* _WIN32 */