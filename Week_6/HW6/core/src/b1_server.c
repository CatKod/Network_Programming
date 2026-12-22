/**
 * b1_server.c - TCP file encryption server for HW6 - Bai 1.
 *
 *   $ ./server_b1 <port>
 *
 * One thread per accepted connection.  The thread owns the socket and
 * frees it on exit.
 *
 * Protocol (see core/inc/hw6_protocol.h):
 *   B1  client -> opcode 0/1 + key in payload
 *   B2  client -> opcode 2 + file chunks, terminated by opcode 2 len 0
 *   B3  server  -> store upload in a temp file, cipher it into a result file
 *   B4  server  -> opcode 2 + result chunks, terminated by opcode 2 len 0
 *   B5  server  -> unlink both the temp file and the result file
 */
#include "common.h"
#include "hw6_protocol.h"
#include "logger.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <direct.h>

#define mkdir_one(d)  _mkdir(d)
#define current_pid() ((unsigned long)GetCurrentProcessId())
#define current_tid() ((unsigned long)GetCurrentThreadId())

/* The worker only ever takes a client_ctx_t* and returns NULL, so the
   LPTHREAD_START_ROUTINE cast is safe even though the signatures differ. */
static int spawn_worker(void *(*fn)(void *), void *arg) {
    DWORD tid = 0;
    union { void *(*fn)(void *); LPTHREAD_START_ROUTINE win; } cast;
    cast.fn = fn;
    HANDLE h = CreateThread(NULL, 0, cast.win, arg, 0, &tid);
    if (h == NULL) return -1;
    CloseHandle(h);           /* fire and forget, the worker frees itself */
    return 0;
}
#else
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <pthread.h>

#define mkdir_one(d)  mkdir((d), 0755)
#define current_pid() ((unsigned long)getpid())
#define current_tid() ((unsigned long)pthread_self())

static int spawn_worker(void *(*fn)(void *), void *arg) {
    pthread_t tid;
    if (pthread_create(&tid, NULL, fn, arg) != 0) return -1;
    pthread_detach(tid);
    return 0;
}
#endif

#define BACKLOG 16

/* Every connection gets its own pair of files; the user name never leaks
   into the path so two uploads of the same name cannot collide. */

typedef struct {
    SOCKET sock;
    int    id;             /* debug identifier, monotonic */
} client_ctx_t;

/* ------------------------------------------------------------------ */
static void build_temp_path(char *buf, size_t buf_size,
                            const char *prefix, int cid) {
#ifdef _WIN32
    static LONG counter = 0;
    long n = (long)InterlockedIncrement(&counter);
#else
    static volatile long counter = 0;
    long n = __sync_add_and_fetch(&counter, 1);
#endif
    snprintf(buf, buf_size, "%s/%s_c%d_t%lu_p%lu_n%ld.dat",
             SERVER_STORAGE_DIR, prefix, cid,
             current_tid(), current_pid(), n);
}

static int send_error(SOCKET sock, const char *message) {
    const char *msg = message ? message : "unknown error";
    return send_protocol_message(sock, OP_ERROR, msg, (uint16_t)strlen(msg));
}

/**
 * B2 - drain the client upload into <path>.
 * Returns 0 on success (a zero byte file is legal), -1 on failure.
 */
static int receive_upload(SOCKET sock, const char *path, long *size_out) {
    FILE *fp = fopen(path, "wb");
    if (fp == NULL) {
        fprintf(stderr, "[srv-b1] cannot create '%s'\n", path);
        return -1;
    }
    /* The Length field is 2 bytes, so a single chunk may carry up to
       65535 bytes.  The buffer is sized accordingly. */
    uint8_t chunk[HW6_MAX_PAYLOAD];
    long total = 0;

    while (1) {
        uint8_t opcode = 0;
        uint16_t length = 0;
        int r = recv_protocol_header((int)sock, &opcode, &length);
        if (r <= 0) {                    /* peer closed or error */
            fprintf(stderr, "[srv-b1] upload aborted after %ld bytes\n", total);
            fclose(fp);
            return -1;
        }
        if (opcode == OP_ERROR) {        /* client gave up early */
            fclose(fp);
            return -1;
        }
        if (opcode != OP_FILE_DATA) {
            fprintf(stderr, "[srv-b1] unexpected opcode %u during upload\n", opcode);
            fclose(fp);
            return -1;
        }
        if (length == 0) {               /* end of transfer */
            break;
        }
        int n = recv_payload((int)sock, chunk, length);
        if (n <= 0) {
            fprintf(stderr, "[srv-b1] short chunk: %d/%u\n", n, length);
            fclose(fp);
            return -1;
        }
        if (fwrite(chunk, 1, (size_t)n, fp) != (size_t)n) {
            fprintf(stderr, "[srv-b1] write failed on '%s'\n", path);
            fclose(fp);
            return -1;
        }
        total += n;
    }
    fclose(fp);
    *size_out = total;
    return 0;
}

/**
 * B3 - apply the Caesar cipher on the temp file and store the outcome in
 * the result file.  Both are real files so the "temp file" requirement of
 * the spec is honoured literally.
 */
static int cipher_file(const char *in_path, const char *out_path,
                       int key, int decrypt) {
    FILE *in  = fopen(in_path, "rb");
    if (in == NULL) return -1;
    FILE *out = fopen(out_path, "wb");
    if (out == NULL) { fclose(in); return -1; }

    uint8_t buf[HW6_CHUNK_SIZE];
    size_t n;
    int rc = 0;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        caesar_transform_buffer(buf, n, key, decrypt);
        if (fwrite(buf, 1, n, out) != n) { rc = -1; break; }
    }
    if (ferror(in)) rc = -1;

    fclose(in);
    if (fclose(out) != 0) rc = -1;
    return rc;
}

/**
 * B4 - push <path> to the client and close the transfer with opcode 2 /
 * length 0.  A zero byte file still produces the terminating packet.
 */
static int send_result_file(SOCKET sock, const char *path) {
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) return -1;
    uint8_t buf[HW6_CHUNK_SIZE];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
        if (send_protocol_message((int)sock, OP_FILE_DATA, buf,
                                  (uint16_t)n) != 0) {
            fclose(fp);
            return -1;
        }
    }
    fclose(fp);
    return send_protocol_message((int)sock, OP_FILE_DATA, NULL, 0);
}

/* ------------------------------------------------------------------ */
static void handle_client(client_ctx_t *ctx) {
    SOCKET sock = ctx->sock;
    int    cid  = ctx->id;

    fprintf(stderr, "[srv-b1] client #%d connected\n", cid);

    char tmp_in[512], tmp_out[512];
    tmp_in[0] = '\0';
    tmp_out[0] = '\0';

    /* ---- B1: read the operation and its key ---------------------- */
    uint8_t  opcode = 0;
    uint16_t length = 0;
    if (recv_protocol_header((int)sock, &opcode, &length) <= 0) {
        fprintf(stderr, "[srv-b1] client #%d closed before sending a request\n", cid);
        goto done;
    }
    if (opcode != OP_ENCRYPT && opcode != OP_DECRYPT) {
        fprintf(stderr, "[srv-b1] client #%d sent unknown opcode %u\n", cid, opcode);
        send_error(sock, "unknown opcode");
        goto done;
    }
    int decrypt = (opcode == OP_DECRYPT) ? 1 : 0;

    char key_buf[HW6_KEY_MAX_LEN + 1];
    if (length == 0 || length > HW6_KEY_MAX_LEN) {
        send_error(sock, "missing or oversized key");
        goto done;
    }
    int got = recv_payload((int)sock, key_buf, length);
    if (got <= 0) {
        send_error(sock, "cannot read key");
        goto done;
    }
    key_buf[got] = '\0';

    int key = 0;
    if (parse_key_from_payload(key_buf, (uint16_t)got, &key) != 0) {
        fprintf(stderr, "[srv-b1] client #%d sent bad key '%s'\n", cid, key_buf);
        send_error(sock, "key must be an integer");
        goto done;
    }
    key = ((key % 26) + 26) % 26;       /* normalise, keeps 0..25 */

    fprintf(stderr, "[srv-b1] client #%d asks %s with key=%d\n",
            cid, decrypt ? "DECRYPT" : "ENCRYPT", key);

    /* ---- B2: store the upload in a temp file ---------------------- */
    build_temp_path(tmp_in, sizeof(tmp_in), "hw6_up", cid);
    build_temp_path(tmp_out, sizeof(tmp_out), "hw6_res", cid);

    long uploaded = 0;
    if (receive_upload(sock, tmp_in, &uploaded) != 0) {
        send_error(sock, "cannot store uploaded file");
        goto done;
    }
    fprintf(stderr, "[srv-b1] client #%d uploaded %ld bytes -> %s\n",
            cid, uploaded, tmp_in);

    /* ---- B3: cipher the temp file into the result file ------------ */
    if (cipher_file(tmp_in, tmp_out, key, decrypt) != 0) {
        fprintf(stderr, "[srv-b1] client #%d cipher failed\n", cid);
        send_error(sock, "cannot process the uploaded file");
        goto done;
    }

    /* ---- B4: ship the result back -------------------------------- */
    if (send_result_file(sock, tmp_out) != 0) {
        fprintf(stderr, "[srv-b1] client #%d result transfer failed\n", cid);
    } else {
        fprintf(stderr, "[srv-b1] client #%d got the result (%ld bytes)\n",
                cid, uploaded);
    }

done:
    /* ---- B5: remove the temp and result files --------------------- */
    if (tmp_in[0])  { if (remove(tmp_in)  != 0) fprintf(stderr, "[srv-b1] cannot remove %s\n", tmp_in);  }
    if (tmp_out[0]) { if (remove(tmp_out) != 0) fprintf(stderr, "[srv-b1] cannot remove %s\n", tmp_out); }

    closesocket(sock);
    fprintf(stderr, "[srv-b1] client #%d done\n", cid);
    free(ctx);
}

/* Both platforms use the same signature so spawn_worker stays simple. */
static void *client_thread(void *arg) {
    handle_client((client_ctx_t *)arg);
    return NULL;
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
    /* Relocate CWD to the project root (the parent of bin/) so the
       relative paths under "server_storage/" and "logs/" resolve the
       same way no matter where the binary was launched from. */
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
#endif
    int port = HW6_B1_DEFAULT_PORT;
    if (argc >= 2) {
        if (parse_port(argv[1], &port) != 0) {
            fprintf(stderr, "Usage: %s <port>\n", argv[0]);
            return APP_USAGE_ERROR;
        }
    }

    mkdir_one(SERVER_STORAGE_DIR);
    mkdir_one("logs");

    logger_init(LOG_FILE_PATH);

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

    if (bind(listen_sock, (struct sockaddr *)&addr, sizeof(addr)) == SOCKET_ERROR) {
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
            "[srv-b1] HW6 B1 encryption server on 0.0.0.0:%d (Ctrl+C to stop)\n",
            port);

    int next_id = 1;
    while (1) {
        SOCKET cli = accept(listen_sock, NULL, NULL);
        if (cli == INVALID_SOCKET) {
            fprintf(stderr, "accept() failed: %d\n", WSAGetLastError());
            continue;
        }
        client_ctx_t *ctx = (client_ctx_t *)malloc(sizeof(*ctx));
        if (ctx == NULL) { closesocket(cli); continue; }
        ctx->sock = cli;
        ctx->id   = next_id++;

        if (spawn_worker(client_thread, ctx) != 0) {
            fprintf(stderr, "cannot spawn worker thread\n");
            closesocket(cli);
            free(ctx);
        }
    }

    closesocket(listen_sock);
    WSACleanup();
    logger_close();
    return APP_OK;
}