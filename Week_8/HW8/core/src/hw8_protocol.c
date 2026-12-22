/**
 * hw8_protocol.c - Non-blocking socket helpers, readv() wrapper, and string splitter.
 */
#include "hw8_protocol.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

int hw8_set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) return -1;
    return 0;
}

int hw8_split_string(const char *input, size_t len,
                     char *digits, size_t *out_len1,
                     char *letters, size_t *out_len2) {
    size_t d_idx = 0;
    size_t l_idx = 0;

    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)input[i];
        if (isdigit(c)) {
            digits[d_idx++] = (char)c;
        } else if (isalpha(c)) {
            letters[l_idx++] = (char)c;
        } else {
            memcpy(digits, "Error", 6);
            letters[0] = '\0';
            *out_len1 = 5;
            *out_len2 = 0;
            return -1;
        }
    }

    digits[d_idx] = '\0';
    letters[l_idx] = '\0';
    *out_len1 = d_idx;
    *out_len2 = l_idx;
    return 0;
}

int hw8_nb_send_all(int fd, const void *buf, size_t len, int timeout_ms) {
    const char *p = (const char *)buf;
    size_t sent = 0;

    while (sent < len) {
        ssize_t n = send(fd, p + sent, len - sent, 0);
        if (n > 0) {
            sent += (size_t)n;
            continue;
        }
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            struct pollfd pfd;
            pfd.fd = fd;
            pfd.events = POLLOUT;
            pfd.revents = 0;

            int rc = poll(&pfd, 1, timeout_ms);
            if (rc <= 0) {
                if (rc < 0 && errno == EINTR) continue;
                return -1;
            }
            if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
                return -1;
            }
            continue;
        }
        return -1;
    }
    return 0;
}

int hw8_nb_recv_all(int fd, void *buf, size_t len, int timeout_ms) {
    char *p = (char *)buf;
    size_t got = 0;

    while (got < len) {
        ssize_t n = recv(fd, p + got, len - got, 0);
        if (n > 0) {
            got += (size_t)n;
            continue;
        }
        if (n == 0) {
            return 0;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            struct pollfd pfd;
            pfd.fd = fd;
            pfd.events = POLLIN;
            pfd.revents = 0;

            int rc = poll(&pfd, 1, timeout_ms);
            if (rc <= 0) {
                if (rc < 0 && errno == EINTR) continue;
                return -1;
            }
            if (pfd.revents & (POLLERR | POLLNVAL)) {
                return -1;
            }
            continue;
        }
        return -1;
    }
    return 1;
}

int hw8_nb_readv_all(int fd, const struct iovec *iov, int iovcnt, int timeout_ms) {
    if (iovcnt <= 0 || iovcnt > 8) return -1;

    struct iovec local_iov[8];
    size_t total_remaining = 0;
    for (int i = 0; i < iovcnt; i++) {
        local_iov[i] = iov[i];
        total_remaining += local_iov[i].iov_len;
    }

    int idx = 0;
    while (total_remaining > 0) {
        while (idx < iovcnt && local_iov[idx].iov_len == 0) {
            idx++;
        }
        if (idx >= iovcnt) break;

        ssize_t n = readv(fd, &local_iov[idx], iovcnt - idx);
        if (n > 0) {
            size_t rem = (size_t)n;
            total_remaining -= rem;
            while (rem > 0 && idx < iovcnt) {
                if (rem >= local_iov[idx].iov_len) {
                    rem -= local_iov[idx].iov_len;
                    local_iov[idx].iov_len = 0;
                    idx++;
                } else {
                    local_iov[idx].iov_base = (char *)local_iov[idx].iov_base + rem;
                    local_iov[idx].iov_len -= rem;
                    rem = 0;
                }
            }
            continue;
        }
        if (n == 0) {
            return 0;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            struct pollfd pfd;
            pfd.fd = fd;
            pfd.events = POLLIN;
            pfd.revents = 0;

            int rc = poll(&pfd, 1, timeout_ms);
            if (rc <= 0) {
                if (rc < 0 && errno == EINTR) continue;
                return -1;
            }
            if (pfd.revents & (POLLERR | POLLNVAL)) {
                return -1;
            }
            continue;
        }
        return -1;
    }
    return 1;
}
