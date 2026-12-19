// Driver minimo della UART 16550 (in polling: gli interrupt arrivano nel blocco 4).
#include "defs.h"

#define REG(r) ((volatile uint8 *)(UART0 + (r)))
#define RHR 0          // registro di ricezione
#define THR 0          // registro di trasmissione
#define LSR 5          // registro di stato della linea
#define LSR_RX_READY  0x01
#define LSR_TX_IDLE   0x20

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
