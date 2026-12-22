/**
 * server.c - HW8 Bai 1: Non-blocking TCP server using poll() and writev().
 *
 *   $ ./server <Port_Number>
 *
 * Receives a string from each client, splits it into two strings:
 *   - digits  (only '0'..'9')
 *   - letters (only 'a'..'z', 'A'..'Z')
 * Sends both strings simultaneously to the client using writev().
 * If the input contains any other character, sends "Error" to the client.
 */
#include "common.h"
#include "hw8_protocol.h"
#include "logger.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#define BACKLOG         16
#define MAX_CLIENTS     64
#define POLL_TIMEOUT_MS 1000

typedef enum {
    STATE_RECV_HDR = 0,
    STATE_RECV_BODY,
    STATE_SEND_RESP
} client_state_t;

typedef struct {
    int            fd;
    char           addr_str[64];
    client_state_t state;

    /* Incoming request */
    uint8_t        hdr_buf[4];
    size_t         hdr_got;
    uint32_t       req_len;
    char           req_buf[HW8_MAX_STR_LEN + 1];
    size_t         req_got;

    /* Outgoing response via writev() */
    hw8_resp_hdr_t resp_hdr;
    char           digits[HW8_MAX_STR_LEN + 1];
    char           letters[HW8_MAX_STR_LEN + 1];
    struct iovec   iov[3];
    int            iov_idx;
} client_slot_t;

static volatile sig_atomic_t g_running = 1;

static void handle_signal(int sig) {
    (void)sig;
    g_running = 0;
}

static void reset_client_for_next(client_slot_t *c) {
    c->state   = STATE_RECV_HDR;
    c->hdr_got = 0;
    c->req_len = 0;
    c->req_got = 0;
    c->iov_idx = 0;
}

static void close_client(client_slot_t *clients, struct pollfd *pfds, int idx) {
    if (clients[idx].fd >= 0) {
        logger_log(LOG_LEVEL_INFO, "DISCONNECT", clients[idx].addr_str, "closed");
        printf("[Server] Client disconnected: %s\n", clients[idx].addr_str);
        close(clients[idx].fd);
        clients[idx].fd = -1;
        pfds[idx + 1].fd = -1;
        pfds[idx + 1].events = 0;
        pfds[idx + 1].revents = 0;
    }
}

static void prepare_response(client_slot_t *c) {
    size_t len1 = 0;
    size_t len2 = 0;
    int rc = hw8_split_string(c->req_buf, c->req_len,
                              c->digits, &len1,
                              c->letters, &len2);

    if (rc == 0) {
        logger_log(LOG_LEVEL_INFO, "SPLIT", c->addr_str,
                   "ok");
    } else {
        logger_log(LOG_LEVEL_WARN, "SPLIT", c->addr_str,
                   "invalid character -> Error");
    }

    c->resp_hdr.len1 = htonl((uint32_t)len1);
    c->resp_hdr.len2 = htonl((uint32_t)len2);

    c->iov[0].iov_base = &c->resp_hdr;
    c->iov[0].iov_len  = sizeof(c->resp_hdr);
    c->iov[1].iov_base = c->digits;
    c->iov[1].iov_len  = len1;
    c->iov[2].iov_base = c->letters;
    c->iov[2].iov_len  = len2;
    c->iov_idx         = 0;
    c->state           = STATE_SEND_RESP;
}

/* Returns 1 if more work / stay open, 0 if client should be closed. */
static int handle_client_read(client_slot_t *c, struct pollfd *pfd) {
    if (c->state == STATE_RECV_HDR) {
        while (c->hdr_got < 4) {
            ssize_t n = recv(c->fd, c->hdr_buf + c->hdr_got, 4 - c->hdr_got, 0);
            if (n > 0) {
                c->hdr_got += (size_t)n;
            } else if (n == 0) {
                return 0;
            } else if (errno == EINTR) {
                continue;
            } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return 1;
            } else {
                return 0;
            }
        }

        uint32_t net_len = 0;
        memcpy(&net_len, c->hdr_buf, 4);
        c->req_len = ntohl(net_len);
        if (c->req_len > HW8_MAX_STR_LEN) {
            logger_log(LOG_LEVEL_ERR, "RECV", c->addr_str, "payload too large");
            return 0;
        }
        c->req_got = 0;
        c->state   = STATE_RECV_BODY;
    }

    if (c->state == STATE_RECV_BODY) {
        while (c->req_got < c->req_len) {
            ssize_t n = recv(c->fd, c->req_buf + c->req_got, c->req_len - c->req_got, 0);
            if (n > 0) {
                c->req_got += (size_t)n;
            } else if (n == 0) {
                return 0;
            } else if (errno == EINTR) {
                continue;
            } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return 1;
            } else {
                return 0;
            }
        }

        c->req_buf[c->req_len] = '\0';
        prepare_response(c);
        pfd->events = POLLOUT;
    }
    return 1;
}

/* Returns 1 if stay open, 0 if client should be closed. */
static int handle_client_write(client_slot_t *c, struct pollfd *pfd) {
    while (c->iov_idx < 3) {
        while (c->iov_idx < 3 && c->iov[c->iov_idx].iov_len == 0) {
            c->iov_idx++;
        }
        if (c->iov_idx >= 3) break;

        ssize_t n = writev(c->fd, &c->iov[c->iov_idx], 3 - c->iov_idx);
        if (n > 0) {
            size_t rem = (size_t)n;
            while (rem > 0 && c->iov_idx < 3) {
                if (rem >= c->iov[c->iov_idx].iov_len) {
                    rem -= c->iov[c->iov_idx].iov_len;
                    c->iov[c->iov_idx].iov_len = 0;
                    c->iov_idx++;
                } else {
                    c->iov[c->iov_idx].iov_base =
                        (char *)c->iov[c->iov_idx].iov_base + rem;
                    c->iov[c->iov_idx].iov_len -= rem;
                    rem = 0;
                }
            }
            continue;
        }
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            return 1;
        }
        return 0;
    }

    reset_client_for_next(c);
    pfd->events = POLLIN;
    return 1;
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

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);
    signal(SIGPIPE, SIG_IGN);

    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("socket");
        logger_close();
        return APP_NETWORK_ERROR;
    }

    int opt = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    if (hw8_set_nonblocking(listen_fd) != 0) {
        perror("fcntl(O_NONBLOCK)");
        close(listen_fd);
        logger_close();
        return APP_NETWORK_ERROR;
    }

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family      = AF_INET;
    serv_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    serv_addr.sin_port        = htons((uint16_t)port_val);

    if (bind(listen_fd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("bind");
        close(listen_fd);
        logger_close();
        return APP_NETWORK_ERROR;
    }

    if (listen(listen_fd, BACKLOG) < 0) {
        perror("listen");
        close(listen_fd);
        logger_close();
        return APP_NETWORK_ERROR;
    }

    client_slot_t clients[MAX_CLIENTS];
    struct pollfd pfds[MAX_CLIENTS + 1];

    pfds[0].fd     = listen_fd;
    pfds[0].events = POLLIN;
    pfds[0].revents = 0;

    for (int i = 0; i < MAX_CLIENTS; i++) {
        clients[i].fd      = -1;
        pfds[i + 1].fd     = -1;
        pfds[i + 1].events = 0;
        pfds[i + 1].revents = 0;
    }

    printf("[Server] Non-blocking TCP server listening on port %ld...\n", port_val);
    logger_info("Server started on port %ld", port_val);

    while (g_running) {
        int ready = poll(pfds, MAX_CLIENTS + 1, POLL_TIMEOUT_MS);
        if (ready < 0) {
            if (errno == EINTR) continue;
            perror("poll");
            break;
        }
        if (ready == 0) continue;

        /* 1. Accept any pending incoming connections */
        if (pfds[0].revents & POLLIN) {
            for (;;) {
                struct sockaddr_in cli_addr;
                socklen_t cli_len = sizeof(cli_addr);
                int cfd = accept(listen_fd, (struct sockaddr *)&cli_addr, &cli_len);
                if (cfd < 0) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                    if (errno == EINTR) continue;
                    perror("accept");
                    break;
                }

                if (hw8_set_nonblocking(cfd) != 0) {
                    close(cfd);
                    continue;
                }

                int slot = -1;
                for (int i = 0; i < MAX_CLIENTS; i++) {
                    if (clients[i].fd < 0) {
                        slot = i;
                        break;
                    }
                }
                if (slot < 0) {
                    fprintf(stderr, "[Server] Max clients reached, rejecting connection\n");
                    close(cfd);
                    continue;
                }

                clients[slot].fd = cfd;
                snprintf(clients[slot].addr_str, sizeof(clients[slot].addr_str),
                         "%s:%d", inet_ntoa(cli_addr.sin_addr), ntohs(cli_addr.sin_port));
                reset_client_for_next(&clients[slot]);

                pfds[slot + 1].fd     = cfd;
                pfds[slot + 1].events = POLLIN;
                pfds[slot + 1].revents = 0;

                printf("[Server] Client connected: %s\n", clients[slot].addr_str);
                logger_log(LOG_LEVEL_INFO, "CONNECT", clients[slot].addr_str, "accepted");
            }
        }

        /* 2. Handle active client sockets */
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i].fd < 0) continue;
            short rev = pfds[i + 1].revents;
            if (rev == 0) continue;

            if (rev & (POLLERR | POLLNVAL)) {
                close_client(clients, pfds, i);
                continue;
            }

            if ((rev & POLLIN) && clients[i].state != STATE_SEND_RESP) {
                if (!handle_client_read(&clients[i], &pfds[i + 1])) {
                    close_client(clients, pfds, i);
                    continue;
                }
            }

            /* Try immediate writev() when transitioning to STATE_SEND_RESP or on POLLOUT */
            if (clients[i].state == STATE_SEND_RESP &&
                ((rev & POLLOUT) || (pfds[i + 1].events & POLLOUT))) {
                if (!handle_client_write(&clients[i], &pfds[i + 1])) {
                    close_client(clients, pfds, i);
                    continue;
                }
            }

            if ((rev & POLLHUP) && clients[i].fd >= 0 && clients[i].state != STATE_SEND_RESP) {
                close_client(clients, pfds, i);
            }
        }
    }

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd >= 0) {
            close(clients[i].fd);
        }
    }
    close(listen_fd);
    logger_info("Server stopped");
    logger_close();
    return APP_OK;
}
