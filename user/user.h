#ifndef GLASSOS_USER_H
#define GLASSOS_USER_H
#include "../include/syscall.h"

// chiamate di sistema
void exit(int status) __attribute__((noreturn));
int fork(void);
int wait(int *status);
int exec(const char *path, char **argv);
int getpid(void);
int write(int fd, const void *buf, int n);
int read(int fd, void *buf, int n);
int sleep(int ticks);
long uptime(void);
int yield(void);
long getruntime(void);   // tick di CPU usati da questo processo
long sysctl(int key, long a, long b);
int ps(void);
void halt(void) __attribute__((noreturn));

// libreria (ulib.c)
int strlen(const char *s);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, int n);
char *strchr(const char *s, int c);
void *memset(void *dst, int c, unsigned long n);
void *memcpy(void *dst, const void *src, unsigned long n);
void *memmove(void *dst, const void *src, unsigned long n);
int atoi(const char *s);
int isnumber(const char *s);
void burn(long ticks);   // usa ticks tick di CPU
void printf(const char *fmt, ...);
#endif
