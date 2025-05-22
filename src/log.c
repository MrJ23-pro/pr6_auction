#include "../include/log.h"


void log_info(const char *fmt, ...) {
    if (!log_fp) return;
    va_list args;
    va_start(args, fmt);
    vfprintf(log_fp, fmt, args);
    va_end(args);
    fflush(log_fp);
}

void log_error(const char *fmt, ...) {
    if (!err_fp) return;
    va_list args;
    va_start(args, fmt);
    vfprintf(err_fp, fmt, args);
    va_end(args);
    fflush(err_fp);
}

void verbose_printf(const char *fmt, ...) {
    if (!mode_verbeux) return;
    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
}
