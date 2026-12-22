/**
 * server.c - HW7 Bai 1 : TCP file encryption/decryption server.
 *
 *   $ ./server <port>
 *
 * The server is fully event driven: every socket is non blocking and a
 * single poll() loop multiplexes the listening socket and all the client
 * sockets, so no thread per client is required.
 *
 * Protocol (see core/inc/hw7_protocol.h):
 *   B1  client -> opcode 0/1 + key in the payload
 *   B2  client -> opcode 2 + file chunks, terminated by opcode 2 len 0
 *   B3  server  -> store the upload in a temp file, cipher it into a result
 *   B4  server  -> opcode 2 + result chunks, terminated by opcode 2 len 0
 *   B5  server  -> unlink both the temp file and the result file
 */
#include "common.h"
#include "hw7_protocol.h"
#include "logger.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <direct.h>
typedef SOCKET sock_t;
#define INVALID_SOCK INVALID_SOCKET
#define sock_errno()   WSAGetLastError()
#define ERR_AGAIN      WSAEWOULDBLOCK
#define ERR_INTR       WSAEINTR
#define close_socket(s) closesocket(s)
#define mkdir_one(d)  _mkdir(d)
#else
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
typedef int sock_t;
#define INVALID_SOCK (-1)
#define sock_errno()   errno
#define ERR_AGAIN      EWOULDBLOCK
#define ERR_INTR       EINTR
#define close_socket(s) close(s)
#define mkdir_one(d)  mkdir((d), 0755)
#endif

#define BACKLOG          16
#define MAX_CLIENTS      32
#define POLL_TIMEOUT_MS  1000

/* ------------------------------------------------------------------ */
/* Every client owns a pair of files in server_storage/.  The name holds  */
/* the client id, the pid and a counter so two uploads with the same     */
/* file name never collide.                                             */
/* ------------------------------------------------------------------ */
typedef struct {
    sock_t  sock;
    int     id;
    int     active;

    /* protocol state machine: 0 = wait request, 1 = upload, 2 = sending */
    int     state;
    int     decrypt;
    int     key;

    char    tmp_in[512];
    char    tmp_out[512];
    FILE   *fp;

    /* inbound buffer: the stream may deliver a partial message */
    uint8_t in_buf[HW7_MAX_PAYLOAD + HW7_HEADER_LEN];
    size_t  in_len;

    /* outbound buffer (used while sending the result) */
    uint8_t out_buf[HW7_CHUNK_SIZE + HW7_HEADER_LEN];
    size_t  out_len;
    size_t  out_sent;
    int     out_final;        /* 1 = the pending packet is the end marker */

    long    uploaded;
} client_t;

static client_t g_clients[MAX_CLIENTS];
static int      g_next_id = 1;

/* ------------------------------------------------------------------ */
static void set_nonblocking(sock_t s) {
#ifdef _WIN32
    u_long mode = 1;
    ioctlsocket(s, FIONBIO, &mode);
#else
    int flags = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, flags | O_NONBLOCK);
#endif
}

static void build_temp_path(char *buf, size_t buf_size,
                            const char *prefix, int cid) {
#ifdef _WIN32
    static LONG counter = 0;
    long n = (long)InterlockedIncrement(&counter);
    unsigned long pid = (unsigned long)GetCurrentProcessId();
#else
    static volatile long counter = 0;
    long n = __sync_add_and_fetch(&counter, 1);
    unsigned long pid = (unsigned long)getpid();
#endif
    snprintf(buf, buf_size, "%s/%s_c%d_p%lu_n%ld.dat",
             SERVER_STORAGE_DIR, prefix, cid, pid, n);
}

static int send_error(sock_t sock, const char *message) {
    const char *msg = message ? message : "unknown error";
    return hw7_send_message(sock, OP_ERROR, msg, (uint16_t)strlen(msg));
}

/* ------------------------------------------------------------------ */
/* B3 - apply the Caesar cipher on the temp file and store the outcome  */
/* in the result file.  Both are real files so the "temp file"          */
/* requirement of the spec is honoured literally.                       */
/* ------------------------------------------------------------------ */
static int cipher_file(const char *in_path, const char *out_path,
                       int key, int decrypt) {
    FILE *in  = fopen(in_path, "rb");
    if (in == NULL) return -1;
    FILE *out = fopen(out_path, "wb");
    if (out == NULL) { fclose(in); return -1; }

    uint8_t buf[HW7_CHUNK_SIZE];
    size_t  n;
    int    rc = 0;

    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        caesar_transform_buffer(buf, n, key, decrypt);
        if (fwrite(buf, 1, n, out) != n) { rc = -1; break; }
    }
    if (ferror(in)) rc = -1;

    fclose(in);
    if (fclose(out) != 0) rc = -1;
    return rc;
}

/* Queue the next packet to push to the client.  0 = ok, -1 = error. */
static int queue_next_chunk(client_t *c) {
    if (c->fp == NULL) return -1;

    uint8_t data[HW7_CHUNK_SIZE];
    size_t  n = fread(data, 1, sizeof(data), c->fp);

    if (n == 0) {
        if (ferror(c->fp)) return -1;
        /* End of the result file: queue the terminating packet. */
        hw7_build_header(c->out_buf, OP_FILE_DATA, 0);
        c->out_len   = HW7_HEADER_LEN;
        c->out_sent  = 0;
        c->out_final = 1;
        return 0;
    }

    hw7_build_header(c->out_buf, OP_FILE_DATA, (uint16_t)n);
    memcpy(c->out_buf + HW7_HEADER_LEN, data, n);
    c->out_len   = HW7_HEADER_LEN + n;
    c->out_sent  = 0;
    c->out_final = 0;
    return 0;
}

/* ------------------------------------------------------------------ */
static void close_client(client_t *c) {
    if (!c->active) return;

    if (c->fp != NULL) { fclose(c->fp); c->fp = NULL; }

    /* B5 - remove the temp file and the result file. */
    if (c->tmp_in[0])  { remove(c->tmp_in);  c->tmp_in[0]  = '\0'; }
    if (c->tmp_out[0]) { remove(c->tmp_out); c->tmp_out[0] = '\0'; }

    close_socket(c->sock);
    c->active = 0;
    c->sock   = INVALID_SOCK;
    c->state  = 0;
    c->in_len = 0;

    fprintf(stderr, "[srv] client #%d closed\n", c->id);
    logger_log(LOG_LEVEL_INFO, "CLOSE", NULL, "connection closed");
}

/* ------------------------------------------------------------------ */
/* B1 - the client sent the operation and the key.                     */
/* Returns 0 to keep the connection, -1 to close it.                   */
/* ------------------------------------------------------------------ */
static int handle_request(client_t *c, uint8_t opcode, uint16_t length,
                          const uint8_t *payload) {
    if (opcode != OP_ENCRYPT && opcode != OP_DECRYPT) {
        fprintf(stderr, "[srv] client #%d sent unknown opcode %u\n", c->id, opcode);
        send_error(c->sock, "unknown opcode");
        return -1;
    }
    if (length == 0 || length > HW7_KEY_MAX_LEN) {
        send_error(c->sock, "missing or oversized key");
        return -1;
    }

    char key_buf[HW7_KEY_MAX_LEN + 1];
    memcpy(key_buf, payload, length);
    key_buf[length] = '\0';

    int key = 0;
    if (hw7_parse_key(key_buf, length, &key) != 0) {
        fprintf(stderr, "[srv] client #%d sent a bad key '%s'\n", c->id, key_buf);
        send_error(c->sock, "the key must be an integer");
        return -1;
    }
    key = ((key % 26) + 26) % 26;      /* normalise to 0..25 */

    c->decrypt = (opcode == OP_DECRYPT) ? 1 : 0;
    c->key     = key;

    fprintf(stderr, "[srv] client #%d asks %s with key=%d\n",
            c->id, c->decrypt ? "DECRYPT" : "ENCRYPT", key);
    logger_log(LOG_LEVEL_INFO, c->decrypt ? "DECRYPT" : "ENCRYPT", NULL,
               "key received");

    /* Prepare the temp files for the upload (B2). */
    build_temp_path(c->tmp_in, sizeof(c->tmp_in), "hw7_up", c->id);
    build_temp_path(c->tmp_out, sizeof(c->tmp_out), "hw7_res", c->id);

    c->fp = fopen(c->tmp_in, "wb");
    if (c->fp == NULL) {
        fprintf(stderr, "[srv] client #%d cannot create '%s'\n", c->id, c->tmp_in);
        send_error(c->sock, "cannot create the temporary file");
        return -1;
    }
    c->uploaded = 0;
    c->state    = 1;                   /* now expecting the file data */
    return 0;
}

/* ------------------------------------------------------------------ */
/* B2 - a chunk of the uploaded file arrived.                            */
/* Returns 0 to keep the connection, -1 to close it.                    */
/* ------------------------------------------------------------------ */
static int handle_upload_chunk(client_t *c, uint16_t length,
                               const uint8_t *payload) {
    if (length == 0) {
        /* End of the transfer: close the temp file and cipher it (B3). */
        fclose(c->fp);
        c->fp = NULL;

        fprintf(stderr, "[srv] client #%d uploaded %ld bytes -> %s\n",
                c->id, c->uploaded, c->tmp_in);
        logger_log(LOG_LEVEL_INFO, "UPLOAD", NULL, "file received");

        if (cipher_file(c->tmp_in, c->tmp_out, c->key, c->decrypt) != 0) {
            fprintf(stderr, "[srv] client #%d cipher failed\n", c->id);
            send_error(c->sock, "cannot process the uploaded file");
            return -1;
        }

        /* B4 - prepare to ship the result back. */
        c->fp = fopen(c->tmp_out, "rb");
        if (c->fp == NULL) {
            send_error(c->sock, "cannot read the result file");
            return -1;
        }
        if (queue_next_chunk(c) != 0) {
            send_error(c->sock, "cannot read the result file");
            return -1;
        }
        c->state = 2;
        return 0;
    }

    if (c->fp == NULL) return -1;
    if (fwrite(payload, 1, length, c->fp) != length) {
        fprintf(stderr, "[srv] client #%d write failed on '%s'\n", c->id, c->tmp_in);
        send_error(c->sock, "cannot store the uploaded file");
        return -1;
    }
    c->uploaded += (long)length;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Parse the buffered inbound stream.  Returns 0 to keep the connection, */
/* -1 to close it.                                                      */
/* ------------------------------------------------------------------ */
static int process_input(client_t *c) {
    while (1) {
        if (c->state == 2) return 0;     /* only sending from now on */

        if (c->in_len < HW7_HEADER_LEN) return 0;   /* need more bytes */

        uint8_t  opcode = 0;
        uint16_t length = 0;
        hw7_parse_header(c->in_buf, &opcode, &length);

        /* The Length field is 2 bytes wide, so it can never exceed
           HW7_MAX_PAYLOAD; the check only documents the invariant. */
        if (c->in_len < (size_t)HW7_HEADER_LEN + length) return 0; /* wait */

        const uint8_t *payload = c->in_buf + HW7_HEADER_LEN;

        if (c->state == 0) {
            if (handle_request(c, opcode, length, payload) != 0) return -1;
        } else {
            if (opcode == OP_ERROR) return -1;        /* the client gave up */
            if (opcode != OP_FILE_DATA) {
                fprintf(stderr, "[srv] client #%d sent opcode %u during upload\n",
                        c->id, opcode);
                send_error(c->sock, "unexpected opcode");
                return -1;
            }
            if (handle_upload_chunk(c, length, payload) != 0) return -1;
        }

        /* Consume the processed message. */
        size_t used = (size_t)HW7_HEADER_LEN + length;
        memmove(c->in_buf, c->in_buf + used, c->in_len - used);
        c->in_len -= used;
    }
}

/* ------------------------------------------------------------------ */
/* Read whatever is available on the socket.  Returns 0 to keep the     */
/* connection, -1 to close it.                                          */
/* ------------------------------------------------------------------ */
static int on_client_readable(client_t *c) {
    if (c->state == 2) {
        /* While the result is being sent the socket is only written to.  A
           readable event then means the peer closed its side: the result
           cannot be delivered any more, so the connection is dropped. */
        uint8_t junk[64];
#ifdef _WIN32
        int n = recv(c->sock, (char *)junk, (int)sizeof(junk), 0);
#else
        ssize_t n = recv(c->sock, junk, sizeof(junk), 0);
#endif
        if (n == 0) return -1;          /* EOF: the peer is gone */
        if (n > 0)  return 0;           /* unexpected data: ignore it */

        int err = sock_errno();
        if (err == ERR_AGAIN || err == ERR_INTR) return 0;
        return -1;
    }

    while (1) {
        if (c->in_len >= sizeof(c->in_buf)) {
            fprintf(stderr, "[srv] client #%d sent an oversized message\n", c->id);
            send_error(c->sock, "message too large");
            return -1;
        }

#ifdef _WIN32
        int n = recv(c->sock, (char *)c->in_buf + c->in_len,
                     (int)(sizeof(c->in_buf) - c->in_len), 0);
#else
        ssize_t n = recv(c->sock, c->in_buf + c->in_len,
                         sizeof(c->in_buf) - c->in_len, 0);
#endif
        if (n > 0) {
            c->in_len += (size_t)n;
            if (process_input(c) != 0) return -1;
            continue;                    /* drain the socket */
        }
        if (n == 0) {
            /* Peer closed the connection. */
            return -1;
        }
        int err = sock_errno();
        if (err == ERR_AGAIN || err == ERR_INTR) return 0;
        return -1;
    }
}

/* ------------------------------------------------------------------ */
/* Push the pending packet to the client.  Returns 0 to keep the        */
/* connection, -1 to close it.                                          */
/* ------------------------------------------------------------------ */
static int on_client_writable(client_t *c) {
    if (c->state != 2) return 0;

    while (c->out_sent < c->out_len) {
        size_t left = c->out_len - c->out_sent;
#ifdef _WIN32
        int n = send(c->sock, (const char *)c->out_buf + c->out_sent, (int)left, 0);
#else
        ssize_t n = send(c->sock, c->out_buf + c->out_sent, left, 0);
#endif
        if (n > 0) {
            c->out_sent += (size_t)n;
            continue;
        }
        if (n == 0) return -1;

        int err = sock_errno();
        if (err == ERR_AGAIN) return 0;      /* the socket buffer is full */
        if (err == ERR_INTR) continue;
        return -1;
    }

    if (c->out_final) {
        fprintf(stderr, "[srv] client #%d got the result (%ld bytes)\n",
                c->id, c->uploaded);
        logger_log(LOG_LEVEL_INFO, "RESULT", NULL, "result file sent");
        return -1;                          /* the exchange is over */
    }

    if (queue_next_chunk(c) != 0) return -1;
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
    setvbuf(stderr, NULL, _IONBF, 0);

#ifdef _WIN32
    /* Relocate the CWD to the project root (the parent of bin/) so the
       relative paths under "server_storage/" and "logs/" always resolve. */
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

    int port = HW7_DEFAULT_PORT;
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
    mkdir_one(SERVER_STORAGE_DIR);

    logger_init(LOG_FILE_PATH);

    WSADATA wsad;
    if (WSAStartup(MAKEWORD(2, 2), &wsad) != 0) {
        fprintf(stderr, "WSAStartup failed\n");
        return APP_NETWORK_ERROR;
    }

    sock_t listen_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listen_sock == INVALID_SOCK) {
        fprintf(stderr, "socket() failed\n");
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
        fprintf(stderr, "bind() failed\n");
        closesocket(listen_sock);
        WSACleanup();
        return APP_NETWORK_ERROR;
    }
    if (listen(listen_sock, BACKLOG) == SOCKET_ERROR) {
        fprintf(stderr, "listen() failed\n");
        closesocket(listen_sock);
        WSACleanup();
        return APP_NETWORK_ERROR;
    }

    for (int i = 0; i < MAX_CLIENTS; i++) {
        g_clients[i].sock   = INVALID_SOCK;
        g_clients[i].active = 0;
    }

    fprintf(stderr, "[srv] HW7 B1 encryption server on 0.0.0.0:%d (poll() mode)\n",
            port);
    fprintf(stderr, "[srv] shared storage directory: %s\n", SERVER_STORAGE_DIR);
    logger_info("server started on port %d", port);

    /* ---- main event loop: poll() over the listen socket + clients ---- */
    while (1) {
#ifdef _WIN32
        WSAPOLLFD pfd[MAX_CLIENTS + 1];
#else
        struct pollfd pfd[MAX_CLIENTS + 1];
#endif
        int nfd = 0;

        pfd[nfd].fd      = listen_sock;
        pfd[nfd].events  = POLLIN;
        pfd[nfd].revents = 0;
        nfd++;

        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (!g_clients[i].active) continue;
            pfd[nfd].fd      = g_clients[i].sock;
            pfd[nfd].events  = (g_clients[i].state == 2) ? POLLOUT : POLLIN;
            pfd[nfd].revents = 0;
            nfd++;
        }

#ifdef _WIN32
        int rc = WSAPoll(pfd, (ULONG)nfd, POLL_TIMEOUT_MS);
#else
        int rc = poll(pfd, (nfds_t)nfd, POLL_TIMEOUT_MS);
#endif
        if (rc < 0) {
            if (sock_errno() == ERR_INTR) continue;
            break;
        }
        if (rc == 0) continue;             /* timeout, loop again */

        /* ---- the listening socket ---- */
        if (pfd[0].revents & POLLIN) {
            sock_t cli = accept(listen_sock, NULL, NULL);
            if (cli != INVALID_SOCK) {
                int slot = -1;
                for (int i = 0; i < MAX_CLIENTS; i++) {
                    if (!g_clients[i].active) { slot = i; break; }
                }
                if (slot < 0) {
                    fprintf(stderr, "[srv] too many clients, refusing\n");
                    close_socket(cli);
                } else {
                    client_t *c = &g_clients[slot];
                    memset(c, 0, sizeof(*c));
                    c->sock   = cli;
                    c->id     = g_next_id++;
                    c->active = 1;
                    c->state  = 0;
                    set_nonblocking(cli);
                    fprintf(stderr, "[srv] client #%d connected\n", c->id);
                    logger_log(LOG_LEVEL_INFO, "CONNECT", NULL, "client connected");
                }
            }
        }

        /* ---- the client sockets ---- */
        for (int i = 1; i < nfd; i++) {
            if (pfd[i].revents == 0) continue;

            int slot = -1;
            for (int k = 0; k < MAX_CLIENTS; k++) {
                if (g_clients[k].active && g_clients[k].sock == pfd[i].fd) {
                    slot = k;
                    break;
                }
            }
            if (slot < 0) continue;

            client_t *c = &g_clients[slot];
            int keep = 1;

            if (pfd[i].revents & POLLIN) {
                if (on_client_readable(c) != 0) keep = 0;
            }
            if (keep && (pfd[i].revents & POLLOUT)) {
                if (on_client_writable(c) != 0) keep = 0;
            }
            if (keep && (pfd[i].revents & (POLLERR | POLLNVAL))) keep = 0;
            if (keep && (pfd[i].revents & POLLHUP)) {
                /* A graceful close after the last chunk is not an error. */
                if (!(c->state == 2 && c->out_final)) keep = 0;
            }

            if (!keep) close_client(c);
        }
    }

    close_socket(listen_sock);
    WSACleanup();
    logger_close();
    return APP_OK;
}
