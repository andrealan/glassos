// Console: legge una riga dalla UART, con eco e cancellazione.
// La UART viene letta a ogni tick, e solo se qualcuno sta aspettando input:
// così i comandi già digitati restano in coda finché la shell non li chiede.
#include "defs.h"
#include "proc.h"

static char line[128];
static int len, ready, reader_waiting;
static int cons_chan;

int console_read(uint64 dst, int n)
{
  while (!ready) {
    reader_waiting = 1;
    sleep(&cons_chan, "console");
  }
  reader_waiting = 0;
  int m = len < n ? len : n;
  if (copyout(myproc()->pagetable, dst, line, m) < 0)
    return -1;
  len = 0;
  ready = 0;
  return m;
}

void console_poll(void)
{
  if (!reader_waiting || ready)
    return;
  int c;
  while ((c = uart_getc()) >= 0) {
    if (c == '\r')
      c = '\n';
    if (c == 0x7f || c == '\b') {          // backspace
      if (len > 0) {
        len--;
        uart_puts("\b \b");
      }
      continue;
    }
    if (len < (int)sizeof(line) - 1 || c == '\n') {
      uart_putc(c);
      line[len++] = c;
    }
    if (c == '\n') {
      ready = 1;
      wakeup(&cons_chan);
      break;
    }
  }
}
