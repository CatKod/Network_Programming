/**
 * client.c - HW8 Bai 1: Non-blocking TCP client using readv().
 *
 *   $ ./client <IP_Addr> <Port_Number>
 *
 * Reads strings from stdin in a loop until an empty string is entered.
 * Sends each string to the server, receives the two split strings
 * simultaneously via readv(), and prints the output.
 */
#include "common.h"
#include "hw8_protocol.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#define IO_TIMEOUT_MS 10000

static int nb_connect(const char *ip, uint16_t port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    if (hw8_set_nonblocking(fd) != 0) {
        perror("fcntl(O_NONBLOCK)");
        close(fd);
        return -1;
    }

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port   = htons(port);
    if (inet_pton(AF_INET, ip, &serv_addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid IP address: %s\n", ip);
        close(fd);
        return -1;
    }

    int rc = connect(fd, (struct sockaddr *)&serv_addr, sizeof(serv_addr));
    if (rc == 0) {
        return fd;
    }
    if (errno != EINPROGRESS) {
        perror("connect");
        close(fd);
        return -1;
    }

    struct pollfd pfd;
    pfd.fd      = fd;
    pfd.events  = POLLOUT;
    pfd.revents = 0;

    rc = poll(&pfd, 1, IO_TIMEOUT_MS);
    if (rc <= 0) {
        fprintf(stderr, "Connection timed out or failed\n");
        close(fd);
        return -1;
    }

    int so_err = 0;
    socklen_t len = sizeof(so_err);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &len) < 0 || so_err != 0) {
        fprintf(stderr, "connect: %s\n", strerror(so_err ? so_err : errno));
        close(fd);
        return -1;
    }
    return fd;
}

int main(int argc, char *argv[]) {
    if (argc != 3) {
        fprintf(stderr, "Usage: %s <IP_Addr> <Port_Number>\n", argv[0]);
        return APP_USAGE_ERROR;
    }

    char *endptr = NULL;
    long port_val = strtol(argv[2], &endptr, 10);
    if (endptr == argv[2] || *endptr != '\0' || port_val <= 0 || port_val > 65535) {
        fprintf(stderr, "Invalid port number: %s\n", argv[2]);
        return APP_USAGE_ERROR;
    }

    int sock_fd = nb_connect(argv[1], (uint16_t)port_val);
    if (sock_fd < 0) {
        return APP_NETWORK_ERROR;
    }

    char line[HW8_MAX_STR_LEN + 2];
    char str1[HW8_MAX_STR_LEN + 1];
    char str2[HW8_MAX_STR_LEN + 1];

    for (;;) {
        printf("Enter string (empty to quit): ");
        fflush(stdout);

        if (fgets(line, sizeof(line), stdin) == NULL) {
            break;
        }

        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }

        if (len == 0) {
            break;
        }

        if (len > HW8_MAX_STR_LEN) {
            fprintf(stderr, "Input exceeds max length (%d)\n", HW8_MAX_STR_LEN);
            continue;
        }

        uint32_t net_len = htonl((uint32_t)len);
        if (hw8_nb_send_all(sock_fd, &net_len, sizeof(net_len), IO_TIMEOUT_MS) != 0 ||
            hw8_nb_send_all(sock_fd, line, len, IO_TIMEOUT_MS) != 0) {
            fprintf(stderr, "Failed to send request to server\n");
            close(sock_fd);
            return APP_NETWORK_ERROR;
        }

        hw8_resp_hdr_t resp_hdr;
        int rc = hw8_nb_recv_all(sock_fd, &resp_hdr, sizeof(resp_hdr), IO_TIMEOUT_MS);
        if (rc <= 0) {
            fprintf(stderr, "Server closed connection or timed out\n");
            close(sock_fd);
            return APP_NETWORK_ERROR;
        }

        uint32_t len1 = ntohl(resp_hdr.len1);
        uint32_t len2 = ntohl(resp_hdr.len2);
        if (len1 > HW8_MAX_STR_LEN || len2 > HW8_MAX_STR_LEN) {
            fprintf(stderr, "Protocol error: response too large\n");
            close(sock_fd);
            return APP_PROTOCOL_ERROR;
        }

        struct iovec iov[2];
        iov[0].iov_base = str1;
        iov[0].iov_len  = len1;
        iov[1].iov_base = str2;
        iov[1].iov_len  = len2;

        rc = hw8_nb_readv_all(sock_fd, iov, 2, IO_TIMEOUT_MS);
        if (rc <= 0) {
            fprintf(stderr, "Failed to receive response via readv()\n");
            close(sock_fd);
            return APP_NETWORK_ERROR;
        }

        str1[len1] = '\0';
        str2[len2] = '\0';

        if (len1 > 0) {
            printf("%s\n", str1);
        }
        if (len2 > 0) {
            printf("%s\n", str2);
        }
    }

    close(sock_fd);
    return APP_OK;
}
