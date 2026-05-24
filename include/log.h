#ifndef OTSL_LOG_H
#define OTSL_LOG_H

#include <stddef.h>

enum otsl_log_level {
    OTSL_LOG_DEBUG  = 0,
    OTSL_LOG_INFO   = 1,
    OTSL_LOG_WARN   = 2,
    OTSL_LOG_ERROR  = 3,
};

void log_set_level(int level);
int  log_get_level(void);
void log_write(int level, const char *module, const char *func,
               const char *fmt, ...);

#define MODULE_NAME_DEFAULT "CORE"

#ifndef MODULE_NAME
#define MODULE_NAME MODULE_NAME_DEFAULT
#endif

#define LOG_D(fmt, ...) log_write(OTSL_LOG_DEBUG, MODULE_NAME, __func__, fmt, ##__VA_ARGS__)
#define LOG_I(fmt, ...) log_write(OTSL_LOG_INFO,  MODULE_NAME, __func__, fmt, ##__VA_ARGS__)
#define LOG_W(fmt, ...) log_write(OTSL_LOG_WARN,  MODULE_NAME, __func__, fmt, ##__VA_ARGS__)
#define LOG_E(fmt, ...) log_write(OTSL_LOG_ERROR, MODULE_NAME, __func__, fmt, ##__VA_ARGS__)

#endif
