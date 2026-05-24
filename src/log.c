#define MODULE_NAME "LOG"
#include "log.h"
#include <stdio.h>
#include <stdarg.h>
#include <time.h>

static int s_log_level = OTSL_LOG_INFO;

void log_set_level(int level)
{
    s_log_level = level;
}

int log_get_level(void)
{
    return s_log_level;
}

void log_write(int level, const char *module, const char *func,
               const char *fmt, ...)
{
    if (level < s_log_level) return;

    time_t now = time(NULL);
    struct tm tm_buf;
    localtime_r(&now, &tm_buf);

    char ts[32];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_buf);

    const char *level_chars = "DIWE";
    char lc = (level >= 0 && level <= 3) ? level_chars[level] : '?';

    fprintf(stderr, "%s [%c] [%s] [%s] ", ts, lc, module, func);

    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);

    fprintf(stderr, "\n");
}
