/**
 * account.c - user store backed by data/account.txt.
 *
 * Bài 2 serves every client from its own process, so the module must be
 * safe when several copies of it run at the same time.  The strategy is:
 *
 *   - The whole table is reloaded from account.txt on every mutating call,
 *     so a worker never acts on a stale view after another worker locked
 *     an account.
 *   - Mutations are serialised with an exclusive OS lock on a side-car
 *     file (data/account.lock).  Unlike a mutex in the process address
 *     space, this lock is released by the kernel if a worker dies, so the
 *     server can never deadlock.
 *
 * The failed-attempt counter is kept in the lock file (a short binary
 * record) instead of being written into account.txt, because the
 * assignment only defines the three columns "UserID Password Status".
 */
#include "account.h"
#include "common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <io.h>
typedef HANDLE lock_t;
#define BAD_LOCK       ((lock_t)INVALID_HANDLE_VALUE)
#define LOCK_FILE_PATH_A LOCK_FILE_PATH
#else
#include <sys/file.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
typedef int lock_t;
#define BAD_LOCK       (-1)
#endif

/* The in-memory mirror, refreshed from disk under the lock. */
static account_t g_users[ACCOUNT_MAX_USERS];
static int       g_user_count = 0;

/* ------------------------------------------------------------------ */
/* Inter-process lock                                                  */

static lock_t lock_acquire(void) {
#ifdef _WIN32
    HANDLE h = CreateFileA(LOCK_FILE_PATH_A, GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return BAD_LOCK;
    /* Use LockFile/UnlockFile (synchronous, not overlapped). */
    for (int tries = 0; tries < 200; ++tries) {   /* ~2 s worst case */
        if (LockFile(h, 0, 0xFFFF0000, 0, 0xFFFF)) {
            return h;
        }
        Sleep(10);
    }
    CloseHandle(h);
    return BAD_LOCK;
#else
    int fd = open(LOCK_FILE_PATH, O_RDWR | O_CREAT, 0644);
    if (fd < 0) return BAD_LOCK;
    for (int tries = 0; tries < 200; ++tries) {
        struct flock fl;
        fl.l_type   = F_WRLCK;
        fl.l_whence = SEEK_SET;
        fl.l_start  = 0;
        fl.l_len    = 0;
        fl.l_pid    = 0;
        if (fcntl(fd, F_SETLK, &fl) == 0) return fd;
        usleep(10000);
    }
    close(fd);
    return BAD_LOCK;
#endif
}

static void lock_release(lock_t lk) {
    if (lk == BAD_LOCK) return;
#ifdef _WIN32
    UnlockFile(lk, 0, 0xFFFF0000, 0, 0xFFFF);
    CloseHandle(lk);
#else
    struct flock fl;
    fl.l_type   = F_UNLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start  = 0;
    fl.l_len    = 0;
    fl.l_pid    = 0;
    fcntl(lk, F_SETLK, &fl);
    close(lk);
#endif
}

/* ------------------------------------------------------------------ */
/* Failed-attempt counter, stored in the side-car lock file            */

typedef struct {
    char user_id[ACCOUNT_ID_MAX_LEN];
    int  attempts;
} counter_t;

#define COUNTER_MAX 128
static counter_t g_counters[COUNTER_MAX];
static int       g_counter_count = 0;

static void counters_load(lock_t lk) {
    g_counter_count = 0;
#ifdef _WIN32
    DWORD size = GetFileSize(lk, NULL);
    if (size == INVALID_FILE_SIZE || size > sizeof(g_counters)) return;
    if (size == 0) return;
    DWORD got = 0;
    SetFilePointer(lk, 0, NULL, FILE_BEGIN);
    if (!ReadFile(lk, g_counters, size, &got, NULL)) return;
    g_counter_count = (int)(got / sizeof(counter_t));
#else
    (void)lk;
    FILE *fp = fopen(LOCK_FILE_PATH, "rb");
    if (fp == NULL) return;
    size_t got = fread(g_counters, 1, sizeof(g_counters), fp);
    fclose(fp);
    if (got == 0) return;
    g_counter_count = (int)(got / sizeof(counter_t));
#endif
    if (g_counter_count > COUNTER_MAX) g_counter_count = COUNTER_MAX;
}

static void counters_store(lock_t lk) {
#ifdef _WIN32
    SetFilePointer(lk, 0, NULL, FILE_BEGIN);
    SetEndOfFile(lk);
    DWORD put = 0;
    WriteFile(lk, g_counters, (DWORD)(g_counter_count * sizeof(counter_t)),
              &put, NULL);
    FlushFileBuffers(lk);
#else
    (void)lk;
    FILE *fp = fopen(LOCK_FILE_PATH, "wb");
    if (fp == NULL) return;
    size_t put = fwrite(g_counters, 1,
                        (size_t)g_counter_count * sizeof(counter_t), fp);
    fclose(fp);
    (void)put;
#endif
}

static int counter_get(const char *user_id) {
    for (int i = 0; i < g_counter_count; ++i) {
        if (strcmp(g_counters[i].user_id, user_id) == 0)
            return g_counters[i].attempts;
    }
    return 0;
}

static void counter_set(const char *user_id, int attempts) {
    for (int i = 0; i < g_counter_count; ++i) {
        if (strcmp(g_counters[i].user_id, user_id) == 0) {
            g_counters[i].attempts = attempts;
            return;
        }
    }
    if (g_counter_count >= COUNTER_MAX) return;   /* table full, ignore */
    strncpy(g_counters[g_counter_count].user_id, user_id,
            ACCOUNT_ID_MAX_LEN - 1);
    g_counters[g_counter_count].user_id[ACCOUNT_ID_MAX_LEN - 1] = '\0';
    g_counters[g_counter_count].attempts = attempts;
    g_counter_count++;
}

/* ------------------------------------------------------------------ */
/* account.txt                                                         */

static void rtrim(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' ||
                     s[n - 1] == ' '  || s[n - 1] == '\t')) {
        s[--n] = '\0';
    }
}

static int load_locked(const char *path) {
    g_user_count = 0;
    FILE *fp = fopen(path, "r");
    if (fp == NULL) return -1;

    char line[256];
    while (fgets(line, sizeof(line), fp) != NULL &&
           g_user_count < ACCOUNT_MAX_USERS) {
        rtrim(line);
        if (line[0] == '\0' || line[0] == '#') continue;

        char tmp[256];
        strncpy(tmp, line, sizeof(tmp) - 1);
        tmp[sizeof(tmp) - 1] = '\0';

        char *uid  = strtok(tmp, " \t");
        char *pwd  = (uid != NULL) ? strtok(NULL, " \t") : NULL;
        char *stat = (pwd != NULL) ? strtok(NULL, " \t") : NULL;
        if (uid == NULL || pwd == NULL || stat == NULL) {
            fprintf(stderr, "Warning: skipped malformed line: '%s'\n", line);
            continue;
        }

        account_t *a = &g_users[g_user_count];
        strncpy(a->user_id, uid, sizeof(a->user_id) - 1);
        a->user_id[sizeof(a->user_id) - 1] = '\0';
        strncpy(a->password, pwd, sizeof(a->password) - 1);
        a->password[sizeof(a->password) - 1] = '\0';
        a->status          = atoi(stat);
        a->failed_attempts = 0;
        g_user_count++;
    }
    fclose(fp);
    return g_user_count;
}

/* Rewrite account.txt with Status = 0 for one user. */
static int lock_row_on_disk(const char *user_id) {
    FILE *fp = fopen(ACCOUNT_FILE_PATH, "r");
    if (fp == NULL) return -1;

    char lines[ACCOUNT_MAX_USERS][256];
    int  count = 0;
    while (count < ACCOUNT_MAX_USERS &&
           fgets(lines[count], sizeof(lines[0]), fp) != NULL) {
        count++;
    }
    fclose(fp);

    int found = 0;
    for (int i = 0; i < count; ++i) {
        char tmp[256];
        strncpy(tmp, lines[i], sizeof(tmp) - 1);
        tmp[sizeof(tmp) - 1] = '\0';
        char uid[ACCOUNT_ID_MAX_LEN];
        char pwd[ACCOUNT_PASS_MAX_LEN];
        unsigned st = 0;
        if (sscanf(tmp, "%31s %31s %u", uid, pwd, &st) != 3) continue;
        if (strcmp(uid, user_id) != 0) continue;
        snprintf(lines[i], sizeof(lines[i]), "%s %s %d\n",
                 user_id, pwd, ACCOUNT_STATUS_LOCKED);
        found = 1;
        break;
    }
    if (!found) return -1;

    fp = fopen(ACCOUNT_FILE_PATH, "w");
    if (fp == NULL) return -1;
    for (int i = 0; i < count; ++i) fputs(lines[i], fp);
    fclose(fp);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Public API                                                          */

int account_load(const char *path) {
    if (path == NULL) path = ACCOUNT_FILE_PATH;
    lock_t lk = lock_acquire();
    int n = load_locked(path);
    if (lk != BAD_LOCK) {
        counters_load(lk);
        lock_release(lk);
    }
    return n;
}

account_t *account_find(const char *user_id) {
    if (user_id == NULL) return NULL;
    for (int i = 0; i < g_user_count; ++i) {
        if (strcmp(g_users[i].user_id, user_id) == 0) return &g_users[i];
    }
    return NULL;
}

acc_result_t account_authenticate(const char *user_id, const char *password,
                                  int *attempts_out) {
    if (attempts_out != NULL) *attempts_out = 0;
    if (user_id == NULL || password == NULL) return ACC_RES_NOUSER;

    lock_t lk = lock_acquire();

    /* Re-read so we never act on a view another worker has superseded. */
    load_locked(ACCOUNT_FILE_PATH);
    if (lk != BAD_LOCK) counters_load(lk);

    account_t *a = account_find(user_id);
    if (a == NULL) {
        if (lk != BAD_LOCK) lock_release(lk);
        return ACC_RES_NOUSER;
    }
    if (a->status == ACCOUNT_STATUS_LOCKED) {
        if (lk != BAD_LOCK) lock_release(lk);
        return ACC_RES_LOCKED;
    }

    if (strcmp(a->password, password) == 0) {
        counter_set(user_id, 0);                 /* a success resets the count */
        a->failed_attempts = 0;
        if (lk != BAD_LOCK) { counters_store(lk); lock_release(lk); }
        return ACC_RES_OK;
    }

    /* Wrong password: count the strike and lock on the third one. */
    int attempts = counter_get(user_id) + 1;
    counter_set(user_id, attempts);
    a->failed_attempts = attempts;
    if (attempts_out != NULL) *attempts_out = attempts;

    if (attempts >= MAX_LOGIN_ATTEMPTS) {
        a->status = ACCOUNT_STATUS_LOCKED;
        if (lock_row_on_disk(user_id) != 0) {
            fprintf(stderr,
                    "Warning: could not rewrite %s for '%s'\n",
                    ACCOUNT_FILE_PATH, user_id);
        }
    }
    if (lk != BAD_LOCK) { counters_store(lk); lock_release(lk); }

    return (attempts >= MAX_LOGIN_ATTEMPTS) ? ACC_RES_LOCKED : ACC_RES_BAD_PWD;
}

void account_logout(const char *user_id) {
    /* No session counter in this model; kept for future extensions. */
    (void)user_id;
}

void account_dump(void) {
    printf("%-20s %-20s %-8s %-8s\n",
           "UserID", "Password", "Status", "Fails");
    for (int i = 0; i < g_user_count; ++i) {
        printf("%-20s %-20s %-8d %-8d\n",
               g_users[i].user_id, g_users[i].password,
               g_users[i].status,   g_users[i].failed_attempts);
    }
}