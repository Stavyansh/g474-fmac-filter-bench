# BENCH-MEASURED results

Run 2026-12-03T01:53:17, 8 s. Target: NUCLEO-G474RE. fs = 50000 Hz, block 32.

| Test | Item | Value | Limit | Result |
|---|---|---|---|---|
| T5 | loop: ADC code vs DAC code, gain error | -0.142 % | report |  |
| T5 | loop: offset | +1.70 LSB | report |  |
| T5 | loop: worst fit residual | 0.92 LSB | report |  |
| T5 | VREF+ (multimeter, from docs/results/bench_t5/dmm.csv) | 3.3000 V | report |  |
| T5 | DAC gain error | -0.752 % | report |  |
| T5 | DAC offset | +2.48 LSB (+2.00 mV) | report |  |
| T5 | DAC worst fit residual | 3.10 LSB | report |  |
| T5 | ADC gain error | +0.638 % | report |  |
| T5 | ADC offset | -0.78 LSB | report |  |
| T5 | ADC worst fit residual | 3.92 LSB | report |  |

Summary: T5 PASS
