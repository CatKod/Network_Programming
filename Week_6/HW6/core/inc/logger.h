#ifndef HW6_LOGGER_H
#define HW6_LOGGER_H

#include <time.h>

/* Log result types */
#define LOG_RESULT_OK  "OK"
#define LOG_RESULT_ERR "ERR"

/* Log levels */
#define LOG_LEVEL_INFO  0
#define LOG_LEVEL_WARN 1
#define LOG_LEVEL_ERR  2

/**
 * Initialize the logger with a file path.
 * @param path Path to the log file (relative to project root).
 * @return 0 on success, -1 on error.
 */
int logger_init(const char *path);

/**
 * Write a log entry with timestamp.
 * @param level   Log level
 * @param action  Action/event name
 * @param user    User identifier (can be NULL)
 * @param result  Result string (OK/ERR)
 */
void logger_log(int level, const char *action, const char *user, const char *result);

/**
 * Write a simple info log entry.
 */
void logger_info(const char *fmt, ...);

/**
 * Write a warning log entry.
 */
void logger_warn(const char *fmt, ...);

/**
 * Write an error log entry.
 */
void logger_error(const char *fmt, ...);

/**
 * Close the logger and flush buffers.
 */
void logger_close(void);

#endif /* HW6_LOGGER_H */
