/**
 * client.c - TCP file encryption/decryption client for HW6 - Bai 1.
 *
 *   $ ./client <server_ip> <port>
 *
 * Prompts user for:
 *   1. Operation: ENCRYPT or DECRYPT
 *   2. Key value (positive integer)
 *   3. Input file path
 *
 * Sends file to server for processing and saves the result.
 */
#include "common.h"
#include "hw6_protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <sys/stat.h>
#include <sys/types.h>
#else
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

/* Read a line from stdin and trim whitespace */
static int read_stdin_line(char *buf, int buf_size) {
    if (fgets(buf, buf_size, stdin) == NULL) return 0;
    size_t n = strlen(buf);
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) {
        buf[--n] = '\0';
    }
    /* Also trim leading whitespace */
    while (n > 0 && isspace((unsigned char)buf[0])) {
        memmove(buf, buf + 1, n);
        n--;
    }
    return (int)n;
}

/* Parse port number from string */
static int parse_port(const char *s, int *out) {
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || v <= 0 || v > 65535) return -1;
    *out = (int)v;
    return 0;
}

/* Send file data to server */
static int send_file(SOCKET sock, FILE *fp, size_t file_size) {
    uint8_t chunk[HW6_CHUNK_SIZE];
    size_t sent = 0;

    while (sent < file_size) {
        size_t to_read = (sent + HW6_CHUNK_SIZE > file_size)
                         ? (file_size - sent) : HW6_CHUNK_SIZE;
        size_t n = fread(chunk, 1, to_read, fp);
        if (n == 0) {
            if (ferror(fp)) return -1;
            break;
        }

        if (send_protocol_message(sock, OP_FILE_DATA, chunk, (uint16_t)n) != 0) {
            return -1;
        }
        sent += n;
    }

    /* Send end-of-file marker */
    return send_protocol_message(sock, OP_FILE_DATA, NULL, 0);
}

/* Receive file data from server */
static int receive_file(SOCKET sock, const char *output_path) {
    FILE *fp = fopen(output_path, "wb");
    if (fp == NULL) {
        fprintf(stderr, "[cli] Error: cannot create output file '%s'\n", output_path);
        return -1;
    }

    while (1) {
        uint8_t opcode;
        uint16_t length;

        int ret = recv_protocol_header(sock, &opcode, &length);
        if (ret <= 0) {
            fprintf(stderr, "[cli] Server disconnected unexpectedly\n");
            fclose(fp);
            return -1;
        }

        if (opcode == OP_FILE_DATA) {
            if (length == 0) {
                /* End of file transfer */
                break;
            }

            uint8_t *data = (uint8_t *)malloc(length);
            if (data == NULL) {
                fprintf(stderr, "[cli] Memory allocation failed\n");
                fclose(fp);
                return -1;
            }

            int received = recv_payload(sock, data, length);
            if (received <= 0) {
                fprintf(stderr, "[cli] Failed to receive data chunk\n");
                free(data);
                fclose(fp);
                return -1;
            }

            fwrite(data, 1, received, fp);
            free(data);
        } else if (opcode == OP_ERROR) {
            char error_msg[256] = {0};
            if (length > 0) {
                uint16_t to_read = (length < sizeof(error_msg) - 1) ? length : sizeof(error_msg) - 1;
                recv_payload(sock, error_msg, to_read);
                error_msg[to_read] = '\0';
            }
            fprintf(stderr, "[cli] Server error: %s\n", error_msg);
            fclose(fp);
            return -1;
        } else {
            fprintf(stderr, "[cli] Unexpected opcode: %d\n", opcode);
            /* Consume any payload */
            if (length > 0) {
                uint8_t *dummy = (uint8_t *)malloc(length);
                if (dummy) {
                    recv_payload(sock, dummy, length);
                    free(dummy);
                }
            }
        }
    }

    fclose(fp);
    return 0;
}

/* Get file size */
static size_t get_file_size(const char *path) {
#ifdef _WIN32
    struct _stat st;
    if (_stat(path, &st) == 0) {
        return (size_t)st.st_size;
    }
#else
    struct stat st;
    if (stat(path, &st) == 0) {
        return (size_t)st.st_size;
    }
#endif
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
    printf("\n=== HW6 File Encryption/Decryption Client ===\n\n");

    /* Get operation mode */
    char op_buf[16];
    printf("Select operation (ENCRYPT/DECRYPT): ");
    if (read_stdin_line(op_buf, sizeof(op_buf)) == 0) {
        printf("No input, exiting.\n");
        closesocket(sock);
        WSACleanup();
        return APP_OK;
    }

    int encrypt_mode = 1;  /* Default to encrypt */
    if (strcasecmp(op_buf, "DECRYPT") == 0 || strcasecmp(op_buf, "D") == 0) {
        encrypt_mode = 0;
    } else if (strcasecmp(op_buf, "ENCRYPT") != 0 && strcasecmp(op_buf, "E") != 0) {
        fprintf(stderr, "Invalid operation '%s'. Defaulting to ENCRYPT.\n", op_buf);
    }

    /* Get key */
    char key_buf[32];
    printf("Enter Caesar cipher key (positive integer, 1-25): ");
    if (read_stdin_line(key_buf, sizeof(key_buf)) == 0) {
        printf("No input, exiting.\n");
        closesocket(sock);
        WSACleanup();
        return APP_OK;
    }

    int key = atoi(key_buf);
    if (key <= 0) {
        fprintf(stderr, "Invalid key '%s'. Key must be a positive integer.\n", key_buf);
        closesocket(sock);
        WSACleanup();
        return APP_USAGE_ERROR;
    }

    /* Get input file path */
    char file_path[512];
    printf("Enter input file path: ");
    if (read_stdin_line(file_path, sizeof(file_path)) == 0) {
        printf("No input, exiting.\n");
        closesocket(sock);
        WSACleanup();
        return APP_OK;
    }

    /* Check if file exists and get its size */
    FILE *fp = fopen(file_path, "rb");
    if (fp == NULL) {
        fprintf(stderr, "Error: cannot open file '%s'\n", file_path);
        closesocket(sock);
        WSACleanup();
        return APP_FILE_ERROR;
    }

    size_t file_size = get_file_size(file_path);
    printf("File size: %zu bytes\n", file_size);

    /* Generate the output file name: "<dir>/<basename>.enc" or ".dec",
       so the result lands next to the input file. */
    const char *last_sep = strrchr(file_path, '\\');
    if (last_sep == NULL) last_sep = strrchr(file_path, '/');

    const char *basename = (last_sep == NULL) ? file_path : last_sep + 1;
    const char *suffix   = encrypt_mode ? ".enc" : ".dec";

    char output_path[512];
    int written;
    if (last_sep == NULL) {
        written = snprintf(output_path, sizeof(output_path), "%s%s",
                           basename, suffix);
    } else {
        written = snprintf(output_path, sizeof(output_path), "%.*s%s%s",
                           (int)(last_sep - file_path + 1), file_path,
                           basename, suffix);
    }
    if (written < 0 || (size_t)written >= sizeof(output_path)) {
        fprintf(stderr, "Error: file name '%s' is too long\n", basename);
        fclose(fp);
        closesocket(sock);
        WSACleanup();
        return APP_USAGE_ERROR;
    }

    /* Send operation and key to server */
    uint8_t opcode = encrypt_mode ? OP_ENCRYPT : OP_DECRYPT;
    printf("Sending %s request with key=%d...\n",
           encrypt_mode ? "ENCRYPT" : "DECRYPT", key);

    if (send_protocol_message(sock, opcode, key_buf, (uint16_t)strlen(key_buf)) != 0) {
        fprintf(stderr, "Error: failed to send request to server\n");
        fclose(fp);
        closesocket(sock);
        WSACleanup();
        return APP_NETWORK_ERROR;
    }

    /* Send file data to server */
    printf("Sending file data...\n");
    if (send_file(sock, fp, file_size) != 0) {
        fprintf(stderr, "Error: failed to send file data\n");
        fclose(fp);
        closesocket(sock);
        WSACleanup();
        return APP_NETWORK_ERROR;
    }
    fclose(fp);
    printf("File data sent (%zu bytes)\n", file_size);

    /* Receive processed file from server */
    printf("Receiving processed file...\n");
    if (receive_file(sock, output_path) != 0) {
        fprintf(stderr, "Error: failed to receive processed file\n");
        closesocket(sock);
        WSACleanup();
        return APP_PROTOCOL_ERROR;
    }

    size_t result_size = get_file_size(output_path);
    printf("Success! Processed file saved as: %s (%zu bytes)\n", output_path, result_size);

    closesocket(sock);
    WSACleanup();
    return APP_OK;
}
