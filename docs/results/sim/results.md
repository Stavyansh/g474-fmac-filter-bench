# SIMULATED results

Run 2026-12-12T23:08:15, 6 s. Target: host simulator (cmd.c + fir_model.c + simulated analog loop). fs = 50000 Hz, block 32.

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
| T3 | LPF: DAC->ADC loop gain, min..max | 1.0008..1.0011 | report |  |
| T3 | HPF: passband error (11 points) | 0.000 dB | <= 1.0 dB | PASS |
| T3 | HPF: -6 dB at model 5000 Hz | 5000 Hz (+0.00 %) | +/- 5.0 % | PASS |
| T3 | HPF: worst measured gain where model < -40 dB | -49.5 dB | report |  |
| T3 | HPF: DAC->ADC loop gain, min..max | 1.0008..1.0012 | report |  |
| T3 | BPF: passband error (9 points) | 0.000 dB | <= 1.0 dB | PASS |
| T3 | BPF: -6 dB at model 3999 Hz | 3999 Hz (+0.00 %) | +/- 5.0 % | PASS |
| T3 | BPF: -6 dB at model 7997 Hz | 7997 Hz (-0.01 %) | +/- 5.0 % | PASS |
| T3 | BPF: worst measured gain where model < -40 dB | -47.9 dB | report |  |
| T3 | BPF: DAC->ADC loop gain, min..max | 1.0008..1.0012 | report |  |
| T4 | tone 1013.2 Hz, level | -0.64 dBFS | report |  |
| T4 | SNR | 63.62 dB | report |  |
| T4 | SINAD | 63.13 dB | report |  |
| T4 | THD | -72.86 dBc | report |  |
| T4 | SFDR | 73.20 dB | report |  |
| T4 | ENOB | 10.19 bits | report |  |
| T4 | sim self-check: SNR vs injected | 63.62 vs 63.51 dB | +/- 0.5 dB | PASS |
| T4 | sim self-check: THD vs injected | -72.86 vs -72.63 dB | +/- 1 dB | PASS |
| T5 | loop: ADC code vs DAC code, gain error | +0.116 % | report |  |
| T5 | loop: offset | +1.06 LSB | report |  |
| T5 | loop: worst fit residual | 0.42 LSB | report |  |
| T5 | VREF+ (simulated multimeter (4 decimals)) | 3.3000 V | report |  |
| T5 | DAC gain error | +0.298 % | report |  |
| T5 | DAC offset | +2.54 LSB (+2.05 mV) | report |  |
| T5 | DAC worst fit residual | 0.05 LSB | report |  |
| T5 | ADC gain error | -0.157 % | report |  |
| T5 | ADC offset | -1.48 LSB | report |  |
| T5 | ADC worst fit residual | 0.46 LSB | report |  |
| T5 | sim self-check: DAC gain vs injected | +0.298 vs +0.300 % | +/- 0.05 % | PASS |
| T5 | sim self-check: DAC offset vs injected | +2.544 vs +2.500 LSB | +/- 1.0 LSB | PASS |
| T5 | sim self-check: ADC gain vs injected | -0.157 vs -0.176 % | +/- 0.05 % | PASS |
| T5 | sim self-check: ADC offset vs injected | -1.479 vs -1.500 LSB | +/- 1.0 LSB | PASS |
| T6 | BENCH / STAT cycle counts | needs the board | n/a |  |
| T7 | IIR_LPF2 (p=3, q=2, r=1): XFER vs model, 12 vectors | max diff 0 LSB | 0 LSB | PASS |
| T7 | IIR_LPF2: impulse response tail, last 256 samples | max |y| 2 LSB | <= 33 LSB | PASS |
| T7 | IIR_LPF2: -6 dB at model 2619 Hz | 2618 Hz (-0.01 %) | +/- 5 % | PASS |
| T7 | IIR_LPF2: passband error (17 points) | 0.000 dB | <= 1.0 dB | PASS |
| T7 | IIR_HPF2 (p=3, q=2, r=1): XFER vs model, 12 vectors | max diff 0 LSB | 0 LSB | PASS |
| T7 | IIR_HPF2: impulse response tail, last 256 samples | max |y| 5 LSB | <= 33 LSB | PASS |
| T7 | IIR_HPF2: -6 dB at model 1525 Hz | 1525 Hz (+0.00 %) | +/- 5 % | PASS |
| T7 | IIR_HPF2: passband error (13 points) | 0.000 dB | <= 1.0 dB | PASS |
| T7 | IIR_LPF4 (p=5, q=4, r=2): XFER vs model, 12 vectors | max diff 0 LSB | 0 LSB | PASS |
| T7 | IIR_LPF4: impulse response tail, last 256 samples | max |y| 9 LSB | <= 33 LSB | PASS |
| T7 | IIR_LPF4: -6 dB at model 5674 Hz | 5674 Hz (-0.00 %) | +/- 5 % | PASS |
| T7 | IIR_LPF4: passband error (23 points) | 0.000 dB | <= 1.0 dB | PASS |
| T7 | IIR_ASYM (p=4, q=3, r=0): XFER vs model, 12 vectors | max diff 0 LSB | 0 LSB | PASS |
| T7 | IIR_ASYM: impulse response tail, last 256 samples | max |y| 1 LSB | <= 33 LSB | PASS |
| T8 | LPF POLL: 4096 streamed samples vs model | diff 0 LSB, 0 misses | 0 LSB, 0 misses | PASS |
| T8 | LPF DMA: 4096 streamed samples vs model | diff 0 LSB, 0 misses | 0 LSB, 0 misses | PASS |
| T8 | BPF POLL: 4096 streamed samples vs model | diff 0 LSB, 0 misses | 0 LSB, 0 misses | PASS |
| T8 | BPF DMA: 4096 streamed samples vs model | diff 0 LSB, 0 misses | 0 LSB, 0 misses | PASS |
| T8 | IIR_LPF4 POLL: 4096 streamed samples vs model | diff 0 LSB, 0 misses | 0 LSB, 0 misses | PASS |
| T8 | IIR_LPF4 DMA: 4096 streamed samples vs model | diff 0 LSB, 0 misses | 0 LSB, 0 misses | PASS |
| T8 | CPU load and 20 s streams | needs the board | n/a |  |
| T9 | FMAC: error e and final weights vs Python model | e 0 LSB, w 0 LSB | 0 LSB | PASS |
| T9 | FMAC: converged weights vs plant (max) | 3 LSB | <= 8 LSB | PASS |
| T9 | FMAC: error power, last 1024 samples vs d | -65.9 dB | <= -50 dB | PASS |
| T9 | CPU: error e and final weights vs Python model | e 0 LSB, w 0 LSB | 0 LSB | PASS |
| T9 | CPU: converged weights vs plant (max) | 3 LSB | <= 8 LSB | PASS |
| T9 | CPU: error power, last 1024 samples vs d | -65.9 dB | <= -50 dB | PASS |
| T9 | cycle counts | needs the board | n/a |  |
| T10 | DC code 512: DAC1 code vs filtered sample | 513.0 vs 513.8 (-0.8) | +/- 3 codes | PASS |
| T10 | DC code 1024: DAC1 code vs filtered sample | 1026.0 vs 1026.2 (-0.2) | +/- 3 codes | PASS |
| T10 | DC code 2048: DAC1 code vs filtered sample | 2052.0 vs 2051.1 (+0.9) | +/- 3 codes | PASS |
| T10 | DC code 3072: DAC1 code vs filtered sample | 3077.0 vs 3076.3 (+0.7) | +/- 3 codes | PASS |
| T10 | DC code 3584: DAC1 code vs filtered sample | 3590.0 vs 3589.3 (+0.7) | +/- 3 codes | PASS |
| T10 | analog voltage on PA5 / latency | needs the board | n/a |  |

Summary: T1 PASS, T2 PASS, T3 PASS, T4 PASS, T5 PASS, T6 n/a, T7 PASS, T8 PASS, T9 PASS, T10 PASS
