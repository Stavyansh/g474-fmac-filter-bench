/* g474-fmac-filter-bench: line-based command protocol (see docs/PROTOCOL.md).
 * Portable: the byte I/O is passed in, so the same code runs on the NUCLEO (LPUART1 / ST-LINK
 * VCP) and in the host simulator (a pseudo-terminal). */
#ifndef CMD_H
#define CMD_H

#include <stdint.h>

typedef struct
{
  int  (*get_byte)(void);                                    /* -1 when nothing is waiting */
  void (*write)(const void *buf, uint32_t len);
  int  (*read_exact)(void *buf, uint32_t len, uint32_t timeout_ms); /* 0 = all bytes read */
} cmd_io_t;

void     cmd_init(const cmd_io_t *io);
void     cmd_poll(void);              /* call from the main loop; never blocks when idle */
uint32_t cmd_crc32(const void *buf, uint32_t len, uint32_t crc); /* same as zlib.crc32 */

#endif /* CMD_H */
