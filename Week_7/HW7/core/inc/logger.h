#ifndef HW7_LOGGER_H
#define HW7_LOGGER_H

/* Log levels */
#define LOG_LEVEL_INFO  0
#define LOG_LEVEL_WARN  1
#define LOG_LEVEL_ERR   2

/** Open the log file (relative to the project root).  0 = ok. */
int logger_init(const char *path);

/** Write a log entry: "<timestamp> [<LEVEL>] <action>: <result>". */
void logger_log(int level, const char *action, const char *user, const char *result);

/** printf style helpers. */
void logger_info(const char *fmt, ...);
void logger_warn(const char *fmt, ...);
void logger_error(const char *fmt, ...);

/** Flush and close the log file. */
void logger_close(void);

#endif /* HW7_LOGGER_H */
