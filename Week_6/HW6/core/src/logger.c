/**
 * logger.c - Simple file logger with timestamps.
 */
#include "logger.h"
#include "common.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
typedef CRITICAL_SECTION mutex_t;
#define mutex_init(m)    InitializeCriticalSection(m)
#define mutex_lock(m)    EnterCriticalSection(m)
#define mutex_unlock(m)  LeaveCriticalSection(m)
#define mutex_destroy(m) DeleteCriticalSection(m)
#else
#include <pthread.h>
typedef pthread_mutex_t mutex_t;
#define mutex_init(m)    pthread_mutex_init(m, NULL)
#define mutex_lock(m)    pthread_mutex_lock(m)
#define mutex_unlock(m)  pthread_mutex_unlock(m)
#define mutex_destroy(m) pthread_mutex_destroy(m)
#endif

static FILE *g_logfile = NULL;
static mutex_t g_lock;
static int g_initialized = 0;

int logger_init(const char *path) {
    if (g_initialized) {
        return 0;
    }

    g_logfile = fopen(path, "a");
    if (g_logfile == NULL) {
        return -1;
    }

    mutex_init(&g_lock);
    g_initialized = 1;

    /* Write header */
    time_t now = time(NULL);
    char ts[64];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", localtime(&now));
    fprintf(g_logfile, "\n=== Logger started at %s ===\n", ts);
    fflush(g_logfile);

    return 0;
}

void logger_close(void) {
    if (!g_initialized) return;

    mutex_lock(&g_lock);
    if (g_logfile != NULL) {
        time_t now = time(NULL);
        char ts[64];
        strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", localtime(&now));
        fprintf(g_logfile, "=== Logger closed at %s ===\n", ts);
        fclose(g_logfile);
        g_logfile = NULL;
    }
    mutex_unlock(&g_lock);
    mutex_destroy(&g_lock);
    g_initialized = 0;
}

static void log_write(int level, const char *level_str, const char *action,
                      const char *user, const char *result) {
    (void)level; /* currently unused, kept for future expansion */
    if (!g_initialized) {
        /* Fallback to stderr if not initialized */
        time_t now = time(NULL);
        char ts[64];
        strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", localtime(&now));
        if (user != NULL) {
            fprintf(stderr, "[%s] [%s] %s %s: %s\n", ts, level_str, action, user, result);
        } else {
            fprintf(stderr, "[%s] [%s] %s: %s\n", ts, level_str, action, result);
        }
        return;
    }

    mutex_lock(&g_lock);
    if (g_logfile != NULL) {
        time_t now = time(NULL);
        char ts[64];
        strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", localtime(&now));
        if (user != NULL) {
            fprintf(g_logfile, "[%s] [%s] %s %s: %s\n", ts, level_str, action, user, result);
        } else {
            fprintf(g_logfile, "[%s] [%s] %s: %s\n", ts, level_str, action, result);
        }
        fflush(g_logfile);
    }
    mutex_unlock(&g_lock);
}

void logger_log(int level, const char *action, const char *user, const char *result) {
    const char *level_str;
    switch (level) {
        case LOG_LEVEL_WARN:  level_str = "WARN"; break;
        case LOG_LEVEL_ERR:   level_str = "ERR";  break;
        default:              level_str = "INFO"; break;
    }
    log_write(level, level_str, action, user, result);
}

void logger_info(const char *fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    log_write(LOG_LEVEL_INFO, "INFO", "", NULL, buf);
}

void logger_warn(const char *fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    log_write(LOG_LEVEL_WARN, "WARN", "", NULL, buf);
}

void logger_error(const char *fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    log_write(LOG_LEVEL_ERR, "ERR", "", NULL, buf);
}
