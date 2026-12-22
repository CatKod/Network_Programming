/**
 * logger.c - Simple thread-safe file logger with timestamps (HW8).
 */
#include "logger.h"
#include "common.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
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

static FILE    *g_logfile = NULL;
static mutex_t  g_lock;
static int      g_initialized = 0;

static const char *level_str(int level) {
    switch (level) {
        case LOG_LEVEL_INFO: return "INFO";
        case LOG_LEVEL_WARN: return "WARN";
        case LOG_LEVEL_ERR:  return "ERR";
        default:             return "LOG";
    }
}

int logger_init(const char *path) {
    if (g_initialized) return 0;

    g_logfile = fopen(path, "a");
    if (g_logfile == NULL) return -1;

    mutex_init(&g_lock);
    g_initialized = 1;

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
        fprintf(g_logfile, "=== Logger stopped at %s ===\n", ts);
        fclose(g_logfile);
        g_logfile = NULL;
    }
    mutex_unlock(&g_lock);
    mutex_destroy(&g_lock);
    g_initialized = 0;
}

void logger_log(int level, const char *action, const char *user, const char *result) {
    if (!g_initialized || g_logfile == NULL) return;

    mutex_lock(&g_lock);
    time_t now = time(NULL);
    char ts[64];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", localtime(&now));
    fprintf(g_logfile, "%s [%s] %s (%s): %s\n",
            ts,
            level_str(level),
            action ? action : "-",
            user ? user : "-",
            result ? result : "-");
    fflush(g_logfile);
    mutex_unlock(&g_lock);
}

static void logger_vprintf(int level, const char *fmt, va_list ap) {
    if (!g_initialized || g_logfile == NULL) return;

    mutex_lock(&g_lock);
    time_t now = time(NULL);
    char ts[64];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", localtime(&now));
    fprintf(g_logfile, "%s [%s] ", ts, level_str(level));
    vfprintf(g_logfile, fmt, ap);
    fprintf(g_logfile, "\n");
    fflush(g_logfile);
    mutex_unlock(&g_lock);
}

void logger_info(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    logger_vprintf(LOG_LEVEL_INFO, fmt, ap);
    va_end(ap);
}

void logger_warn(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    logger_vprintf(LOG_LEVEL_WARN, fmt, ap);
    va_end(ap);
}

void logger_error(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    logger_vprintf(LOG_LEVEL_ERR, fmt, ap);
    va_end(ap);
}
