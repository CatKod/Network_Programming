#ifndef HW8_COMMON_H
#define HW8_COMMON_H

/* Student identifier used in log filenames and personal markings. */
#define STUDENT_ID   "20235876"
#define STUDENT_NAME "HoangKimVinh"

/* Exit codes shared by every program in HW8. */
#define APP_OK              0
#define APP_USAGE_ERROR     1
#define APP_NETWORK_ERROR   2
#define APP_PROTOCOL_ERROR  3

/* Path used to log every client request (relative to the project root). */
#define LOG_FILE_PATH   "logs/hw8_" STUDENT_ID ".log"

/* Default port number (overridable via argv). */
#define HW8_DEFAULT_PORT 5500

#ifdef _WIN32
#include <direct.h>
#define mkdir_one(d)  _mkdir(d)
#else
#include <sys/stat.h>
#define mkdir_one(d)  mkdir((d), 0755)
#endif

#endif /* HW8_COMMON_H */
