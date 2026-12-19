// Supporta: %d %u %x %p %s %c %%, modificatore l, larghezza, '-' e '0'.
#include "format.h"

static void pad(putc_fn out, void *arg, int n, int c)
{
  while (n-- > 0)
    out(c, arg);
}

static void number(putc_fn out, void *arg, unsigned long x, int base,
                   int neg, int width, int zero, int left)
{
  char buf[24];
  int i = 0;
  do {
    buf[i++] = "0123456789abcdef"[x % base];
    x /= base;
  } while (x);
  int len = i + (neg ? 1 : 0);
  if (!left && !zero)
    pad(out, arg, width - len, ' ');
  if (neg)
    out('-', arg);
  if (!left && zero)
    pad(out, arg, width - len, '0');
  while (i > 0)
    out(buf[--i], arg);
  if (left)
    pad(out, arg, width - len, ' ');
}

void vformat(putc_fn out, void *arg, const char *fmt, va_list ap)
{
  for (; *fmt; fmt++) {
    if (*fmt != '%') {
      out(*fmt, arg);
      continue;
    }
    fmt++;
    int left = 0, zero = 0, width = 0, lng = 0;
    if (*fmt == '-') { left = 1; fmt++; }
    if (*fmt == '0') { zero = 1; fmt++; }
    while (*fmt >= '0' && *fmt <= '9')
      width = width * 10 + (*fmt++ - '0');
    if (*fmt == 'l') { lng = 1; fmt++; }
    switch (*fmt) {
    case 'd': {
      long v = lng ? va_arg(ap, long) : va_arg(ap, int);
      number(out, arg, v < 0 ? -(unsigned long)v : (unsigned long)v, 10,
             v < 0, width, zero, left);
      break;
    }
    case 'u':
    case 'x': {
      unsigned long v = lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned int);
      number(out, arg, v, *fmt == 'u' ? 10 : 16, 0, width, zero, left);
      break;
    }
    case 'p':
      out('0', arg);
      out('x', arg);
      number(out, arg, va_arg(ap, unsigned long), 16, 0, 16, 1, 0);
      break;
    case 's': {
      const char *s = va_arg(ap, const char *);
      if (!s)
        s = "(null)";
      int len = 0;
      while (s[len])
        len++;
      if (!left)
        pad(out, arg, width - len, ' ');
      while (*s)
        out(*s++, arg);
      if (left)
        pad(out, arg, width - len, ' ');
      break;
    }
    case 'c':
      out(va_arg(ap, int), arg);
      break;
    case '%':
      out('%', arg);
      break;
    case 0:
      return;
    default:
      out('%', arg);
      out(*fmt, arg);
    }
  }
}
