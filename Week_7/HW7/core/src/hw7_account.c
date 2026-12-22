/**
 * account.c - user store backed by data/account.txt (HW7 - Bai 2).
 *
 * The Bài 2 server is a single process: it multiplexes every client
 * connection with select().  Therefore the account table, the
 * "3 wrong passwords" counter and the live session counters all live
 * in this module's memory, and account.txt is the persistent copy:
 *
 *   - it is loaded once at start-up (account_load),
 *   - it is rewritten whenever an account reaches the attempt limit
 *     and gets locked (account_set_status).
 *
 * The failed-attempt counter and the live session counters are runtime
 * state: they are not written back, because the assignment only defines
 * the three columns "UserID Password Status".
 */
#include "hw7_account.h"
#include "common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The in-memory mirror of account.txt. */
static account_t g_users[ACCOUNT_MAX_USERS];
static int       g_user_count = 0;
static char      g_loaded_path[512] = {0};

/* ------------------------------------------------------------------ */
static void rtrim(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' ||
                     s[n - 1] == ' '  || s[n - 1] == '\t')) {
        s[--n] = '\0';
    }
}

/* Parse one line "UserID Password Status" into the table. */
static int parse_line(char *line) {
    if (g_user_count >= ACCOUNT_MAX_USERS) return -1;

    char tmp[256];
    strncpy(tmp, line, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = '\0';

    char *uid  = strtok(tmp, " \t");
    char *pwd  = (uid != NULL) ? strtok(NULL, " \t") : NULL;
    char *stat = (pwd != NULL) ? strtok(NULL, " \t") : NULL;
    if (uid == NULL || pwd == NULL || stat == NULL) {
        fprintf(stderr, "[acct] Warning: skipped malformed line: '%s'\n", line);
        return -1;
    }

    account_t *a = &g_users[g_user_count];
    strncpy(a->user_id, uid, sizeof(a->user_id) - 1);
    a->user_id[sizeof(a->user_id) - 1] = '\0';
    strncpy(a->password, pwd, sizeof(a->password) - 1);
    a->password[sizeof(a->password) - 1] = '\0';
    a->status          = atoi(stat);
    a->failed_attempts = 0;
    a->sessions        = 0;
    g_user_count++;
    return 0;
}

int account_load(const char *path) {
    if (path == NULL) path = ACCOUNT_FILE_PATH;

    g_user_count = 0;
    FILE *fp = fopen(path, "r");
    if (fp == NULL) return -1;

    char line[256];
    while (fgets(line, sizeof(line), fp) != NULL) {
        rtrim(line);
        if (line[0] == '\0' || line[0] == '#') continue;
        parse_line(line);
    }
    fclose(fp);

    strncpy(g_loaded_path, path, sizeof(g_loaded_path) - 1);
    g_loaded_path[sizeof(g_loaded_path) - 1] = '\0';
    return g_user_count;
}

account_t *account_find(const char *user_id) {
    if (user_id == NULL) return NULL;
    for (int i = 0; i < g_user_count; ++i) {
        if (strcmp(g_users[i].user_id, user_id) == 0) return &g_users[i];
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Rewrite the whole file from the in-memory table.  The password is   */
/* kept as it was loaded, only the status column may change.           */
/* ------------------------------------------------------------------ */
static int save_table(const char *path) {
    FILE *fp = fopen(path, "w");
    if (fp == NULL) return -1;

    for (int i = 0; i < g_user_count; ++i) {
        fprintf(fp, "%s %s %d\n",
                g_users[i].user_id, g_users[i].password, g_users[i].status);
    }
    fclose(fp);
    return 0;
}

int account_set_status(const char *user_id, int status) {
    account_t *a = account_find(user_id);
    if (a == NULL) return -1;

    a->status = status;
    const char *path = (g_loaded_path[0] != '\0') ? g_loaded_path
                                                   : ACCOUNT_FILE_PATH;
    return save_table(path);
}

/* ------------------------------------------------------------------ */
acc_result_t account_authenticate(const char *user_id, const char *password,
                                  int *attempts_out) {
    if (attempts_out != NULL) *attempts_out = 0;
    if (user_id == NULL || password == NULL) return ACC_RES_NOUSER;

    account_t *a = account_find(user_id);
    if (a == NULL) return ACC_RES_NOUSER;

    if (a->status == ACCOUNT_STATUS_LOCKED) return ACC_RES_LOCKED;

    if (strcmp(a->password, password) == 0) {
        a->failed_attempts = 0;            /* a success resets the count */
        return ACC_RES_OK;
    }

    /* Wrong password: count the strike and lock on the third one. */
    a->failed_attempts++;
    if (attempts_out != NULL) *attempts_out = a->failed_attempts;

    if (a->failed_attempts >= MAX_LOGIN_ATTEMPTS) {
        a->status = ACCOUNT_STATUS_LOCKED;
        const char *path = (g_loaded_path[0] != '\0') ? g_loaded_path
                                                       : ACCOUNT_FILE_PATH;
        if (save_table(path) != 0) {
            fprintf(stderr, "[acct] Warning: cannot rewrite %s\n", path);
        }
        return ACC_RES_LOCKED;
    }
    return ACC_RES_BAD_PWD;
}

void account_session_open(const char *user_id) {
    account_t *a = account_find(user_id);
    if (a == NULL) return;
    a->sessions++;
}

void account_session_close(const char *user_id) {
    account_t *a = account_find(user_id);
    if (a == NULL) return;
    if (a->sessions > 0) a->sessions--;
}

void account_dump(void) {
    printf("%-20s %-20s %-8s %-8s %-8s\n",
           "UserID", "Password", "Status", "Fails", "Sessions");
    for (int i = 0; i < g_user_count; ++i) {
        printf("%-20s %-20s %-8d %-8d %-8d\n",
               g_users[i].user_id, g_users[i].password,
               g_users[i].status,   g_users[i].failed_attempts,
               g_users[i].sessions);
    }
}
