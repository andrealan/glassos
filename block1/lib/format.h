// printf-style formatter, compiled into both the kernel and the user library.
#ifndef GLASSOS_FORMAT_H
#define GLASSOS_FORMAT_H
#include <stdarg.h>
typedef void (*putc_fn)(int c, void *arg);
void vformat(putc_fn out, void *arg, const char *fmt, va_list ap);
#endif
