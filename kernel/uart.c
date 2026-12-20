// Minimal 16550 UART driver (polling: interrupts arrive in block 4).
#include "defs.h"

#define REG(r) ((volatile uint8 *)(UART0 + (r)))
#define RHR 0          // receive holding register
#define THR 0          // transmit holding register
#define LSR 5          // line status register
#define LSR_RX_READY  0x01
#define LSR_TX_IDLE   0x20

void uartinit(void)
{
  // OpenSBI has already set the baud rate and line format: nothing to program.
  bootlog("uart", "ch. 36", "16550 at 0x%lx, polled, set up by OpenSBI", UART0);
}

void uart_putc(int c)
{
  if (c == '\n')
    uart_putc('\r');
  while ((*REG(LSR) & LSR_TX_IDLE) == 0)
    ;
  *REG(THR) = c;
}

void uart_puts(const char *s)
{
  while (*s)
    uart_putc(*s++);
}

int uart_getc(void)
{
  if (*REG(LSR) & LSR_RX_READY)
    return *REG(RHR);
  return -1;
}
