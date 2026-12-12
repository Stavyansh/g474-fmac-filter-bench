# g474-fmac-filter-bench: technical details

The short version is in the [main README](../README.md). Paths below are from the repository root.

**Status:** all ten stages done; T1-T4 and T6-T10 run on the board on 2026-12-12, all pass. T5 (multimeter) was run on 2026-12-03.

## Summary
Real-time FIR filter on the STM32G474's FMAC hardware accelerator (NUCLEO-G474RE), with a
self-test bench that produces quantified, pass/fail results without an oscilloscope.
The on-chip DAC generates the test signal, a jumper loops it into the ADC, the FMAC filters it,
and a Python test bench on the PC drives the board over UART and checks it against a reference model.

## Block diagram
```
 TIM2 update ─► DAC2 CH1 (DMA, sine table) ─► PA6/D12 ──jumper──► PA0/A0 ─► ADC1 (TIM2 CH2, ½ sample later)
                                                                                   │ DMA, 2 × 32 samples
                                                         FMAC FIR (q15) ◄── (code − 2048)·16 in the DMA IRQ
                                                              │
 PC: test/run_tests.py ◄── LPUART1 / ST-LINK VCP (commands in, sample blocks out, CRC32) ◄─┘
```

## Simulator and offline checks
| Check | How | Result |
|---|---|---|
| FMAC numeric model | Fitted to ST's own FMAC reference outputs: FIR 5 taps clip on and off, IIR 7 + 6 taps | 0 mismatches in 508 + 508 + 506 outputs; truncating 7 or 9 bits instead of 8 fails (`test/test_offline.py`) |
| Protocol and bench | `run_tests.py --sim`: the firmware's `cmd.c` compiled for the PC with a simulated analog loop | all PASS except T6, which needs the board (**simulated**) |
| Analysis code | Injected gain, offset, noise and distortion in the simulator are recovered | DAC gain +0.298 % vs +0.300 % injected, SNR 63.62 vs 63.51 dB, THD -72.9 vs -72.6 dBc (**simulated**) |
| The bench can fail | Three deliberately broken simulator builds | 32-bit accumulator, reversed coefficients and one dropped sample are each caught |

The simulator runs a C copy of the filter maths, not the FMAC, so it cannot catch mistakes in how the FMAC is set up (see below).

## Requirements / tests (limits fixed before measuring, `docs/PLAN.md`)
| # | Test | Pass criterion |
|---|---|---|
| T1 | Bit-exact: PC vectors through the FMAC (`XFER`) vs `test/fmac_model.py` | 0 LSB on every vector |
| T2 | Real-time stream: captured FMAC input and output (`CAP`) vs the model | 0 LSB, 0 deadline misses |
| T3 | Frequency response, 100 Hz–20 kHz, vs `freqz` of the q15 taps | ≤ 1 dB in the passband, −6 dB point within ±5 % |
| T4 | ADC/DAC loopback, 1013 Hz tone | report SNR, SINAD, THD, SFDR, ENOB |
| T5 | DC accuracy vs a multimeter | report gain and offset errors |
| T6 | DWT cycles: FMAC vs CMSIS-DSP `arm_fir_q15`; 60 s stream | on-target model diff 0; 0 misses; report cycles/sample and CPU load |
| T7 | IIR: bit-exact, response vs `freqz`, impulse tail | 0 LSB; 1 dB / 5 %; tail ≤ 33 LSB |
| T8 | Stream in POLL vs DMA mode | 0 LSB, 0 misses, 0 timeouts; CPU load reported |
| T9 | Block LMS system identification | 0 LSB vs model; weights ≤ 8 LSB from plant; error ≤ −50 dB |
| T10 | Live DAC1 output code vs filtered sample (BYPASS, DC) | within 3 codes |

**What T3 does and does not show.** H(f) = Y(f)/X(f) uses the FMAC input and output from the same
capture, so the analog path cancels out. T3 shows that the right taps are loaded and that the
real-time chain loses no samples. It does not measure the DAC or ADC; T4 and T5 do that.

## Hardware
NUCLEO-G474RE, one jumper wire D12 (PA6, DAC2_OUT1) → A0 (PA0, ADC1_IN1), multimeter. No scope.
Pins are taken from ST's NUCLEO-G474RE example readmes. Check them against UM2505 before wiring.

## Build, flash, run
```
~/engineering-tools/stm32/build.sh build-ws FMAC_FIR_DMAToIT   # STM32CubeIDE 2.2.0 headless (Debug + Release)
tools/flash.sh                                                   # STM32_Programmer_CLI over the on-board ST-LINK
python3 test/run_tests.py --port /dev/ttyACM0                    # the bench (asks for multimeter readings in T5)
python3 test/run_tests.py --sim                                  # same bench against the host simulator (CI runs this)
python3 test/test_offline.py                                     # model and analysis checks, no board
python3 tools/design_filters.py                                  # regenerate the filter tables
```
First-time setup of the build workspace (once per clone):
`stm32cubeide -nosplash -application org.eclipse.cdt.managedbuilder.core.headlessbuild -data build-ws -import src/FMAC_FIR_DMAToIT/STM32CubeIDE -build FMAC_FIR_DMAToIT/Debug`

Python: `pip install -r requirements.txt`. The host simulator needs gcc and make.

## Layout
| Path | What |
|---|---|
| `src/FMAC_FIR_DMAToIT/` | ST's example plus the bench: `backend_target.c` (TIM2/DAC/ADC/DMA, stream, BENCH), `fmac_fir.c` (FMAC driver), `cmd.c` (protocol), `fir_model.c` (C model), `filter_taps.c` (generated) |
| `src/Drivers/` | HAL, CMSIS, BSP and CMSIS-DSP FIR sources from STM32CubeG4 V1.6.3, unmodified |
| `test/` | `fmac_model.py`, `analysis.py`, `bench_link.py`, `run_tests.py`, `test_offline.py`, `hostsim/`, `vectors/` |
| `tools/` | `design_filters.py`, `flash.sh` |
| `.github/workflows/` | `ci.yml` |
| `docs/` | `PLAN.md` (stages, pass criteria), `PROTOCOL.md`, `filters.json`, `results/` |

## Design
### Stage 1: bring-up
- Clock: HSI 16 MHz → PLL (/4 ×85 /2) → SYSCLK 170 MHz, voltage range 1 boost, 4 flash wait states (unchanged from ST).
- ST's FMAC self-test runs first at every boot: 5-tap FIR, 512 inputs, 508 outputs checked
  against ST's reference. The VCP prints `PASS: 508/508 ...`.
- Console: LPUART1 on PA2/PA3 (AF12), 115200 8N1 (ST BSP `COM1`, wired to the ST-LINK VCP).
- LED2 (PA5): 100 ms flash every 1 s from the main loop; a stopped flash means a hung main loop.
  Error: ST's 50 % blink.

### Stage 2: signal path
- **Sample clock**: TIM2 counts 3400 cycles of 170 MHz, so fs = 50 kHz exactly. Its update event
  (TRGO) moves the next table value into DAC2. Channel 2 in PWM mode 2 rises at count 1700 and
  triggers the ADC half a sample later, so the ADC never samples the DAC while it is changing.
  The ADC therefore sees the held DAC value, and the loop adds no sin(x)/x droop.
- **DAC**: DAC2 CH1 (DAC1 on this board is faulty, see Results), output buffer on, factory trim then self-calibration, circular DMA from a
  table of up to 4096 codes. A tone has exactly k cycles per table (coherent), so every capture
  can be analysed with a plain FFT, without a window.
- **ADC**: ADC1 IN1, 12 bit, sync clock HCLK/4 = 42.5 MHz (as in ST's 170 MHz G474 examples),
  47.5-cycle sampling, calibrated at start-up, circular DMA into 2 × 32 samples.
- **Filtering**: each half-buffer interrupt converts 32 samples to q1.15, (code − 2048)·16, and
  runs them through the FMAC. The FMAC is preloaded with P−1 zeros, so each input gives exactly
  one output. The CPU writes WDATA and reads RDATA, checking X1FULL/YEMPTY before each access as
  ST's HAL does, and keeps at most 8 samples in flight (fewer than either FMAC buffer holds).
- **Real-time check**: the DWT cycle counter times every DMA interrupt. Longer than one block
  (108 800 cycles) counts as a deadline miss.
- FMAC memory: B then A coefficients [0, P+Q), input [P+Q, 2P+Q+16), output Q+16 words. FIR: Q = 0, P ≤ 64.
- DMA1: Ch1/Ch2 ST's FMAC self-test, Ch3 ADC1 (very high priority), Ch4 DAC2.

### Stage 3: comms
Line protocol with CRC32 binary blocks, `docs/PROTOCOL.md`. `cmd.c` is portable C: the same file
builds into the firmware and into the host simulator.

### Stage 4: test bench
`test/run_tests.py` runs T1–T10, writes `results.md`, `results.json` and plots, and labels every
number BENCH-MEASURED or SIMULATED. Pass limits are in `docs/PLAN.md` and are not changed after a run.

### FMAC numeric model
Each q1.15 × q1.15 product (q2.30) is truncated by 8 bits, the products are summed, and the sum
is shifted down by 7 with the 2^R gain, then saturated (clip on) or wrapped (clip off). This was
fitted to ST's reference outputs, and it is the only variant that matches all of them. The
accumulator width (26 bits per RM0440) and the order of the B coefficients cannot be seen in ST's
data; T1 settles both on the board.

### Filters
Designed with `scipy.signal.firwin` (Hamming window), fs = 50 kHz, quantised to q1.15:
LPF 31 taps 5 kHz, HPF 31 taps 5 kHz, BPF 63 taps 4–8 kHz, and BYPASS (exact pass-through:
tap 0.5 with R = 1). Plot: `docs/results/design_filters.png` (design, not a measurement).

## Results
- Firmware size, Release (-Os): about 43 kB flash of 512 kB; about 40 kB RAM of 128 kB, mostly test buffers.
- ST's FMAC self-test passes at boot, 508/508 (`docs/results/board/`).
- **Bench-measured** (2026-12-12, Release build, `docs/results/bench_2026-12-12/results.md`):

| Test | Result |
|---|---|
| T1 | PASS: 0 LSB difference, 12 vector types × 8 filter setups |
| T2 | PASS: 0 LSB over 4096 streamed samples (LPF, BPF), 0 deadline misses |
| T3 | PASS: passband error 0.000 dB, -6 dB points within 0.02 % of the model |
| T4 | 1013 Hz, -0.66 dBFS: SNR 56.0 dB, THD -71.5 dBc, SFDR 74.6 dB, ENOB 9.0 bits (DAC + ADC together). Other runs of the same test gave ENOB 9.1 and 9.2 |
| T6 | PASS: 60 s stream, 0 misses. FMAC vs `arm_fir_q15`: 66.1 vs 251.4 cycles/sample at 31 taps (3.8×), 130.1 vs 475.7 at 63 taps (3.7×) |
| T7 | PASS: IIR bit-exact (4 filters), passband error 0.000 dB, largest limit cycle 9 LSB |
| T8 | PASS: polling and DMA both bit-exact with 0 misses. CPU load with DMA vs polling: LPF 1.68 vs 2.69 %, BPF 1.68 vs 4.58 %, IIR_LPF4 1.69 vs 1.64 % (no gain) |
| T9 | PASS: block LMS bit-exact, 8-tap system found to 3 LSB, error -65.9 dB. 363 cycles/sample with the FMAC, 616 CPU only |
| T10 | PASS: DAC1 CH2 output code within 0.4 codes of the filtered sample. Analog voltage and delay not measured |

- **T5** (2026-12-03, `docs/results/bench_t5/`): DAC to ADC loop gain error -0.14 %, offset +1.7 LSB. Against the multimeter:
  DAC gain -0.75 %, ADC gain +0.64 %, **limited by the meter**: VREF+ was read on the 3V3 pin with 10 mV resolution, and
  the two errors are nearly equal and opposite, which a reference reading about 0.7 % high would produce.

## What the board runs found
1. **IIR mode was never configured as IIR** (2026-12-12). `fmac_fir_restart()` always selected the FIR function and never
   loaded the A coefficients. The simulator uses its own C model, so it passed there. On the board T7 and the IIR part of
   T8 failed with errors up to 44,153 LSB. Fixed by selecting `FMAC_FUNC_IIR_DIRECT_FORM_1`, loading A after B and making
   room in FMAC memory. Failing run kept in `docs/results/board/iir_fir_mode_bug/`.
2. **A faulty DAC channel** (2026-12-03). T4 gave ENOB 2.8 and code 2048 read back as 1407. Two ADCs and a multimeter
   agreed on the wrong voltage while the DAC data register held the right code, and DAC2 was correct. DAC1 channel 1 on
   this board is faulty (cause unknown), so the bench uses DAC2. Record: `docs/results/board/dac1_fault_run/`.

## Known limitations
- DAC and ADC are on the same die, so some errors can be correlated. The multimeter DC test and the bit-exact test are the independent checks.
- DMA mode is optional and does not help every filter: for the short IIR it saves nothing.
- 115200 baud keeps a 4096-sample capture at about 1.4 s, so the full bench takes about 10 minutes.
- The live output (T10) is checked as a digital code only; its voltage and 1.28 ms delay were never measured.
- The CI workflow has no board; it runs the offline tests and the simulator.

## Credits
Firmware started from ST's `FMAC_FIR_DMAToIT` example for NUCLEO-G474RE
([STM32CubeG4](https://github.com/STMicroelectronics/STM32CubeG4), BSD-3-Clause). ST's license
headers are kept in files derived from it. Reference: ST AN5305 (FMAC). TIM/DAC/ADC set-up follows
ST's NUCLEO-G474RE DAC and ADC examples. `arm_fir_q15` comes from CMSIS-DSP V1.6.0 as shipped in
STM32CubeG4 (Apache-2.0). The IIR test vectors in `test/vectors/` are copied from ST's
`FMAC_IIR_ITToPolling` example (BSD-3-Clause).
Added in this project: the FMAC numeric model, the DAC test-tone path, ADC loopback, real-time
FMAC stream, UART command interface, host simulator, and the automated test bench.

## Possible next steps
- Adaptive filtering on the live stream instead of on sample blocks.
- A scope check of DMA timing and of the live output delay.
