#ifndef HW6_COMMON_H
#define HW6_COMMON_H

/* Student identifier used in log filenames and personal markings. */
#define STUDENT_ID   "20235876"
#define STUDENT_NAME "HoangKimVinh"

/* Exit codes shared by every program in HW6. */
#define APP_OK              0
#define APP_USAGE_ERROR     1
#define APP_NETWORK_ERROR   2
#define APP_FILE_ERROR      3
#define APP_PROTOCOL_ERROR  4

/* Path used to log every client request (relative to the project root). */
#define LOG_FILE_PATH   "logs/hw6_" STUDENT_ID ".log"

/* Path used by the file encryption server to keep temporary files. */
#define SERVER_STORAGE_DIR "server_storage"

/* Path used by the login server to read the user database. */
#define ACCOUNT_FILE_PATH "data/account.txt"

/* Side-car file that serialises the account updates across processes. */
#define LOCK_FILE_PATH "data/account.lock"

/* Default port numbers (overridable via argv). */
#define HW6_B1_DEFAULT_PORT 5700  /* TCP file encryption server */
#define HW6_B2_DEFAULT_PORT 5800  /* TCP login server */

#endif /* HW6_COMMON_H */
