/* g474-fmac-filter-bench: command protocol. Spec: docs/PROTOCOL.md.
 * One command per line. Every reply ends with a line that starts with "OK" or "ERR".
 * Binary payloads are announced by "BIN <bytes> <crc32 hex>" and followed by the final line. */
#include "cmd.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "backend.h"
#include "bench_config.h"
#include "filter_taps.h"

#define LINE_MAX     768U
#define MAX_TOKENS   (BENCH_MAX_TAPS + 8U)
#define XFER_TIMEOUT_MS 10000U

static const cmd_io_t *s_io;
static char     s_line[LINE_MAX];
static uint32_t s_len;
static uint8_t  s_overflow;

/* ---------------------------------------------------------------- output helpers */
static void out_str(const char *s)
{
  s_io->write(s, (uint32_t)strlen(s));
}

static void out_fmt(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void out_fmt(const char *fmt, ...)
{
  char buf[256];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (n < 0)
  {
    return;
  }
  if ((size_t)n >= sizeof(buf))
  {
    n = (int)sizeof(buf) - 1;
  }
  s_io->write(buf, (uint32_t)n);
}

static void out_err(const char *why)
{
  out_fmt("ERR %s\r\n", why);
}

static void out_be_err(int rc)
{
  switch (rc)
  {
    case BE_ERR_ARG:     out_err("arg");     break;
    case BE_ERR_TIMEOUT: out_err("timeout"); break;
    case BE_ERR_UNSUP:   out_err("unsupported"); break;
    default:             out_err("hw");      break;
  }
}

uint32_t cmd_crc32(const void *buf, uint32_t len, uint32_t crc)
{
  const uint8_t *p = (const uint8_t *)buf;
  crc = ~crc;
  while (len-- != 0U)
  {
    crc ^= *p++;
    for (int b = 0; b < 8; b++)
    {
      crc = (crc >> 1) ^ (0xEDB88320UL & (0UL - (crc & 1UL)));
    }
  }
  return ~crc;
}

/* int16 arrays go out little-endian. The Cortex-M4 and x86 hosts are both little-endian,
 * so the buffers are sent as they are (checked at compile time where possible). */
static void out_bin(const void *a, uint32_t alen, const void *b, uint32_t blen)
{
  uint32_t crc = cmd_crc32(a, alen, 0U);
  if (b != NULL)
  {
    crc = cmd_crc32(b, blen, crc);
  }
  out_fmt("BIN %lu %08lx\r\n", (unsigned long)(alen + blen), (unsigned long)crc);
  s_io->write(a, alen);
  if (b != NULL)
  {
    s_io->write(b, blen);
  }
}

/* ---------------------------------------------------------------- parsing helpers */
static int parse_long(const char *s, long lo, long hi, long *out)
{
  char *end = NULL;
  long v = strtol(s, &end, 0);
  if ((end == s) || (*end != '\0') || (v < lo) || (v > hi))
  {
    return -1;
  }
  *out = v;
  return 0;
}

static int streq_nocase(const char *a, const char *b)
{
  while ((*a != '\0') && (*b != '\0'))
  {
    if (toupper((unsigned char)*a) != toupper((unsigned char)*b))
    {
      return 0;
    }
    a++;
    b++;
  }
  return (*a == '\0') && (*b == '\0');
}

/* ---------------------------------------------------------------- commands */
static void c_info(void)
{
  be_info_t i;
  be_get_info(&i);
  out_fmt("OK fs=%lu fclk=%lu block=%lu maxcap=%lu maxtaps=%lu maxtone=%lu maxbench=%lu sim=%u proto=%u\r\n",
          (unsigned long)i.fs_hz, (unsigned long)i.fclk_hz, (unsigned long)i.block,
          (unsigned long)i.max_capture, (unsigned long)i.max_taps, (unsigned long)i.max_tone,
          (unsigned long)i.max_bench, (unsigned)i.is_sim, (unsigned)BENCH_PROTO_VERSION);
}

static void c_filters(void)
{
  out_str("OK");
  for (uint32_t i = 0U; i < FILTER_COUNT; i++)
  {
    out_fmt(" %s", g_filters[i].name);
  }
  out_str("\r\n");
}

static void reply_filter(const char *name)
{
  const int16_t *h;
  uint16_t p;
  uint8_t r, clip;
  const int16_t *a;
  uint16_t q;
  be_get_filter(&h, &p, &r, &clip);
  be_get_iir(&a, &q);
  out_fmt("OK filter=%s taps=%u r=%u clip=%u q=%u\r\n", name, (unsigned)p, (unsigned)r, (unsigned)clip,
          (unsigned)q);
}

static void c_filter(int argc, char **argv)
{
  if (argc != 2)
  {
    out_err("usage: FILTER <name>");
    return;
  }
  for (uint32_t i = 0U; i < FILTER_COUNT; i++)
  {
    if (streq_nocase(argv[1], g_filters[i].name))
    {
      int rc = (g_filters[i].num_a != 0U)
                   ? be_set_iir(g_filters[i].taps, g_filters[i].num_taps, g_filters[i].a,
                                g_filters[i].num_a, g_filters[i].r, 1U)
                   : be_set_filter(g_filters[i].taps, g_filters[i].num_taps, g_filters[i].r, 1U);
      if (rc != BE_OK)
      {
        out_be_err(rc);
        return;
      }
      reply_filter(g_filters[i].name);
      return;
    }
  }
  out_err("unknown filter");
}

static void c_taps(int argc, char **argv)
{
  static int16_t h[BENCH_MAX_TAPS];
  long r, clip, v;
  int p = argc - 3;
  if ((argc < 5) || (p > (int)BENCH_MAX_TAPS) ||
      (parse_long(argv[1], 0, 7, &r) != 0) || (parse_long(argv[2], 0, 1, &clip) != 0))
  {
    out_err("usage: TAPS <r 0-7> <clip 0|1> <h0> <h1> ... (2-64 taps)");
    return;
  }
  for (int k = 0; k < p; k++)
  {
    if (parse_long(argv[3 + k], -32768, 32767, &v) != 0)
    {
      out_err("tap out of range");
      return;
    }
    h[k] = (int16_t)v;
  }
  int rc = be_set_filter(h, (uint16_t)p, (uint8_t)r, (uint8_t)clip);
  if (rc != BE_OK)
  {
    out_be_err(rc);
    return;
  }
  reply_filter("CUSTOM");
}

/* IIR <r> <clip> <p> <q> <b0..bp-1> <a0..aq-1> */
static void c_iir(int argc, char **argv)
{
  static int16_t b[BENCH_MAX_IIR_P];
  static int16_t a[BENCH_MAX_IIR_Q];
  long r, clip, p, q, v;
  if ((argc < 7) || (parse_long(argv[1], 0, 7, &r) != 0) || (parse_long(argv[2], 0, 1, &clip) != 0) ||
      (parse_long(argv[3], 1, (long)BENCH_MAX_IIR_P, &p) != 0) ||
      (parse_long(argv[4], 1, (long)BENCH_MAX_IIR_Q, &q) != 0) || (argc != 5 + p + q))
  {
    out_err("usage: IIR <r 0-7> <clip 0|1> <p 1-32> <q 1-32> <b0..bp-1> <a0..aq-1>");
    return;
  }
  for (long k = 0; k < p + q; k++)
  {
    if (parse_long(argv[5 + k], -32768, 32767, &v) != 0)
    {
      out_err("coefficient out of range");
      return;
    }
    if (k < p) { b[k] = (int16_t)v; } else { a[k - p] = (int16_t)v; }
  }
  int rc = be_set_iir(b, (uint16_t)p, a, (uint16_t)q, (uint8_t)r, (uint8_t)clip);
  if (rc != BE_OK)
  {
    out_be_err(rc);
    return;
  }
  reply_filter("CUSTOM_IIR");
}

static void c_getiir(void)
{
  const int16_t *h, *a;
  uint16_t p, q;
  uint8_t r, clip;
  be_get_filter(&h, &p, &r, &clip);
  be_get_iir(&a, &q);
  out_fmt("OK r=%u clip=%u p=%u q=%u", (unsigned)r, (unsigned)clip, (unsigned)p, (unsigned)q);
  for (uint16_t k = 0U; k < p; k++) { out_fmt(" %d", (int)h[k]); }
  for (uint16_t k = 0U; k < q; k++) { out_fmt(" %d", (int)a[k]); }
  out_str("\r\n");
}

static void c_gettaps(void)
{
  const int16_t *h;
  uint16_t p;
  uint8_t r, clip;
  be_get_filter(&h, &p, &r, &clip);
  out_fmt("OK r=%u clip=%u p=%u", (unsigned)r, (unsigned)clip, (unsigned)p);
  for (uint16_t k = 0U; k < p; k++)
  {
    out_fmt(" %d", (int)h[k]);
  }
  out_str("\r\n");
}

static void c_tone(int argc, char **argv)
{
  long k, len, amp, mid;
  if ((argc != 5) ||
      (parse_long(argv[1], 0, (long)BENCH_MAX_TONE, &k) != 0) ||
      (parse_long(argv[2], 2, (long)BENCH_MAX_TONE, &len) != 0) ||
      (parse_long(argv[3], 0, (long)BENCH_DAC_MAX_CODE, &amp) != 0) ||
      (parse_long(argv[4], 0, (long)BENCH_DAC_MAX_CODE, &mid) != 0) ||
      (k >= len) || (mid - amp < 0) || (mid + amp > (long)BENCH_DAC_MAX_CODE))
  {
    out_err("usage: TONE <k> <len 2-4096> <amp> <mid>, k < len, 0 <= mid-amp, mid+amp <= 4095");
    return;
  }
  int rc = be_tone((uint32_t)k, (uint32_t)len, (uint32_t)amp, (uint32_t)mid);
  if (rc != BE_OK)
  {
    out_be_err(rc);
    return;
  }
  /* f = k * fs / len, reported in millihertz (no floating point in the reply) */
  /* k < len, so f < fs and f_mhz < 5e7 fits 32 bits (newlib-nano printf has no %llu) */
  uint32_t f_mhz = (uint32_t)(((uint64_t)k * BENCH_FS_HZ * 1000ULL) / (uint64_t)len);
  out_fmt("OK f_mhz=%lu\r\n", (unsigned long)f_mhz);
}

static void c_dc(int argc, char **argv)
{
  long code;
  if ((argc != 2) || (parse_long(argv[1], 0, (long)BENCH_DAC_MAX_CODE, &code) != 0))
  {
    out_err("usage: DC <code 0-4095>");
    return;
  }
  int rc = be_dc((uint32_t)code);
  if (rc != BE_OK)
  {
    out_be_err(rc);
    return;
  }
  out_str("OK\r\n");
}

static void c_cap(int argc, char **argv)
{
  long n, skip = 4;
  if ((argc < 2) || (argc > 3) || (parse_long(argv[1], 1, (long)BENCH_MAX_CAPTURE, &n) != 0) ||
      ((argc == 3) && (parse_long(argv[2], 0, 1000, &skip) != 0)))   /* keeps the timeout math in 32 bits */
  {
    out_err("usage: CAP <n 1-4096> [skip_blocks 0-1000]");
    return;
  }
  uint32_t miss = 0U;
  int rc = be_capture((uint32_t)n, (uint32_t)skip, &miss);
  if (rc != BE_OK)
  {
    out_be_err(rc);
    return;
  }
  out_bin(be_buf(0U), (uint32_t)n * 2U, be_buf(1U), (uint32_t)n * 2U);
  out_fmt("OK n=%ld miss=%lu\r\n", n, (unsigned long)miss);
}

static void c_xfer(int argc, char **argv)
{
  long n;
  if ((argc != 2) || (parse_long(argv[1], 1, (long)BENCH_MAX_CAPTURE, &n) != 0))
  {
    out_err("usage: XFER <n 1-4096>");
    return;
  }
  out_fmt("READY %ld\r\n", n);
  int16_t *in = be_buf(0U);
  uint8_t crc_le[4];
  if ((s_io->read_exact(in, (uint32_t)n * 2U, XFER_TIMEOUT_MS) != 0) ||
      (s_io->read_exact(crc_le, 4U, XFER_TIMEOUT_MS) != 0))
  {
    out_err("rx timeout");
    return;
  }
  uint32_t crc_rx = (uint32_t)crc_le[0] | ((uint32_t)crc_le[1] << 8) |
                    ((uint32_t)crc_le[2] << 16) | ((uint32_t)crc_le[3] << 24);
  if (crc_rx != cmd_crc32(in, (uint32_t)n * 2U, 0U))
  {
    out_err("crc");
    return;
  }
  int rc = be_xfer((uint32_t)n);
  if (rc != BE_OK)
  {
    out_be_err(rc);
    return;
  }
  out_bin(be_buf(1U), (uint32_t)n * 2U, NULL, 0U);
  out_fmt("OK n=%ld\r\n", n);
}

/* LMS <n> <taps> <shift> <FMAC|CPU>, then the PC sends x (2n bytes), d (2n bytes), CRC32 over both. */
static void c_lms(int argc, char **argv)
{
  long n, taps, shift;
  int use_fmac;
  if ((argc != 5) || (parse_long(argv[1], 32, (long)BENCH_MAX_CAPTURE, &n) != 0) || ((n % 32) != 0) ||
      (parse_long(argv[2], 2, 32, &taps) != 0) || (parse_long(argv[3], 8, 40, &shift) != 0) ||
      !(streq_nocase(argv[4], "FMAC") || streq_nocase(argv[4], "CPU")))
  {
    out_err("usage: LMS <n 32-4096, multiple of 32> <taps 2-32> <shift 8-40> <FMAC|CPU>");
    return;
  }
  use_fmac = streq_nocase(argv[4], "FMAC");
  out_fmt("READY %ld\r\n", n);
  int16_t *x = be_buf(0U);
  int16_t *d = be_buf(1U);
  uint8_t crc_le[4];
  if ((s_io->read_exact(x, (uint32_t)n * 2U, XFER_TIMEOUT_MS) != 0) ||
      (s_io->read_exact(d, (uint32_t)n * 2U, XFER_TIMEOUT_MS) != 0) ||
      (s_io->read_exact(crc_le, 4U, XFER_TIMEOUT_MS) != 0))
  {
    out_err("rx timeout");
    return;
  }
  uint32_t crc_rx = (uint32_t)crc_le[0] | ((uint32_t)crc_le[1] << 8) |
                    ((uint32_t)crc_le[2] << 16) | ((uint32_t)crc_le[3] << 24);
  if (crc_rx != cmd_crc32(d, (uint32_t)n * 2U, cmd_crc32(x, (uint32_t)n * 2U, 0U)))
  {
    out_err("crc");
    return;
  }
  be_lms_t r;
  int rc = be_lms((uint32_t)n, (uint16_t)taps, (uint8_t)shift, (uint8_t)use_fmac, &r);
  if (rc != BE_OK)
  {
    out_be_err(rc);
    return;
  }
  out_bin(be_buf(1U), (uint32_t)n * 2U, NULL, 0U);
  out_fmt("OK n=%ld taps=%ld cyc_total=%lu cyc_filter=%lu w=", n, taps, (unsigned long)r.cyc_total,
          (unsigned long)r.cyc_filter);
  for (long k = 0; k < taps; k++)
  {
    out_fmt("%s%d", (k == 0) ? "" : ",", (int)r.w[k]);
  }
  out_str("\r\n");
}

static void c_bench(int argc, char **argv)
{
  long n;
  if ((argc != 2) || (parse_long(argv[1], 1, (long)BENCH_MAX_BENCH_N, &n) != 0))
  {
    out_err("usage: BENCH <n 1-1024>");
    return;
  }
  be_bench_t b;
  int rc = be_bench((uint32_t)n, &b);
  if (rc != BE_OK)
  {
    out_be_err(rc);
    return;
  }
  out_fmt("OK n=%lu taps=%lu fmac_cyc=%lu model_cyc=%lu cmsis_cyc=%lu model_maxdiff=%ld cmsis_maxdiff=%ld\r\n",
          (unsigned long)b.n, (unsigned long)b.taps, (unsigned long)b.fmac_cyc,
          (unsigned long)b.model_cyc, (unsigned long)b.cmsis_cyc,
          (long)b.model_maxdiff, (long)b.cmsis_maxdiff);
}

static void c_stat(void)
{
  be_stats_t s;
  be_get_stats(&s);
  out_fmt("OK blocks=%lu miss=%lu cyc_max=%lu cyc_avg=%lu budget=%lu fmac_to=%lu fmac_sr=0x%lx adc_ovr=%lu dac_udr=%lu dma=%u\r\n",
          (unsigned long)s.blocks, (unsigned long)s.deadline_miss, (unsigned long)s.cyc_max,
          (unsigned long)s.cyc_avg, (unsigned long)s.budget, (unsigned long)s.fmac_timeouts,
          (unsigned long)s.fmac_sr, (unsigned long)s.adc_ovr, (unsigned long)s.dac_udr,
          (unsigned)s.dma_mode);
}

static void c_mode(int argc, char **argv)
{
  if (argc == 2)
  {
    int dma;
    if (streq_nocase(argv[1], "DMA"))       { dma = 1; }
    else if (streq_nocase(argv[1], "POLL")) { dma = 0; }
    else
    {
      out_err("usage: MODE [POLL|DMA]");
      return;
    }
    int rc = be_set_mode((uint8_t)dma);
    if (rc != BE_OK)
    {
      out_be_err(rc);
      return;
    }
  }
  else if (argc != 1)
  {
    out_err("usage: MODE [POLL|DMA]");
    return;
  }
  out_fmt("OK mode=%s\r\n", (be_get_mode() != 0U) ? "DMA" : "POLL");
}

static void c_out(int argc, char **argv)
{
  if (argc == 2)
  {
    int on;
    if (streq_nocase(argv[1], "ON"))       { on = 1; }
    else if (streq_nocase(argv[1], "OFF")) { on = 0; }
    else
    {
      out_err("usage: OUT [ON|OFF]");
      return;
    }
    int rc = be_set_out((uint8_t)on);
    if (rc != BE_OK)
    {
      out_be_err(rc);
      return;
    }
  }
  else if (argc != 1)
  {
    out_err("usage: OUT [ON|OFF]");
    return;
  }
  out_fmt("OK out=%s\r\n", (be_get_out() != 0U) ? "ON" : "OFF");
}

static void c_help(void)
{
  out_str("# PING | INFO | FILTERS | FILTER <name> | TAPS <r> <clip> <h0..> | GETTAPS | IIR <r> <clip> <p> <q> <b..> <a..> | GETIIR\r\n"
          "# TONE <k> <len> <amp> <mid> | DC <code> | CAP <n> [skip] | XFER <n>\r\n"
          "# OUT [ON|OFF] | OUTCODE | LMS <n> <taps> <shift> <FMAC|CPU> | MODE [POLL|DMA] | BENCH <n> | STAT | STATRESET | HELP\r\n"
          "OK\r\n");
}

static void dispatch(char *line)
{
  char *argv[MAX_TOKENS];
  int argc = 0;
  char *p = line;
  for (;;)
  {
    while ((*p == ' ') || (*p == '\t'))
    {
      *p++ = '\0';
    }
    if (*p == '\0')
    {
      break;
    }
    if (argc == (int)MAX_TOKENS)
    {
      out_err("too many arguments");
      return;
    }
    argv[argc++] = p;
    while ((*p != '\0') && (*p != ' ') && (*p != '\t'))
    {
      p++;
    }
  }
  if (argc == 0)
  {
    return;
  }
  for (char *c = argv[0]; *c != '\0'; c++)
  {
    *c = (char)toupper((unsigned char)*c);
  }
  const char *c = argv[0];
  if      (strcmp(c, "PING") == 0)      { out_fmt("OK g474-fmac-filter-bench proto=%u\r\n", (unsigned)BENCH_PROTO_VERSION); }
  else if (strcmp(c, "INFO") == 0)      { c_info(); }
  else if (strcmp(c, "FILTERS") == 0)   { c_filters(); }
  else if (strcmp(c, "FILTER") == 0)    { c_filter(argc, argv); }
  else if (strcmp(c, "TAPS") == 0)      { c_taps(argc, argv); }
  else if (strcmp(c, "GETTAPS") == 0)   { c_gettaps(); }
  else if (strcmp(c, "IIR") == 0)       { c_iir(argc, argv); }
  else if (strcmp(c, "GETIIR") == 0)    { c_getiir(); }
  else if (strcmp(c, "TONE") == 0)      { c_tone(argc, argv); }
  else if (strcmp(c, "DC") == 0)        { c_dc(argc, argv); }
  else if (strcmp(c, "CAP") == 0)       { c_cap(argc, argv); }
  else if (strcmp(c, "XFER") == 0)      { c_xfer(argc, argv); }
  else if (strcmp(c, "LMS") == 0)       { c_lms(argc, argv); }
  else if (strcmp(c, "BENCH") == 0)     { c_bench(argc, argv); }
  else if (strcmp(c, "MODE") == 0)      { c_mode(argc, argv); }
  else if (strcmp(c, "OUT") == 0)       { c_out(argc, argv); }
  else if (strcmp(c, "OUTCODE") == 0)   { out_fmt("OK code=%lu\r\n", (unsigned long)be_out_code()); }
  else if (strcmp(c, "STAT") == 0)      { c_stat(); }
  else if (strcmp(c, "STATRESET") == 0) { be_reset_stats(); out_str("OK\r\n"); }
  else if (strcmp(c, "HELP") == 0)      { c_help(); }
  else                                  { out_err("unknown command"); }
}

void cmd_init(const cmd_io_t *io)
{
  s_io = io;
  s_len = 0U;
  s_overflow = 0U;
}

void cmd_poll(void)
{
  int ch;
  while ((ch = s_io->get_byte()) >= 0)
  {
    if ((ch == '\n') || (ch == '\r'))
    {
      if (s_overflow != 0U)
      {
        out_err("line too long");
      }
      else if (s_len > 0U)
      {
        s_line[s_len] = '\0';
        dispatch(s_line);
      }
      s_len = 0U;
      s_overflow = 0U;
      return;                      /* one command per poll keeps the main loop responsive */
    }
    if (s_len < (LINE_MAX - 1U))
    {
      s_line[s_len++] = (char)ch;
    }
    else
    {
      s_overflow = 1U;
    }
  }
}
