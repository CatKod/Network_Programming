#ifndef HW7_PROTOCOL_H
#define HW7_PROTOCOL_H

/* ============================================================
 *  HW7 - Bai 1 : TCP file encryption/decryption protocol
 * ============================================================
 *
 *  Wire format (binary):
 *  +--------+--------+--------+---------------------------+
 *  | Opcode |     Length      |         Payload         |
 *  +--------+--------+--------+---------------------------+
 *    1 byte    2 bytes (BE)    Variable
 *
 *  Opcode values:
 *    0  - Encryption request (payload = key as ASCII string)
 *    1  - Decryption request (payload = key as ASCII string)
 *    2  - File data transfer
 *         - If Length > 0: payload contains a chunk of file data
 *         - If Length == 0: end of file transfer
 *    3  - Error (payload contains the error message)
 *
 *  Protocol flow:
 *    B1: Client sends opcode + key (encrypt/decrypt request)
 *    B2: Client sends the file data in chunks (opcode=2, Length>0)
 *        Client sends the final packet (opcode=2, Length=0) when done
 *    B3: Server receives the data, stores it in a temp file and ciphers it
 *        If an error occurs the server sends opcode=3
 *    B4: Server sends the result file data back to the client
 *        (opcode=2 chunks) and closes the transfer with opcode=2 / Length=0
 *    B5: Server deletes the temp file and the result file
 * ============================================================ */

#include <stdint.h>
#include <stddef.h>

/* The socket handle is passed around as an integer sized value so the
   helpers work on both POSIX (int) and Windows (SOCKET). */
typedef intptr_t hw7_socket_t;

/* Opcode definitions */
#define OP_ENCRYPT    0
#define OP_DECRYPT    1
#define OP_FILE_DATA  2
#define OP_ERROR      3

/* Buffer sizes */
#define HW7_CHUNK_SIZE    1024
#define HW7_MAX_PAYLOAD   65535   /* the Length field is 2 bytes wide */
#define HW7_KEY_MAX_LEN   32

/* Message header: 1 byte opcode + 2 bytes length (big-endian) */
#define HW7_HEADER_LEN  3

/* Encrypt/decrypt a single character with the Caesar cipher */
static inline char caesar_transform(char c, int key, int decrypt) {
    if (c >= 'a' && c <= 'z') {
        int shift = decrypt ? 26 - (key % 26) : key % 26;
        return (char)('a' + ((c - 'a' + shift) % 26));
    }
    if (c >= 'A' && c <= 'Z') {
        int shift = decrypt ? 26 - (key % 26) : key % 26;
        return (char)('A' + ((c - 'A' + shift) % 26));
    }
    return c;  /* non alphabetic characters pass through unchanged */
}

/* Transform a buffer in place */
void caesar_transform_buffer(uint8_t *data, size_t len, int key, int decrypt);

/* Parse a 3 byte header.  Returns 0 on success, -1 on bad arguments. */
int hw7_parse_header(const uint8_t *header, uint8_t *opcode, uint16_t *length);

/* Build a 3 byte header.  Returns 0 on success, -1 on bad arguments. */
int hw7_build_header(uint8_t *header, uint8_t opcode, uint16_t length);

/* Parse the key carried by an OP_ENCRYPT / OP_DECRYPT payload. */
int hw7_parse_key(const void *payload, uint16_t length, int *key_out);

/* Wait until the socket is ready.  Returns the revents mask (>0) or -1. */
int hw7_poll_wait(hw7_socket_t fd, short events, int timeout_ms);

/* Send the whole buffer, using poll() to wait for writability. */
int hw7_send_all(hw7_socket_t fd, const void *buf, size_t len);

/* Receive exactly len bytes, using poll() to wait for readability. */
int hw7_recv_exact(hw7_socket_t fd, void *buf, size_t len, int timeout_ms);

/* Send one protocol message (header + payload). */
int hw7_send_message(hw7_socket_t fd, uint8_t opcode, const void *payload,
                     uint16_t length);

/* Receive one protocol message.  The payload buffer must hold at least
   "max_payload" bytes.  Returns 0 on success, -1 on error, 1 on EOF. */
int hw7_recv_message(hw7_socket_t fd, uint8_t *opcode, void *payload,
                     uint16_t *length, uint16_t max_payload, int timeout_ms);

#endif /* HW7_PROTOCOL_H */
