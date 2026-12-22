#ifndef HW7_ACCOUNT_H
#define HW7_ACCOUNT_H

/* ============================================================
 *  HW7 - Bai 2 : user account store (data/account.txt)
 * ============================================================
 *
 *  File layout: one account per line
 *      UserID Password Status
 *  Status: 0 = locked, 1 = active
 *
 *  The Bài 2 server is a single process that multiplexes every client
 *  with select(), so the whole state (accounts, failed attempts,
 *  live sessions) lives in this in-memory table.  The file is the
 *  persistent copy: it is reloaded at start-up and rewritten whenever
 *  an account gets locked.
 * ============================================================ */

/* Status code stored in account.txt (third column). */
#define ACCOUNT_STATUS_LOCKED   0
#define ACCOUNT_STATUS_ACTIVE   1

/* A wrong password is tolerated this many times, the next one locks it. */
#define MAX_LOGIN_ATTEMPTS      3

/* Soft caps used while building the in-memory table. */
#define ACCOUNT_MAX_USERS       64
#define ACCOUNT_ID_MAX_LEN      32
#define ACCOUNT_PASS_MAX_LEN    32

/* Outcome of account_authenticate(). */
typedef enum {
    ACC_RES_OK,        /* password correct, the account is now signed in */
    ACC_RES_BAD_PWD,   /* password wrong, the counter has been increased */
    ACC_RES_LOCKED,    /* the account is locked (already or just now)   */
    ACC_RES_NOUSER     /* the user id is not present in account.txt     */
} acc_result_t;

typedef struct {
    char user_id[ACCOUNT_ID_MAX_LEN];
    char password[ACCOUNT_PASS_MAX_LEN];
    int  status;             /* ACCOUNT_STATUS_ACTIVE / _LOCKED */
    int  failed_attempts;    /* consecutive wrong passwords      */
    int  sessions;           /* live connections signed in now   */
} account_t;

/**
 * Load every row of account.txt into the in-memory table.
 * @param path  Path to the account file, NULL for ACCOUNT_FILE_PATH.
 * @return      Number of users loaded, or -1 on I/O error.
 */
int  account_load(const char *path);

/**
 * Look up a row by user id.  The pointer stays valid for the lifetime
 * of the process; NULL when the id is unknown.
 */
account_t *account_find(const char *user_id);

/**
 * Verify a user id / password pair and maintain the "3 strikes" counter.
 *
 * @param user_id       Account name.
 * @param password      Password to check.
 * @param attempts_out  Receives the attempt count (>= 1) on BAD_PWD.
 * @return              One of acc_result_t.
 */
acc_result_t account_authenticate(const char *user_id, const char *password,
                                  int *attempts_out);

/**
 * Register a live session for an account (one per client window).
 */
void account_session_open(const char *user_id);

/**
 * Release a live session of an account.
 */
void account_session_close(const char *user_id);

/**
 * Rewrite account.txt so the given row keeps its user id and password
 * but gets the new status.  0 = ok, -1 on error.
 */
int  account_set_status(const char *user_id, int status);

/**
 * For tests / demo: print the entire in-memory table on stdout.
 */
void account_dump(void);

#endif /* HW7_ACCOUNT_H */
