# BENCH-MEASURED results

Run 2026-12-03T00:36:23, 314 s. Target: NUCLEO-G474RE. fs = 50000 Hz, block 32.

| Test | Item | Value | Limit | Result |
|---|---|---|---|---|
| T1 | LPF (31 taps, r=0, clip=1), 12 vectors | max diff 0 LSB | 0 LSB | PASS |
| T1 | HPF (31 taps, r=0, clip=1), 12 vectors | max diff 0 LSB | 0 LSB | PASS |
| T1 | BPF (63 taps, r=0, clip=1), 12 vectors | max diff 0 LSB | 0 LSB | PASS |
| T1 | BYPASS (2 taps, r=1, clip=1), 12 vectors | max diff 0 LSB | 0 LSB | PASS |
| T1 | ASYM (8 taps, r=0, clip=1), 12 vectors | max diff 0 LSB | 0 LSB | PASS |
| T1 | ASYM_R3 (8 taps, r=3, clip=1), 12 vectors | max diff 0 LSB | 0 LSB | PASS |
| T1 | OVF_CLIPON (64 taps, r=0, clip=1), 12 vectors | max diff 0 LSB | 0 LSB | PASS |
| T1 | OVF_CLIPOFF (64 taps, r=0, clip=0), 12 vectors | max diff 0 LSB | 0 LSB | PASS |
| T2 | LPF: 4096 streamed samples vs model | diff 0 LSB, 0 misses | 0 LSB, 0 misses | PASS |
| T2 | BPF: 4096 streamed samples vs model | diff 0 LSB, 0 misses | 0 LSB, 0 misses | PASS |
| T3 | LPF: passband error (28 points) | 0.000 dB | <= 1.0 dB | PASS |
| T3 | LPF: -6 dB at model 4991 Hz | 4990 Hz (-0.02 %) | +/- 5.0 % | PASS |
| T3 | LPF: worst measured gain where model < -40 dB | -51.6 dB | report |  |
| T3 | LPF: DAC->ADC loop gain, min..max | 0.9992..0.9998 | report |  |
| T3 | HPF: passband error (11 points) | 0.000 dB | <= 1.0 dB | PASS |
| T3 | HPF: -6 dB at model 5000 Hz | 5000 Hz (+0.00 %) | +/- 5.0 % | PASS |
| T3 | HPF: worst measured gain where model < -40 dB | -49.5 dB | report |  |
| T3 | HPF: DAC->ADC loop gain, min..max | 0.9994..0.9998 | report |  |
| T3 | BPF: passband error (9 points) | 0.000 dB | <= 1.0 dB | PASS |
| T3 | BPF: -6 dB at model 3999 Hz | 3999 Hz (+0.00 %) | +/- 5.0 % | PASS |
| T3 | BPF: -6 dB at model 7997 Hz | 7997 Hz (-0.01 %) | +/- 5.0 % | PASS |
| T3 | BPF: worst measured gain where model < -40 dB | -47.9 dB | report |  |
| T3 | BPF: DAC->ADC loop gain, min..max | 0.9994..0.9998 | report |  |
| T4 | tone 1013.2 Hz, level | -0.66 dBFS | report |  |
| T4 | SNR | 57.05 dB | report |  |
| T4 | SINAD | 56.96 dB | report |  |
| T4 | THD | -73.72 dBc | report |  |
| T4 | SFDR | 75.45 dB | report |  |
| T4 | ENOB | 9.17 bits | report |  |
| T6 | LPF (31 taps): on-target FMAC vs fir_model.c | 0 LSB | 0 LSB | PASS |
| T6 | LPF: FMAC cycles/sample | 66.1 | report |  |
| T6 | LPF: CMSIS arm_fir_q15 cycles/sample | 251.4 | report |  |
| T6 | LPF: C model cycles/sample | 791.3 | report |  |
| T6 | LPF: max |FMAC - CMSIS| (rounding differs) | 1 LSB | report |  |
| T6 | BPF (63 taps): on-target FMAC vs fir_model.c | 0 LSB | 0 LSB | PASS |
| T6 | BPF: FMAC cycles/sample | 130.1 | report |  |
| T6 | BPF: CMSIS arm_fir_q15 cycles/sample | 475.7 | report |  |
| T6 | BPF: C model cycles/sample | 1559.5 | report |  |
| T6 | BPF: max |FMAC - CMSIS| (rounding differs) | 1 LSB | report |  |
| T6 | stream 60 s, BPF: blocks / misses / FMAC timeouts | 93824 / 0 / 0 | misses 0, to 0 | PASS |
| T6 | stream: CPU load avg / worst block | 4.39 % / 4.45 % | report |  |
| T6 | stream: flags fmac_sr / adc_ovr / dac_udr | 0x0 / 0 / 0 | report |  |

Summary: T1 PASS, T2 PASS, T3 PASS, T4 PASS, T6 PASS
