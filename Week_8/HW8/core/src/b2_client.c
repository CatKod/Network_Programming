/**
 * b2_client.c - HW8 Bai 2: Signal-driven I/O (SIGIO) UDP DNS client.
 *
 *   $ ./client_b2 <IP_Addr> <Port_Number>
 *
 * Reads domain names or IPv4 addresses from stdin until an empty string is entered,
 * sends each query over UDP to the server, waits for SIGIO (or timeout), and
 * displays the resolved result.
 */
#include "common.h"
#include "hw8_dns.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef O_ASYNC
#ifdef FASYNC
#define O_ASYNC FASYNC
#endif
#endif

#define DNS_TIMEOUT_MS 5000

static volatile sig_atomic_t g_sigio_ready = 0;

static void handle_sigio(int sig) {
    (void)sig;
    g_sigio_ready = 1;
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

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port   = htons((uint16_t)port_val);
    if (inet_pton(AF_INET, argv[1], &serv_addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid IP address: %s\n", argv[1]);
        return APP_USAGE_ERROR;
    }

    struct sigaction sa_io;
    memset(&sa_io, 0, sizeof(sa_io));
    sa_io.sa_handler = handle_sigio;
    sigemptyset(&sa_io.sa_mask);
    if (sigaction(SIGIO, &sa_io, NULL) < 0) {
        perror("sigaction(SIGIO)");
        return APP_NETWORK_ERROR;
    }

    int sock_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock_fd < 0) {
        perror("socket");
        return APP_NETWORK_ERROR;
    }

    if (fcntl(sock_fd, F_SETOWN, getpid()) < 0) {
        perror("fcntl(F_SETOWN)");
        close(sock_fd);
        return APP_NETWORK_ERROR;
    }

    int flags = fcntl(sock_fd, F_GETFL, 0);
    if (flags < 0 || fcntl(sock_fd, F_SETFL, flags | O_NONBLOCK | O_ASYNC) < 0) {
        perror("fcntl(O_NONBLOCK | O_ASYNC)");
        close(sock_fd);
        return APP_NETWORK_ERROR;
    }

    char line[HW8_DNS_BUF_SIZE];
    char resp[HW8_DNS_BUF_SIZE];

    for (;;) {
        printf("Enter domain or IP (empty to quit): ");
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

        g_sigio_ready = 0;
        ssize_t sent = sendto(sock_fd, line, len, 0,
                              (struct sockaddr *)&serv_addr, sizeof(serv_addr));
        if (sent < 0) {
            perror("sendto");
            close(sock_fd);
            return APP_NETWORK_ERROR;
        }

        /* Wait for SIGIO or poll readiness with timeout */
        struct pollfd pfd;
        pfd.fd      = sock_fd;
        pfd.events  = POLLIN;
        pfd.revents = 0;

        int got_reply = 0;
        for (int tries = 0; tries < 2; tries++) {
            int rc = poll(&pfd, 1, DNS_TIMEOUT_MS);
            if (rc > 0 && (pfd.revents & POLLIN)) {
                got_reply = 1;
                break;
            }
            if (rc < 0 && errno == EINTR) {
                if (g_sigio_ready) {
                    got_reply = 1;
                    break;
                }
                continue;
            }
            break;
        }

        if (!got_reply) {
            fprintf(stderr, "Request timed out\n");
            continue;
        }

        ssize_t n = recvfrom(sock_fd, resp, sizeof(resp) - 1, 0, NULL, NULL);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                fprintf(stderr, "No response available\n");
                continue;
            }
            perror("recvfrom");
            close(sock_fd);
            return APP_NETWORK_ERROR;
        }
        resp[n] = '\0';
        printf("%s\n", resp);
    }

    close(sock_fd);
    return APP_OK;
}
