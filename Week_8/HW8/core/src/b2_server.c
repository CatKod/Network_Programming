/**
 * b2_server.c - HW8 Bai 2: Signal-driven I/O (SIGIO) UDP DNS resolution server.
 *
 *   $ ./server_b2 <Port_Number>
 *
 * Uses a UDP socket configured for signal-driven I/O (F_SETOWN + O_ASYNC/FASYNC +
 * O_NONBLOCK). When SIGIO arrives, drains all pending datagrams via recvfrom(),
 * resolves the domain name or IPv4 address, and sends the result via sendto().
 */
#include "common.h"
#include "hw8_dns.h"
#include "hw8_protocol.h"
#include "logger.h"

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

static volatile sig_atomic_t g_running = 1;
static volatile sig_atomic_t g_sigio_ready = 0;

static void handle_stop(int sig) {
    (void)sig;
    g_running = 0;
}

static void handle_sigio(int sig) {
    (void)sig;
    g_sigio_ready = 1;
}

static void drain_udp_socket(int sock_fd) {
    char query[HW8_DNS_BUF_SIZE];
    char resp[HW8_DNS_BUF_SIZE];

    for (;;) {
        struct sockaddr_in cli_addr;
        socklen_t cli_len = sizeof(cli_addr);
        ssize_t n = recvfrom(sock_fd, query, sizeof(query) - 1, 0,
                             (struct sockaddr *)&cli_addr, &cli_len);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            perror("recvfrom");
            break;
        }

        query[n] = '\0';
        size_t len = (size_t)n;
        while (len > 0 && (query[len - 1] == '\n' || query[len - 1] == '\r')) {
            query[--len] = '\0';
        }

        char cli_str[64];
        snprintf(cli_str, sizeof(cli_str), "%s:%d",
                 inet_ntoa(cli_addr.sin_addr), ntohs(cli_addr.sin_port));

        hw8_resolve_query(query, resp, sizeof(resp));
        logger_log(LOG_LEVEL_INFO, "DNS_QUERY", cli_str, query);

        ssize_t sent = sendto(sock_fd, resp, strlen(resp), 0,
                              (struct sockaddr *)&cli_addr, cli_len);
        if (sent < 0) {
            perror("sendto");
            logger_log(LOG_LEVEL_ERR, "DNS_REPLY", cli_str, "sendto failed");
        }
    }
}

int main(int argc, char *argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <Port_Number>\n", argv[0]);
        return APP_USAGE_ERROR;
    }

    char *endptr = NULL;
    long port_val = strtol(argv[1], &endptr, 10);
    if (endptr == argv[1] || *endptr != '\0' || port_val <= 0 || port_val > 65535) {
        fprintf(stderr, "Invalid port number: %s\n", argv[1]);
        return APP_USAGE_ERROR;
    }

    mkdir_one("logs");
    if (logger_init(LOG_FILE_PATH) != 0) {
        fprintf(stderr, "Warning: could not open log file %s\n", LOG_FILE_PATH);
    }

    struct sigaction sa_stop;
    memset(&sa_stop, 0, sizeof(sa_stop));
    sa_stop.sa_handler = handle_stop;
    sigemptyset(&sa_stop.sa_mask);
    sigaction(SIGINT, &sa_stop, NULL);
    sigaction(SIGTERM, &sa_stop, NULL);

    struct sigaction sa_io;
    memset(&sa_io, 0, sizeof(sa_io));
    sa_io.sa_handler = handle_sigio;
    sigemptyset(&sa_io.sa_mask);
    if (sigaction(SIGIO, &sa_io, NULL) < 0) {
        perror("sigaction(SIGIO)");
        logger_close();
        return APP_NETWORK_ERROR;
    }

    int sock_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock_fd < 0) {
        perror("socket");
        logger_close();
        return APP_NETWORK_ERROR;
    }

    int opt = 1;
    setsockopt(sock_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family      = AF_INET;
    serv_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    serv_addr.sin_port        = htons((uint16_t)port_val);

    if (bind(sock_fd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("bind");
        close(sock_fd);
        logger_close();
        return APP_NETWORK_ERROR;
    }

    if (fcntl(sock_fd, F_SETOWN, getpid()) < 0) {
        perror("fcntl(F_SETOWN)");
        close(sock_fd);
        logger_close();
        return APP_NETWORK_ERROR;
    }

    int flags = fcntl(sock_fd, F_GETFL, 0);
    if (flags < 0 || fcntl(sock_fd, F_SETFL, flags | O_NONBLOCK | O_ASYNC) < 0) {
        perror("fcntl(O_NONBLOCK | O_ASYNC)");
        close(sock_fd);
        logger_close();
        return APP_NETWORK_ERROR;
    }

    sigset_t block_mask, old_mask;
    sigemptyset(&block_mask);
    sigaddset(&block_mask, SIGIO);
    if (sigprocmask(SIG_BLOCK, &block_mask, &old_mask) < 0) {
        perror("sigprocmask");
        close(sock_fd);
        logger_close();
        return APP_NETWORK_ERROR;
    }

    printf("[Server B2] Signal-driven (SIGIO) UDP DNS server listening on port %ld...\n",
           port_val);
    logger_info("Server B2 (SIGIO UDP) started on port %ld", port_val);

    while (g_running) {
#ifdef __CYGWIN__
        /* Cygwin's FASYNC does not always deliver SIGIO for Winsock UDP sockets. */
        struct pollfd pfd;
        pfd.fd      = sock_fd;
        pfd.events  = POLLIN;
        pfd.revents = 0;
        int rc = poll(&pfd, 1, 200);
        if (rc > 0 && (pfd.revents & POLLIN)) {
            drain_udp_socket(sock_fd);
        } else if (g_sigio_ready) {
            g_sigio_ready = 0;
            drain_udp_socket(sock_fd);
        }
#else
        while (!g_sigio_ready && g_running) {
            sigsuspend(&old_mask);
        }
        if (!g_running) break;

        g_sigio_ready = 0;
        drain_udp_socket(sock_fd);
#endif
    }

    sigprocmask(SIG_SETMASK, &old_mask, NULL);
    close(sock_fd);
    logger_info("Server B2 stopped");
    logger_close();
    return APP_OK;
}
