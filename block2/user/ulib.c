#include <stdarg.h>
#include "user.h"
#include "../lib/format.h"

int strlen(const char *s)
{
  int n = 0;
  while (s[n])
    n++;
  return n;
}

int strcmp(const char *a, const char *b)
{
  while (*a && *a == *b)
    a++, b++;
  return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char *a, const char *b, int n)
{
  while (n > 0 && *a && *a == *b)
    a++, b++, n--;
  return n == 0 ? 0 : (unsigned char)*a - (unsigned char)*b;
}

char *strchr(const char *s, int c)
{
  for (; *s; s++)
    if (*s == c)
      return (char *)s;
  return 0;
}

void *memset(void *dst, int c, unsigned long n)
{
  char *d = dst;
  while (n--)
    *d++ = c;
  return dst;
}

void *memmove(void *dst, const void *src, unsigned long n)
{
  char *d = dst;
  const char *s = src;
  if (s < d && s + n > d) {
    d += n;
    s += n;
    while (n--)
      *--d = *--s;
  } else {
    while (n--)
      *d++ = *s++;
  }
  return dst;
}

void *memcpy(void *dst, const void *src, unsigned long n)
{
  return memmove(dst, src, n);
}

int atoi(const char *s)
{
  int n = 0, neg = 0;
  if (*s == '-')
    neg = 1, s++;
  while (*s >= '0' && *s <= '9')
    n = n * 10 + (*s++ - '0');
  return neg ? -n : n;
}

long atol(const char *s)
{
  long n = 0;
  int neg = 0;
  if (*s == '-')
    neg = 1, s++;
  if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
    for (s += 2;; s++) {
      int d = *s >= '0' && *s <= '9' ? *s - '0' :
              *s >= 'a' && *s <= 'f' ? *s - 'a' + 10 :
              *s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : -1;
      if (d < 0)
        break;
      n = n * 16 + d;
    }
  } else {
    while (*s >= '0' && *s <= '9')
      n = n * 10 + (*s++ - '0');
  }
  return neg ? -n : n;
}

// Use n ticks of CPU. The kernel knows when the burst ends (SC_BURST)
// and does not take the CPU away on exactly that tick.
void burn(long n)
{
  long target = sysctl(SC_BURST, n, 0);
  while (getruntime() < target)
    for (volatile int i = 0; i < 10000; i++)
      ;
}

int isnumber(const char *s)
{
  if (!*s)
    return 0;
  for (; *s; s++)
    if (*s < '0' || *s > '9')
      return 0;
  return 1;
}

// printf collects output in a buffer and does a single write, so lines do not interleave.
struct pbuf {
  char buf[256];
  int n;
};

static void pout(int c, void *arg)
{
  struct pbuf *b = arg;
  if (b->n == sizeof(b->buf)) {
    write(1, b->buf, b->n);
    b->n = 0;
  }
  b->buf[b->n++] = c;
}

void printf(const char *fmt, ...)
{
  struct pbuf b;
  b.n = 0;
  va_list ap;
  va_start(ap, fmt);
  vformat(pout, &b, fmt, ap);
  va_end(ap);
  if (b.n)
    write(1, b.buf, b.n);
}
