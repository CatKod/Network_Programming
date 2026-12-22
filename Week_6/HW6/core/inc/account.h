#ifndef HW6_ACCOUNT_H
#define HW6_ACCOUNT_H

/* Status code stored in account.txt (third column). */
#define ACCOUNT_STATUS_LOCKED   0
#define ACCOUNT_STATUS_ACTIVE   1

/* A wrong password is tolerated this many times, the next one locks it. */
#define MAX_LOGIN_ATTEMPTS      3

/* Soft caps used while building the in-memory dictionary. */
#define ACCOUNT_MAX_USERS       64
#define ACCOUNT_ID_MAX_LEN      32
#define ACCOUNT_PASS_MAX_LEN    32

/* Outcome of account_authenticate(). */
typedef enum {
    ACC_RES_OK,        /* password correct, account is now signed in */
    ACC_RES_BAD_PWD,   /* password wrong, the counter has been increased */
    ACC_RES_LOCKED,    /* the account is locked (already or just now)   */
    ACC_RES_NOUSER     /* the user id is not present in account.txt     */
} acc_result_t;

typedef struct {
    char user_id[ACCOUNT_ID_MAX_LEN];
    char password[ACCOUNT_PASS_MAX_LEN];
    int  status;             /* ACCOUNT_STATUS_ACTIVE / _LOCKED */
    int  failed_attempts;    /* runtime counter, kept in LOCK_FILE_PATH */
} account_t;

/**
 * Load every row of account.txt into the in-memory table.
 * @param path  Path to the account file, NULL for ACCOUNT_FILE_PATH.
 * @return      Number of users loaded, or -1 on I/O error.
 */
int  account_load(const char *path);

/**
 * Look up a row by user id.  The pointer stays valid for the lifetime of
 * the process; NULL when the id is unknown.
 */
account_t *account_find(const char *user_id);

/**
 * Verify a user id / password pair and maintain the "3 strikes" counter.
 *
 * Bài 2 serves every client from its own process, so the counter cannot
 * live in a plain global: this call takes an exclusive OS level lock on
 * LOCK_FILE_PATH, reloads account.txt so no update is lost, then updates
 * the counter and - when the limit is reached - rewrites the account row
 * with Status = 0.  The lock is released by the OS if the process dies.
 *
 * @param user_id       Account name.
 * @param password      Password to check.
 * @param attempts_out  Receives the attempt count (>= 1) on BAD_PWD.
 * @return              One of acc_result_t.
 */
acc_result_t account_authenticate(const char *user_id, const char *password,
                                  int *attempts_out);

/**
 * Release any session resource held by the user (no-op in this model).
 */
void account_logout(const char *user_id);

/**
 * For tests / demo: print the entire in-memory table on stdout.
 */
void account_dump(void);

#endif /* HW6_ACCOUNT_H */