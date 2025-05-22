#ifndef LOG_H
#define LOG_H

#include <stdio.h>
#include <stdarg.h>

extern int mode_verbeux;
extern FILE *log_fp;
extern FILE *err_fp;

void log_info(const char *fmt, ...);
void log_error(const char *fmt, ...);
void verbose_printf(const char *fmt, ...);

#endif

