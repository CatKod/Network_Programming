#ifndef HW5_LOGGER_H
#define HW5_LOGGER_H

/* Log-result codes used by the helper. */
#define LOG_RESULT_OK  0
#define LOG_RESULT_ERR (-1)

/**
 * Append a single activity record to the project log file.
 *
 * Format (one line per call, terminated with '\n'):
 *   [dd/mm/yyyy hh:mm:ss] $ <tag> $ <user_value> $ <+OK|-ERR>
 *
 * @param tag         Short label such as "B1_LOGIN" or "B2_UPLOAD".
 * @param user_value  Free-form text identifying the request
 *                    (userID, filename, ...). Must not contain '$'.
 * @param result      LOG_RESULT_OK or LOG_RESULT_ERR.
 * @return            0 on success, -1 on I/O failure.
 */
int write_log(const char *tag, const char *user_value, int result);

#endif /* HW5_LOGGER_H */
