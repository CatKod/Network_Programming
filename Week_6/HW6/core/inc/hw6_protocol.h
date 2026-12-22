#ifndef HW6_PROTOCOL_H
#define HW6_PROTOCOL_H

/* ============================================================
 *  HW6 - Bai 1 : TCP file encryption/decryption protocol
 * ============================================================
 *
 *  Wire format (binary):
 *  +--------+--------+--------+---------------------------+
 *  | Opcode |     Length      |         Payload         |
 *  +--------+--------+--------+---------------------------+
 *    1 byte    2 bytes (BE)    Variable
 *
 *  Opcode values:
 *    0  - Encryption request (payload = key as string)
 *    1  - Decryption request (payload = key as string)
 *    2  - File data transfer
 *         - If Length > 0: payload contains file data chunk
 *         - If Length == 0: end of file transfer
 *    3  - Error (payload contains error message)
 *
 *  Protocol flow:
 *    B1: Client sends opcode + key (encrypt/decrypt request)
 *    B2: Client sends file data in chunks (opcode=2, Length>0)
 *        Client sends final packet (opcode=2, Length=0) when done
 *    B3: Server receives data, encrypts/decrypts, stores in temp file
 *        If error, server sends opcode=3
 *    B4: Server sends result file data to client (opcode=2 chunks)
 *        Server sends final packet (opcode=2, Length=0) when done
 *    B5: Server deletes temporary files
 * ============================================================ */

#include <stdint.h>

/* Opcode definitions */
#define OP_ENCRYPT    0
#define OP_DECRYPT    1
#define OP_FILE_DATA  2
#define OP_ERROR      3

/* Buffer sizes */
#define HW6_CHUNK_SIZE    1024
#define HW6_MAX_PAYLOAD   65535   /* the Length field is 2 bytes */
#define HW6_KEY_MAX_LEN   32
#define HW6_MAX_NAME     256

/* Caesar cipher shift for encryption/decryption */
#define CAESAR_SHIFT(key) ((key) % 26)

/* Message header: 1 byte opcode + 2 bytes length (big-endian) */
#define HW6_HEADER_LEN  3

/* Encrypt/decrypt a single character using Caesar cipher */
static inline char caesar_transform(char c, int key, int decrypt) {
    if (c >= 'a' && c <= 'z') {
        int shift = decrypt ? 26 - (key % 26) : key % 26;
        return (char)('a' + ((c - 'a' + shift) % 26));
    }
    if (c >= 'A' && c <= 'Z') {
        int shift = decrypt ? 26 - (key % 26) : key % 26;
        return (char)('A' + ((c - 'A' + shift) % 26));
    }
    return c;  /* Non-alphabetic characters pass through unchanged */
}

/* Transform a buffer in-place */
void caesar_transform_buffer(uint8_t *data, size_t len, int key, int decrypt);

/* Send a protocol message */
int send_protocol_message(int sock, uint8_t opcode, const void *payload, uint16_t length);

/* Receive a protocol message header */
int recv_protocol_header(int sock, uint8_t *opcode, uint16_t *length);

/* Receive payload data */
int recv_payload(int sock, void *buf, uint16_t len);

/* Read and parse key from payload (string) */
int parse_key_from_payload(const void *payload, uint16_t length, int *key_out);

#endif /* HW6_PROTOCOL_H */
