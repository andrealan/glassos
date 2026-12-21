#include <stdarg.h>
#include "defs.h"
#include "../lib/format.h"

int trace_enabled;

static void out(int c, void *arg)
{
  (void)arg;
  uart_putc(c);
}

void kprintf(const char *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  vformat(out, 0, fmt, ap);
  va_end(ap);
}

// One trace line: "@ t=<tick> cpu=<n> EVENT key=value ..."
// Meant to be read by tools/gantt.py.
void trace(const char *fmt, ...)
{
  if (!trace_enabled)
    return;
  kprintf("@ t=%lu cpu=0 ", ticks);
  va_list ap;
  va_start(ap, fmt);
  vformat(out, 0, fmt, ap);
  va_end(ap);
  uart_putc('\n');
}

// One boot line: "[boot] <component> <OSTEP chapter> <message>".
// Each component prints its own line from its init function.
void bootlog(const char *who, const char *chapter, const char *fmt, ...)
{
  kprintf("[boot] %-8s %-9s ", who, chapter);
  va_list ap;
  va_start(ap, fmt);
  vformat(out, 0, fmt, ap);
  va_end(ap);
  uart_putc('\n');
}

void panic(const char *s)
{
  kprintf("\n*** PANIC: %s\n", s);
  for (;;)
    asm volatile("wfi");
}
