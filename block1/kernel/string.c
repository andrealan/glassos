#include "defs.h"

void *memset(void *dst, int c, uint64 n)
{
  char *d = dst;
  while (n--)
    *d++ = c;
  return dst;
}

void *memmove(void *dst, const void *src, uint64 n)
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

void *memcpy(void *dst, const void *src, uint64 n)
{
  return memmove(dst, src, n);
}

int strcmp(const char *a, const char *b)
{
  while (*a && *a == *b)
    a++, b++;
  return (uint8)*a - (uint8)*b;
}

int strlen(const char *s)
{
  int n = 0;
  while (s[n])
    n++;
  return n;
}

void safestrcpy(char *dst, const char *src, int n)
{
  if (n <= 0)
    return;
  while (--n > 0 && *src)
    *dst++ = *src++;
  *dst = 0;
}
