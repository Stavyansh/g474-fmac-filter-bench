/* g474-fmac-filter-bench host simulator: analog-loop parameters (arbitrary test stimuli,
 * not datasheet values). All in ADC LSB, except the gain errors (fractions). */
#ifndef BACKEND_HOST_H
#define BACKEND_HOST_H

#include <stdint.h>

typedef struct
{
  double   dac_gain_err;
  double   dac_offset_lsb;
  double   adc_gain_err;
  double   adc_offset_lsb;
  double   hd2_lsb;          /* coefficient of u^2, u = (code - 2048) / 2048 */
  double   hd3_lsb;          /* coefficient of u^3 */
  double   noise_lsb;        /* RMS */
  uint64_t seed;
} sim_params_t;

void sim_init(const sim_params_t *p);

#endif /* BACKEND_HOST_H */
