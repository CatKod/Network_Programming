#ifndef HW5_ACCOUNT_H
#define HW5_ACCOUNT_H

#include <pthread.h>

/* Status code stored in account.txt. */
#define ACCOUNT_STATUS_LOCKED   0
#define ACCOUNT_STATUS_ACTIVE   1

/* Max number of failed attempts before a row is locked. */
#define MAX_LOGIN_ATTEMPTS      3

/* Soft caps used while building the in-memory dictionary. */
#define ACCOUNT_MAX_USERS       64
#define ACCOUNT_ID_MAX_LEN      32
#define ACCOUNT_PASS_MAX_LEN    32

typedef struct {
    char user_id[ACCOUNT_ID_MAX_LEN];
    char password[ACCOUNT_PASS_MAX_LEN];
    int  status;             /* ACCOUNT_STATUS_ACTIVE / _LOCKED  */
    int  failed_attempts;    /* runtime counter, not on disk yet */
} account_t;

/**
 * Load every row of account.txt into a freshly allocated in-memory table.
 * On success the table is stored inside the module and a pointer to it is
 * returned (the caller must use the other helpers to access it).
 *
 * @param path  Path to the account file.
 * @return      Number of users loaded, or -1 on I/O error.
 */
int  account_load(const char *path);

/**
 * Look up a row by user id. The returned pointer is owned by the module
 * and stays valid for the lifetime of the process; NULL when the id is
 * unknown.
 */
account_t *account_find(const char *user_id);

/**
 * Register a successful login so we can count concurrent sessions
 * and refuse a second login on the same client. This call is
 * thread-safe.
 */
int  account_login(const char *user_id, const char *password);

/**
 * Decrement the concurrent-session counter for a given user. No-op if
 * the user is unknown.
 */
void account_logout(const char *user_id);

/**
 * Register a wrong password and (if needed) lock the account on disk.
 * Returns the new value of failed_attempts (>= 1) or -1 if the user
 * is unknown.
 */
int  account_register_failure(const char *user_id);

/**
 * For tests / demo: print the entire in-memory table on stdout.
 */
void account_dump(void);

#endif /* HW5_ACCOUNT_H */
