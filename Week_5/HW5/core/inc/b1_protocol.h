#ifndef HW5_B1_PROTOCOL_H
#define HW5_B1_PROTOCOL_H

/* ============================================================
 *  HW5 - Bai 1 : TCP login / logout protocol
 * ============================================================
 *
 *  Wire format
 *  -----------
 *  Every packet is one line terminated by '\n' (0x0A). Lines longer
 *  than B1_LINE_MAX are rejected to keep the parser simple.
 *
 *  Client -> Server :
 *      "LOGIN <user_id> <password>\n"
 *      "LOGOUT\n"
 *
 *  Server -> Client :
 *      "OK welcome <user_id>\n"
 *      "ERR <code> <message>\n"
 *      "LOCKED <user_id>\n"
 *      "BYE <user_id>\n"
 *
 *  Error codes :
 *      10  "not signed in"            (LOGOUT without prior LOGIN)
 *      11  "already signed in"        (LOGIN twice on the same conn)
 *      12  "account not found"
 *      13  "wrong password"
 *      14  "account is locked"
 *      15  "bad request format"
 *
 *  Rule enforced by the server:
 *      - One account per TCP connection.
 *      - One TCP connection can only attempt LOGIN once.
 *        Any second LOGIN on the same connection returns ERR 11.
 *      - Multiple connections are allowed to log in with the same
 *        account simultaneously.
 *      - After 3 wrong passwords the account is locked and the
 *        modification is flushed to account.txt.
 * ============================================================ */

#define B1_LINE_MAX 256

/* Read one '\n'-terminated line from a TCP socket.
 * Returns the number of bytes in the line (excluding the '\n') on
 * success, 0 on EOF, -1 on error. The buffer is always NUL terminated
 * when the return value is >= 0. */
int  b1_read_line(int sock, char *buf, int buf_size);

/* Write one '\n'-terminated line atomically (best-effort). */
int  b1_write_line(int sock, const char *buf);

#endif /* HW5_B1_PROTOCOL_H */
