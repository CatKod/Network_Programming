#ifndef HW7_COMMON_H
#define HW7_COMMON_H

/* Student identifier used in log filenames and personal markings. */
#define STUDENT_ID   "20235876"
#define STUDENT_NAME "HoangKimVinh"

/* Exit codes shared by every program in HW7. */
#define APP_OK              0
#define APP_USAGE_ERROR     1
#define APP_NETWORK_ERROR   2
#define APP_FILE_ERROR      3
#define APP_PROTOCOL_ERROR  4

/* Path used to log every client request (relative to the project root). */
#define LOG_FILE_PATH   "logs/hw7_" STUDENT_ID ".log"

/* Common directory where the server stores the uploaded files (B1). */
#define SERVER_STORAGE_DIR "server_storage"

/* Default port numbers (overridable via argv). */
#define HW7_DEFAULT_PORT   5900
#define HW7_B2_DEFAULT_PORT 5901

/* Account file used by Bai 2. */
#define ACCOUNT_FILE_PATH "data/account.txt"

#ifdef _WIN32
#include <direct.h>
#define mkdir_one(d)  _mkdir(d)
#else
#include <sys/stat.h>
#define mkdir_one(d)  mkdir((d), 0755)
#endif

#endif /* HW7_COMMON_H */
