/**
 * client.c - HW7 Bai 1 : TCP file encryption/decryption client.
 *
 *   $ ./client <server_ip> <port>
 *
 * Prompts the user for:
 *   1. The operation: ENCRYPT or DECRYPT
 *   2. The Caesar key (a positive integer)
 *   3. The input file path
 *
 * The file is sent to the server, which ciphers it and sends the result
 * back.  The result is stored next to the input file as "<name>.enc" or
 * "<name>.dec".
 */
#include "common.h"
#include "hw7_protocol.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <sys/stat.h>
#include <sys/types.h>
#define strcasecmp _stricmp
typedef SOCKET sock_t;
#define INVALID_SOCK INVALID_SOCKET
#define close_socket(s) closesocket(s)
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
typedef int sock_t;
#define INVALID_SOCK (-1)
#define close_socket(s) close(s)
#endif

/* Read a line from stdin and trim the surrounding whitespace */
static int read_stdin_line(char *buf, int buf_size) {
    if (fgets(buf, buf_size, stdin) == NULL) return 0;

    /* Skip a UTF-8 BOM: PowerShell pipes prepend one to the native program. */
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

static void set_nonblocking(sock_t s) {
#ifdef _WIN32
    u_long mode = 1;
    ioctlsocket(s, FIONBIO, &mode);
#else
    int flags = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, flags | O_NONBLOCK);
#endif
}

static size_t get_file_size(const char *path) {
#ifdef _WIN32
    struct _stat st;
    if (_stat(path, &st) == 0) return (size_t)st.st_size;
#else
    struct stat st;
    if (stat(path, &st) == 0) return (size_t)st.st_size;
#endif
    return 0;
}

/* Send the file to the server, then close the transfer. */
static int send_file(sock_t sock, FILE *fp, size_t file_size) {
    uint8_t chunk[HW7_CHUNK_SIZE];
    size_t  sent = 0;

    while (sent < file_size) {
        size_t to_read = (sent + HW7_CHUNK_SIZE > file_size)
                       ? (file_size - sent) : HW7_CHUNK_SIZE;
        size_t n = fread(chunk, 1, to_read, fp);
        if (n == 0) {
            if (ferror(fp)) return -1;
            break;
        }
        if (hw7_send_message(sock, OP_FILE_DATA, chunk, (uint16_t)n) != 0) {
            return -1;
        }
        sent += n;
    }

    /* End of file marker. */
    return hw7_send_message(sock, OP_FILE_DATA, NULL, 0);
}

/* Receive the result file and store it at <output_path>. */
static int receive_file(sock_t sock, const char *output_path) {
    FILE *fp = fopen(output_path, "wb");
    if (fp == NULL) {
        fprintf(stderr, "[cli] Error: cannot create the output file '%s'\n",
                output_path);
        return -1;
    }

    uint8_t  opcode = 0;
    uint16_t length = 0;
    uint8_t *data = (uint8_t *)malloc(HW7_MAX_PAYLOAD);

    if (data == NULL) {
        fprintf(stderr, "[cli] Error: out of memory\n");
        fclose(fp);
        return -1;
    }

    while (1) {
        int r = hw7_recv_message(sock, &opcode, data, &length,
                                 HW7_MAX_PAYLOAD, 30000);
        if (r != 0) {
            fprintf(stderr, "[cli] The server closed the connection unexpectedly\n");
            free(data);
            fclose(fp);
            return -1;
        }

        if (opcode == OP_FILE_DATA) {
            if (length == 0) break;          /* end of the transfer */

            if (fwrite(data, 1, length, fp) != length) {
                fprintf(stderr, "[cli] Error: cannot write to '%s'\n", output_path);
                free(data);
                fclose(fp);
                return -1;
            }
        } else if (opcode == OP_ERROR) {
            char msg[256] = {0};
            if (length > 0) {
                size_t n = (length < sizeof(msg) - 1) ? length : sizeof(msg) - 1;
                memcpy(msg, data, n);
                msg[n] = '\0';
            }
            fprintf(stderr, "[cli] Server error: %s\n", msg);
            free(data);
            fclose(fp);
            return -1;
        } else {
            fprintf(stderr, "[cli] Unexpected opcode: %u\n", opcode);
            free(data);
            fclose(fp);
            return -1;
        }
    }

    free(data);
    fclose(fp);
    return 0;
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

    sock_t sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == INVALID_SOCK) {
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
    printf("\n=== HW7 File Encryption/Decryption Client ===\n\n");

    /* The socket is non blocking: every wait goes through poll(). */
    set_nonblocking(sock);

    /* ---- the operation ---- */
    char op_buf[16];
    printf("Select operation (ENCRYPT/DECRYPT): ");
    fflush(stdout);
    if (read_stdin_line(op_buf, sizeof(op_buf)) == 0) {
        printf("No input, exiting.\n");
        close_socket(sock);
        WSACleanup();
        return APP_OK;
    }

    int encrypt_mode = 1;
    if (strcasecmp(op_buf, "DECRYPT") == 0 || strcasecmp(op_buf, "D") == 0) {
        encrypt_mode = 0;
    } else if (strcasecmp(op_buf, "ENCRYPT") != 0 && strcasecmp(op_buf, "E") != 0) {
        fprintf(stderr, "Invalid operation '%s'. Defaulting to ENCRYPT.\n", op_buf);
    }

    /* ---- the key ---- */
    char key_buf[32];
    printf("Enter the Caesar cipher key (an integer): ");
    fflush(stdout);
    if (read_stdin_line(key_buf, sizeof(key_buf)) == 0) {
        printf("No input, exiting.\n");
        close_socket(sock);
        WSACleanup();
        return APP_OK;
    }

    int key = atoi(key_buf);
    if (key == 0) {
        fprintf(stderr, "Invalid key '%s'. The key must be an integer.\n", key_buf);
        close_socket(sock);
        WSACleanup();
        return APP_USAGE_ERROR;
    }

    /* ---- the input file ---- */
    char file_path[512];
    printf("Enter the input file path: ");
    fflush(stdout);
    if (read_stdin_line(file_path, sizeof(file_path)) == 0) {
        printf("No input, exiting.\n");
        close_socket(sock);
        WSACleanup();
        return APP_OK;
    }

    FILE *fp = fopen(file_path, "rb");
    if (fp == NULL) {
        fprintf(stderr, "Error: cannot open the file '%s'\n", file_path);
        close_socket(sock);
        WSACleanup();
        return APP_FILE_ERROR;
    }

    size_t file_size = get_file_size(file_path);
    printf("File size: %zu bytes\n", file_size);

    /* The result is stored next to the input file. */
    const char *last_sep = strrchr(file_path, '\\');
    if (last_sep == NULL) last_sep = strrchr(file_path, '/');

    const char *basename = (last_sep == NULL) ? file_path : last_sep + 1;
    const char *suffix   = encrypt_mode ? ".enc" : ".dec";

    char output_path[512];
    int written;
    if (last_sep == NULL) {
        written = snprintf(output_path, sizeof(output_path), "%s%s", basename, suffix);
    } else {
        written = snprintf(output_path, sizeof(output_path), "%.*s%s%s",
                           (int)(last_sep - file_path + 1), file_path,
                           basename, suffix);
    }
    if (written < 0 || (size_t)written >= sizeof(output_path)) {
        fprintf(stderr, "Error: the file name '%s' is too long\n", basename);
        fclose(fp);
        close_socket(sock);
        WSACleanup();
        return APP_USAGE_ERROR;
    }

    /* ---- send the operation and the key (B1) ---- */
    uint8_t opcode = encrypt_mode ? OP_ENCRYPT : OP_DECRYPT;
    printf("Sending the %s request with key=%d...\n",
           encrypt_mode ? "ENCRYPT" : "DECRYPT", key);

    if (hw7_send_message(sock, opcode, key_buf,
                          (uint16_t)strlen(key_buf)) != 0) {
        fprintf(stderr, "Error: cannot send the request to the server\n");
        fclose(fp);
        close_socket(sock);
        WSACleanup();
        return APP_NETWORK_ERROR;
    }

    /* ---- send the file (B2) ---- */
    printf("Sending the file data...\n");
    if (send_file(sock, fp, file_size) != 0) {
        fprintf(stderr, "Error: cannot send the file data\n");
        fclose(fp);
        close_socket(sock);
        WSACleanup();
        return APP_NETWORK_ERROR;
    }
    fclose(fp);
    printf("File data sent (%zu bytes)\n", file_size);

    /* ---- receive the result (B4) ---- */
    printf("Receiving the processed file...\n");
    if (receive_file(sock, output_path) != 0) {
        fprintf(stderr, "Error: cannot receive the processed file\n");
        close_socket(sock);
        WSACleanup();
        return APP_PROTOCOL_ERROR;
    }

    printf("Success! The processed file was saved as: %s (%zu bytes)\n",
           output_path, get_file_size(output_path));

    closesocket(sock);
    WSACleanup();
    return APP_OK;
}
