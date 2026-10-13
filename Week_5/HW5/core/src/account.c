/**
 * account.c - In-memory user store backed by account.txt.
 *
 * The HW5 spec requires the server to:
 *   - Allow several sessions for the same account.
 *   - Refuse a second login from the same client window.
 *   - Lock an account after 3 wrong attempts.
 *
 * Strategy:
 *   - Load every row of account.txt into RAM at startup.
 *   - Keep a global mutex so concurrent TCP threads can read/write
 *     safely.
 *   - "Lock now" rewrites the file (best-effort: still keeps the
 *     in-RAM state if the disk call fails).
 */
#include "account.h"
#include "common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

/* Module-private state ------------------------------------------------ */
static account_t g_users[ACCOUNT_MAX_USERS];
static int       g_user_count = 0;
static pthread_mutex_t g_lock  = PTHREAD_MUTEX_INITIALIZER;

/* Helpers ------------------------------------------------------------- */

/* Trim trailing whitespace including CR for CRLF line endings. */
static void rtrim(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' ||
                     s[n - 1] == ' '  || s[n - 1] == '\t')) {
        s[--n] = '\0';
    }
}

static int persist_locked(const char *user_id) {
    /* Read the file fully so we can rewrite it with one updated row. */
    FILE *fp = fopen(ACCOUNT_FILE_PATH, "r");
    if (fp == NULL) {
        return -1;
    }
    char **lines = NULL;
    size_t cap = 0, len = 0;
    char buf[256];
    int  found = 0;
    while (fgets(buf, sizeof(buf), fp) != NULL) {
        if (len + 1 > cap) {
            cap = (cap == 0) ? 16 : cap * 2;
            char **tmp = (char **)realloc(lines, cap * sizeof(char *));
            if (tmp == NULL) {
                fclose(fp);
                for (size_t k = 0; k < len; ++k) free(lines[k]);
                free(lines);
                return -1;
            }
            lines = tmp;
        }
        lines[len] = strdup(buf);
        if (lines[len] == NULL) {
            fclose(fp);
            for (size_t k = 0; k < len; ++k) free(lines[k]);
            free(lines);
            return -1;
        }
        len++;
    }
    fclose(fp);

    /* Patch the matching line. */
    for (size_t i = 0; i < len; ++i) {
        char tmp[256];
        strncpy(tmp, lines[i], sizeof(tmp) - 1);
        tmp[sizeof(tmp) - 1] = '\0';
        char *save = NULL;
        char *uid  = strtok_r(tmp, " \t", &save);
        if (uid != NULL && strcmp(uid, user_id) == 0) {
            free(lines[i]);
            snprintf(buf, sizeof(buf), "%s %s %d\n",
                     user_id,
                     account_find(user_id)->password,
                     ACCOUNT_STATUS_LOCKED);
            lines[i] = strdup(buf);
            found = 1;
            break;
        }
    }

    if (!found) {
        for (size_t k = 0; k < len; ++k) free(lines[k]);
        free(lines);
        return -1;
    }

    fp = fopen(ACCOUNT_FILE_PATH, "w");
    if (fp == NULL) {
        for (size_t k = 0; k < len; ++k) free(lines[k]);
        free(lines);
        return -1;
    }
    for (size_t i = 0; i < len; ++i) {
        fputs(lines[i], fp);
        free(lines[i]);
    }
    free(lines);
    fclose(fp);
    return 0;
}

/* Public API ---------------------------------------------------------- */

int account_load(const char *path) {
    if (path == NULL) path = ACCOUNT_FILE_PATH;

    FILE *fp = fopen(path, "r");
    if (fp == NULL) {
        fprintf(stderr, "Error: cannot open account file '%s'\n", path);
        return -1;
    }

    pthread_mutex_lock(&g_lock);
    g_user_count = 0;

    char line[256];
    while (fgets(line, sizeof(line), fp) != NULL && g_user_count < ACCOUNT_MAX_USERS) {
        rtrim(line);
        if (line[0] == '\0' || line[0] == '#') continue;

        char tmp[256];
        strncpy(tmp, line, sizeof(tmp) - 1);
        tmp[sizeof(tmp) - 1] = '\0';

        char *save = NULL;
        char *uid  = strtok_r(tmp, " \t", &save);
        char *pwd  = (uid != NULL) ? strtok_r(NULL, " \t", &save) : NULL;
        char *stat = (pwd != NULL) ? strtok_r(NULL, " \t", &save) : NULL;
        if (uid == NULL || pwd == NULL || stat == NULL) {
            fprintf(stderr, "Warning: skipped malformed line: '%s'\n", line);
            continue;
        }

        account_t *a = &g_users[g_user_count];
        strncpy(a->user_id, uid,  sizeof(a->user_id)  - 1);
        a->user_id[sizeof(a->user_id) - 1] = '\0';
        strncpy(a->password, pwd, sizeof(a->password) - 1);
        a->password[sizeof(a->password) - 1] = '\0';
        a->status          = atoi(stat);
        a->failed_attempts = 0;
        g_user_count++;
    }
    fclose(fp);
    pthread_mutex_unlock(&g_lock);

    return g_user_count;
}

account_t *account_find(const char *user_id) {
    if (user_id == NULL) return NULL;
    for (int i = 0; i < g_user_count; ++i) {
        if (strcmp(g_users[i].user_id, user_id) == 0) {
            return &g_users[i];
        }
    }
    return NULL;
}

int account_login(const char *user_id, const char *password) {
    int rc = -1;
    pthread_mutex_lock(&g_lock);
    account_t *a = account_find(user_id);
    if (a != NULL && a->status == ACCOUNT_STATUS_ACTIVE &&
        strcmp(a->password, password) == 0) {
        a->failed_attempts = 0;   /* success resets the counter */
        rc = 0;
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

void account_logout(const char *user_id) {
    /* No session counter in this simple model; the function is kept so
       future changes (e.g. "max 5 concurrent sessions") stay local. */
    (void)user_id;
}

int account_register_failure(const char *user_id) {
    int attempts = -1;
    pthread_mutex_lock(&g_lock);
    account_t *a = account_find(user_id);
    if (a != NULL) {
        a->failed_attempts++;
        attempts = a->failed_attempts;
        if (attempts >= MAX_LOGIN_ATTEMPTS && a->status == ACCOUNT_STATUS_ACTIVE) {
            a->status = ACCOUNT_STATUS_LOCKED;
            /* Flush on disk so the spec requirement is satisfied even
               if the process is killed right after. */
            if (persist_locked(user_id) != 0) {
                fprintf(stderr,
                        "Warning: could not rewrite account.txt for '%s'\n",
                        user_id);
            }
        }
    }
    pthread_mutex_unlock(&g_lock);
    return attempts;
}

void account_dump(void) {
    pthread_mutex_lock(&g_lock);
    printf("%-20s %-20s %-8s %-8s\n",
           "UserID", "Password", "Status", "Fails");
    for (int i = 0; i < g_user_count; ++i) {
        printf("%-20s %-20s %-8d %-8d\n",
               g_users[i].user_id, g_users[i].password,
               g_users[i].status,   g_users[i].failed_attempts);
    }
    pthread_mutex_unlock(&g_lock);
}
