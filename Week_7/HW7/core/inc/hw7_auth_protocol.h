#ifndef HW7_AUTH_PROTOCOL_H
#define HW7_AUTH_PROTOCOL_H

/* ============================================================
 *  HW7 - Bai 2 : login / logout line protocol
 * ============================================================
 *
 *  The protocol is line oriented: every message ends with '\n'.
 *  The client sends a request, the server answers with exactly one
 *  line in reply.
 *
 *  Requests (client -> server):
 *      LOGIN <userid> <password>
 *      LOGOUT
 *      QUIT
 *
 *  Replies (server -> client):
 *      OK welcome <userid>      successful login
 *      BYE <userid>             successful logout
 *      LOCKED <userid>          the account is locked
 *      ERR <code> <message>     any error
 *
 *  Error codes:
 *      10  not signed in
 *      11  already signed in on this window
 *      12  unknown account
 *      13  wrong password (message carries attempt x/3)
 *      15  malformed request
 * ============================================================ */

#include <stdint.h>
#include <stddef.h>

/* The socket handle is passed around as an integer sized value so the
   helpers work on both POSIX (int) and Windows (SOCKET). */
typedef intptr_t hw7_socket_t;

/* Reply codes shared by the server and the client. */
#define AUTH_OK        0
#define AUTH_ERR       1
#define AUTH_LOCKED    2
#define AUTH_BYE       3

/* Error codes carried by an "ERR <code> <message>" reply. */
#define AUTH_E_NOT_SIGNED_IN  10
#define AUTH_E_ALREADY_IN     11
#define AUTH_E_NO_ACCOUNT     12
#define AUTH_E_BAD_PASSWORD   13
#define AUTH_E_BAD_REQUEST    15

/* Longest line exchanged (request or reply). */
#define AUTH_LINE_MAX   256

/* Send one '\n' terminated line.  0 = ok, -1 = error. */
int auth_send_line(hw7_socket_t fd, const char *line);

/* Receive one '\n' terminated line into buf.
   Returns the number of characters stored (without the '\n'),
   0 on EOF, -1 on error. */
int auth_recv_line(hw7_socket_t fd, char *buf, int buf_size);

/* Split a received line into its whitespace separated tokens.
   Returns the number of tokens found (at most max_tokens). */
int auth_split(char *line, char **tokens, int max_tokens);

#endif /* HW7_AUTH_PROTOCOL_H */
