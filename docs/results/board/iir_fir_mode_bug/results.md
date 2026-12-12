# BENCH-MEASURED results

Run 2026-12-12T22:51:08, 625 s. Target: NUCLEO-G474RE. fs = 50000 Hz, block 32.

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
| T3 | LPF: DAC->ADC loop gain, min..max | 0.9994..0.9998 | report |  |
| T3 | HPF: passband error (11 points) | 0.000 dB | <= 1.0 dB | PASS |
| T3 | HPF: -6 dB at model 5000 Hz | 5000 Hz (+0.00 %) | +/- 5.0 % | PASS |
| T3 | HPF: worst measured gain where model < -40 dB | -49.5 dB | report |  |
| T3 | HPF: DAC->ADC loop gain, min..max | 0.9994..0.9998 | report |  |
| T3 | BPF: passband error (9 points) | 0.000 dB | <= 1.0 dB | PASS |
| T3 | BPF: -6 dB at model 3999 Hz | 3999 Hz (+0.00 %) | +/- 5.0 % | PASS |
| T3 | BPF: -6 dB at model 7997 Hz | 7997 Hz (-0.01 %) | +/- 5.0 % | PASS |
| T3 | BPF: worst measured gain where model < -40 dB | -47.9 dB | report |  |
| T3 | BPF: DAC->ADC loop gain, min..max | 0.9993..0.9998 | report |  |
| T4 | tone 1013.2 Hz, level | -0.66 dBFS | report |  |
| T4 | SNR | 56.72 dB | report |  |
| T4 | SINAD | 56.61 dB | report |  |
| T4 | THD | -72.54 dBc | report |  |
| T4 | SFDR | 74.35 dB | report |  |
| T4 | ENOB | 9.11 bits | report |  |
| T6 | LPF (31 taps): on-target FMAC vs fir_model.c | 0 LSB | 0 LSB | PASS |
| T6 | LPF: FMAC cycles/sample | 66.1 | report |  |
| T6 | LPF: CMSIS arm_fir_q15 cycles/sample | 251.4 | report |  |
| T6 | LPF: C model cycles/sample | 745.3 | report |  |
| T6 | LPF: max |FMAC - CMSIS| (rounding differs) | 1 LSB | report |  |
| T6 | BPF (63 taps): on-target FMAC vs fir_model.c | 0 LSB | 0 LSB | PASS |
| T6 | BPF: FMAC cycles/sample | 130.1 | report |  |
| T6 | BPF: CMSIS arm_fir_q15 cycles/sample | 475.7 | report |  |
| T6 | BPF: C model cycles/sample | 1449.5 | report |  |
| T6 | BPF: max |FMAC - CMSIS| (rounding differs) | 1 LSB | report |  |
| T6 | stream 60 s, BPF: blocks / misses / FMAC timeouts | 93860 / 0 / 0 | misses 0, to 0 | PASS |
| T6 | stream: CPU load avg / worst block | 4.57 % / 4.62 % | report |  |
| T6 | stream: flags fmac_sr / adc_ovr / dac_udr | 0x0 / 0 / 0 | report |  |
| T7 | IIR_LPF2 (p=3, q=2, r=1): XFER vs model, 12 vectors | max diff 31016 LSB | 0 LSB | **FAIL** |
| T7 | IIR_LPF2: impulse response tail, last 256 samples | max |y| 0 LSB | <= 33 LSB | PASS |
| T7 | IIR_LPF2: -6 dB at model 2619 Hz | not found | +/- 5 % | **FAIL** |
| T7 | IIR_LPF2: passband error (17 points) | 25.449 dB | <= 1.0 dB | **FAIL** |
| T7 | IIR_HPF2 (p=3, q=2, r=1): XFER vs model, 12 vectors | max diff 65535 LSB | 0 LSB | **FAIL** |
| T7 | IIR_HPF2: impulse response tail, last 256 samples | max |y| 0 LSB | <= 33 LSB | PASS |
| T7 | IIR_HPF2: -6 dB at model 1525 Hz | 6325 Hz (+314.65 %) | +/- 5 % | **FAIL** |
| T7 | IIR_HPF2: passband error (13 points) | 21.565 dB | <= 1.0 dB | **FAIL** |
| T7 | IIR_LPF4 (p=5, q=4, r=2): XFER vs model, 12 vectors | max diff 31820 LSB | 0 LSB | **FAIL** |
| T7 | IIR_LPF4: impulse response tail, last 256 samples | max |y| 0 LSB | <= 33 LSB | PASS |
| T7 | IIR_LPF4: -6 dB at model 5674 Hz | not found | +/- 5 % | **FAIL** |
| T7 | IIR_LPF4: passband error (23 points) | 22.855 dB | <= 1.0 dB | **FAIL** |
| T7 | IIR_ASYM (p=4, q=3, r=0): XFER vs model, 12 vectors | max diff 44153 LSB | 0 LSB | **FAIL** |
| T7 | IIR_ASYM: impulse response tail, last 256 samples | max |y| 0 LSB | <= 33 LSB | PASS |
| T8 | LPF POLL: 4096 streamed samples vs model | diff 0 LSB, 0 misses | 0 LSB, 0 misses | PASS |
| T8 | LPF POLL: 20 s stream, blocks / misses / FMAC timeouts | 31285 / 0 / 0 | misses 0, to 0 | PASS |
| T8 | LPF POLL: CPU load, all ISRs, avg / worst ISR | 2.69 % / 2.73 % | report |  |
| T8 | LPF DMA: 4096 streamed samples vs model | diff 0 LSB, 0 misses | 0 LSB, 0 misses | PASS |
| T8 | LPF DMA: 20 s stream, blocks / misses / FMAC timeouts | 31289 / 0 / 0 | misses 0, to 0 | PASS |
| T8 | LPF DMA: CPU load, all ISRs, avg / worst ISR | 1.69 % / 0.82 % | report |  |
| T8 | LPF: DMA CPU load / polling CPU load | 0.63 | report |  |
| T8 | BPF POLL: 4096 streamed samples vs model | diff 0 LSB, 0 misses | 0 LSB, 0 misses | PASS |
| T8 | BPF POLL: 20 s stream, blocks / misses / FMAC timeouts | 31291 / 0 / 0 | misses 0, to 0 | PASS |
| T8 | BPF POLL: CPU load, all ISRs, avg / worst ISR | 4.58 % / 4.62 % | report |  |
| T8 | BPF DMA: 4096 streamed samples vs model | diff 0 LSB, 0 misses | 0 LSB, 0 misses | PASS |
| T8 | BPF DMA: 20 s stream, blocks / misses / FMAC timeouts | 31286 / 0 / 0 | misses 0, to 0 | PASS |
| T8 | BPF DMA: CPU load, all ISRs, avg / worst ISR | 1.69 % / 0.82 % | report |  |
| T8 | BPF: DMA CPU load / polling CPU load | 0.37 | report |  |
| T8 | IIR_LPF4 POLL: 4096 streamed samples vs model | diff 22317 LSB, 0 misses | 0 LSB, 0 misses | **FAIL** |
| T8 | IIR_LPF4 POLL: 20 s stream, blocks / misses / FMAC timeouts | 31287 / 0 / 0 | misses 0, to 0 | PASS |
| T8 | IIR_LPF4 POLL: CPU load, all ISRs, avg / worst ISR | 1.62 % / 1.66 % | report |  |
| T8 | IIR_LPF4 DMA: 4096 streamed samples vs model | diff 24206 LSB, 0 misses | 0 LSB, 0 misses | **FAIL** |
| T8 | IIR_LPF4 DMA: 20 s stream, blocks / misses / FMAC timeouts | 31288 / 0 / 0 | misses 0, to 0 | PASS |
| T8 | IIR_LPF4 DMA: CPU load, all ISRs, avg / worst ISR | 1.70 % / 0.82 % | report |  |
| T8 | IIR_LPF4: DMA CPU load / polling CPU load | 1.05 | report |  |
| T9 | FMAC: error e and final weights vs Python model | e 0 LSB, w 0 LSB | 0 LSB | PASS |
| T9 | FMAC: converged weights vs plant (max) | 3 LSB | <= 8 LSB | PASS |
| T9 | FMAC: error power, last 1024 samples vs d | -65.9 dB | <= -50 dB | PASS |
| T9 | FMAC: cycles/sample total (filter part) | 363 (94) | report |  |
| T9 | CPU: error e and final weights vs Python model | e 0 LSB, w 0 LSB | 0 LSB | PASS |
| T9 | CPU: converged weights vs plant (max) | 3 LSB | <= 8 LSB | PASS |
| T9 | CPU: error power, last 1024 samples vs d | -65.9 dB | <= -50 dB | PASS |
| T9 | CPU: cycles/sample total (filter part) | 614 (349) | report |  |
| T10 | DC code 512: DAC1 code vs filtered sample | 512.0 vs 511.9 (+0.1) | +/- 3 codes | PASS |
| T10 | DC code 1024: DAC1 code vs filtered sample | 1022.7 vs 1022.6 (+0.2) | +/- 3 codes | PASS |
| T10 | DC code 2048: DAC1 code vs filtered sample | 2045.1 vs 2045.5 (-0.3) | +/- 3 codes | PASS |
| T10 | DC code 3072: DAC1 code vs filtered sample | 3070.1 vs 3069.8 (+0.4) | +/- 3 codes | PASS |
| T10 | DC code 3584: DAC1 code vs filtered sample | 3580.7 vs 3580.9 (-0.2) | +/- 3 codes | PASS |
| T10 | analog voltage on PA5 / latency | needs multimeter + scope | n/a |  |

Summary: T1 PASS, T2 PASS, T3 PASS, T4 PASS, T6 PASS, T7 FAIL, T8 FAIL, T9 PASS, T10 PASS
