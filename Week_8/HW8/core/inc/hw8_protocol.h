#ifndef HW8_PROTOCOL_H
#define HW8_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>
#include <sys/uio.h>

#define HW8_MAX_STR_LEN 4096

/* Response header sent before the two strings (digits + letters, or "Error" + ""). */
typedef struct {
    uint32_t len1; /* network byte order: length of first string (digits or "Error") */
    uint32_t len2; /* network byte order: length of second string (letters or 0)     */
} hw8_resp_hdr_t;

/**
 * Put a socket descriptor into non-blocking mode (O_NONBLOCK).
 * Returns 0 on success, -1 on error.
 */
int hw8_set_nonblocking(int fd);

/**
 * Split `input` (of length `len`) into `digits` and `letters`.
 * Returns:
 *   0  if all characters are ASCII digits ('0'-'9') or ASCII letters ('a'-'z', 'A'-'Z').
 *      `digits` and `letters` are NUL-terminated, with lengths written to *out_len1 / *out_len2.
 *  -1  if any invalid character is found.
 *      Sets `digits` to "Error" (*out_len1 = 5) and `letters` to "" (*out_len2 = 0).
 */
int hw8_split_string(const char *input, size_t len,
                     char *digits, size_t *out_len1,
                     char *letters, size_t *out_len2);

/**
 * Non-blocking send of `len` bytes over `fd`, waiting via poll(POLLOUT).
 * Returns 0 on success, -1 on error.
 */
int hw8_nb_send_all(int fd, const void *buf, size_t len, int timeout_ms);

/**
 * Non-blocking recv of `len` bytes over `fd`, waiting via poll(POLLIN).
 * Returns:
 *   1  on success (all `len` bytes received)
 *   0  on clean EOF before any/all bytes
 *  -1  on error or timeout
 */
int hw8_nb_recv_all(int fd, void *buf, size_t len, int timeout_ms);

/**
 * Non-blocking readv() over `fd` until all `iovcnt` buffers are filled,
 * waiting via poll(POLLIN) whenever EAGAIN/EWOULDBLOCK occurs.
 * Note: modifies a local copy of `iov`, leaving caller's array intact.
 * Returns:
 *   1  on success
 *   0  on clean EOF
 *  -1  on error or timeout
 */
int hw8_nb_readv_all(int fd, const struct iovec *iov, int iovcnt, int timeout_ms);

#endif /* HW8_PROTOCOL_H */
