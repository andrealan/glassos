#ifndef GLASSOS_USER_H
#define GLASSOS_USER_H
#include "../include/syscall.h"

// system calls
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
long getruntime(void);   // CPU ticks used by this process
long sysctl(int key, long a, long b);
int ps(void);
void halt(void) __attribute__((noreturn));
// block 2: memory
void *sbrk(long n);      // move the end of the heap; returns the old end, (void *)-1 on error
int vmmap(int pid);      // print the regions of pid (0 = itself)
int vtop(int pid, unsigned long va);   // print the translation of va, level by level

// library (ulib.c)
int strlen(const char *s);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, int n);
char *strchr(const char *s, int c);
void *memset(void *dst, int c, unsigned long n);
void *memcpy(void *dst, const void *src, unsigned long n);
void *memmove(void *dst, const void *src, unsigned long n);
int atoi(const char *s);
long atol(const char *s);   // decimal, or hexadecimal with 0x
int isnumber(const char *s);
void burn(long ticks);   // use ticks CPU ticks
void printf(const char *fmt, ...);

// umalloc.c
void *malloc(unsigned long n);
void free(void *p);
#endif
