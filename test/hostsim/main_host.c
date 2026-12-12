/* g474-fmac-filter-bench host simulator: serves the firmware command protocol (cmd.c,
 * unchanged) on a pseudo-terminal, so test/run_tests.py can talk to it like to the board.
 *
 *   hostsim [--dac-gain G] [--dac-offset L] [--adc-gain G] [--adc-offset L]
 *           [--hd2 L] [--hd3 L] [--noise L] [--seed N]
 *
 * Prints "PTY <path>" on stdout, then serves until killed. */
#define _DEFAULT_SOURCE       /* cfmakeraw */
#define _XOPEN_SOURCE 600     /* posix_openpt, grantpt, ptsname */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#include "backend_host.h"
#include "cmd.h"

static int s_fd = -1;

static int io_get_byte(void)
{
  unsigned char c;
  ssize_t r = read(s_fd, &c, 1);
  return (r == 1) ? (int)c : -1;
}

static void io_write(const void *buf, uint32_t len)
{
  const unsigned char *p = (const unsigned char *)buf;
  while (len > 0U)
  {
    ssize_t w = write(s_fd, p, len);
    if (w > 0)
    {
      p += w;
      len -= (uint32_t)w;
    }
    else if ((w < 0) && (errno == EAGAIN))
    {
      struct pollfd pf = { s_fd, POLLOUT, 0 };
      (void)poll(&pf, 1, 100);
    }
    else
    {
      return;
    }
  }
}

static int io_read_exact(void *buf, uint32_t len, uint32_t timeout_ms)
{
  unsigned char *p = (unsigned char *)buf;
  while (len > 0U)
  {
    struct pollfd pf = { s_fd, POLLIN, 0 };
    int pr = poll(&pf, 1, (int)timeout_ms);
    if (pr <= 0)
    {
      return -1;
    }
    ssize_t r = read(s_fd, p, len);
    if (r > 0)
    {
      p += r;
      len -= (uint32_t)r;
    }
    else if (!((r < 0) && (errno == EAGAIN)))
    {
      return -1;
    }
  }
  return 0;
}

static const cmd_io_t s_io = { io_get_byte, io_write, io_read_exact };

int main(int argc, char **argv)
{
  sim_params_t par = { 0.003, 2.5, -0.002, -1.5, 1.0, 0.5, 0.8, 1 };
  for (int i = 1; i + 1 < argc; i += 2)
  {
    double v = atof(argv[i + 1]);
    if      (strcmp(argv[i], "--dac-gain") == 0)   { par.dac_gain_err = v; }
    else if (strcmp(argv[i], "--dac-offset") == 0) { par.dac_offset_lsb = v; }
    else if (strcmp(argv[i], "--adc-gain") == 0)   { par.adc_gain_err = v; }
    else if (strcmp(argv[i], "--adc-offset") == 0) { par.adc_offset_lsb = v; }
    else if (strcmp(argv[i], "--hd2") == 0)        { par.hd2_lsb = v; }
    else if (strcmp(argv[i], "--hd3") == 0)        { par.hd3_lsb = v; }
    else if (strcmp(argv[i], "--noise") == 0)      { par.noise_lsb = v; }
    else if (strcmp(argv[i], "--seed") == 0)       { par.seed = (uint64_t)strtoull(argv[i + 1], NULL, 0); }
    else { fprintf(stderr, "unknown option %s\n", argv[i]); return 2; }
  }

  s_fd = posix_openpt(O_RDWR | O_NOCTTY);
  if ((s_fd < 0) || (grantpt(s_fd) != 0) || (unlockpt(s_fd) != 0))
  {
    perror("pty");
    return 1;
  }
  const char *name = ptsname(s_fd);
  /* Hold the slave open in raw mode: no echo, no line editing, no CR/LF translation, before
   * and after the client connects. */
  int slave = open(name, O_RDWR | O_NOCTTY);
  struct termios t;
  if ((slave < 0) || (tcgetattr(slave, &t) != 0))
  {
    perror("slave");
    return 1;
  }
  cfmakeraw(&t);
  (void)tcsetattr(slave, TCSANOW, &t);
  (void)fcntl(s_fd, F_SETFL, fcntl(s_fd, F_GETFL) | O_NONBLOCK);

  sim_init(&par);
  cmd_init(&s_io);
  printf("PTY %s\n", name);
  fflush(stdout);

  for (;;)
  {
    struct pollfd pf = { s_fd, POLLIN, 0 };
    (void)poll(&pf, 1, 200);
    cmd_poll();
  }
}
