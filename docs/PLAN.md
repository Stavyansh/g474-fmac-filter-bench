# Plan and pass criteria (decided 2026-11-27, test protocol fixed 2026-11-28)

A real-time filter on the STM32G474 FMAC with results that can be checked without an oscilloscope. Base: ST's
`FMAC_FIR_DMAToIT` example (BSD-3).

## Stages
1. **Bring-up** _(2026-11-27: imported, builds 0 errors / 0 warnings, Debug and Release.
   2026-12-02: Debug build flashed and verified on the NUCLEO-G474RE; self-test PASS 508/508 on the VCP,
   log in `docs/results/board/`. LED blink seen.)_:
   ST example in `src/`, VCP printf on LPUART1 (PA2/PA3, ST BSP COM1), LED heartbeat.
2. **Signal path** _(2026-11-28: written, built-only)_: TIM2 at fs = 50 kHz (170 MHz / 3400).
   TIM2 update triggers DAC2 CH1 (DMA, circular table) on PA6 = D12. TIM2 CH2 (PWM mode 2) triggers
   ADC1 IN1 on PA0 = A0 half a sample later. Jumper D12 → A0. ADC DMA ping-pong (2 × 32 samples);
   each block is converted to q15 and filtered by the FMAC in the DMA interrupt. Pins taken from
   ST's NUCLEO-G474RE example readmes (see `backend_target.c`), not from memory.
3. **Comms** _(2026-11-28: written, built-only; tested on the host simulator)_: line protocol over the
   ST-LINK VCP, binary blocks with CRC32. Spec: `docs/PROTOCOL.md`.
4. **Test bench** _(2026-11-28: written; runs end to end against the host simulator)_:
   `test/run_tests.py`, tests T1–T6 below, plots and a pass/fail table in `docs/results/<run>/`.
5. **Docs** _(2026-11-28: README, PROTOCOL.md, this plan)_.

6. **DMA mode** _(2026-12-09: written, built-only; protocol and bench tested on the simulator, which does not model DMA)_:
   `MODE DMA` makes the stream use FMAC input DMA (DMA1 Ch2, from ST's MSP) and output DMA (DMA1 Ch5, set up in
   `fmac_fir.c`). The ADC interrupt only converts a block and starts the input DMA; the output DMA-complete
   callback (`be_dma_output_ready`) captures the block and re-arms the next output buffer. XFER and BENCH stay on
   the CPU path. `STAT` cyc_avg/cyc_max in DMA mode add up the three ISRs (ADC DMA, FMAC input DMA, FMAC output DMA), all
   at the same NVIC preemption level so they never nest.
7. **CI** _(2026-12-09)_: `.github/workflows/ci.yml` runs `test_offline.py`, builds the host simulator with `-Werror`
   and runs `run_tests.py --sim` on every push. 
8. **IIR mode** _(2026-12-09: written, built-only; bit-exact against the Python model on the simulator)_:
   `IIR` / `GETIIR` commands and three built-in Butterworth filters (`IIR_LPF2`, `IIR_HPF2`, `IIR_LPF4`), direct form 1
   with the same per-product truncation as the FIR (the model was already fitted to ST's IIR vectors).
9. **Adaptive filter (block LMS)** _(2026-12-09: written, built-only; C and Python bit-exact on the simulator)_:
   the FMAC filters, the CPU does the error, the gradient and the weight update, then the new weights go into the FMAC
   before the next block of 32 (`Inc/lms.h` has the exact arithmetic). `LMS <n> <taps> <shift> <FMAC|CPU>` takes x and d
   from the PC. The FMAC has no adaptation hardware: only the filtering is offloaded, the update stays on the CPU.

10. **Live filtered output** _(2026-12-09: written, built-only; conversion logic simulated)_: `OUT ON` plays the filtered
    stream on DAC1 CH2 (PA5, which is LED2, so the heartbeat stops while it is on). Same TIM2 update as the ADC;
    2 x 32 circular DMA ring (DMA1 Ch6); block k goes into half k&1 and the DAC starts on half 0 from inside the first
    block, so output delay is 2 blocks = 1.28 ms. DAC1 is initialised only when OUT is switched on. Code =
    `(y >> 4) + 2048`, clamped, the inverse of the input conversion. Works in POLL and DMA mode.

## FMAC numeric model (found 2026-11-28, before any test was written)
`test/fmac_model.py` and `Src/fir_model.c`. Fitted to ST's own FMAC reference outputs (FIR, clip on
and off; IIR): each q2.30 product truncated by 8 bits, summed, shifted down by 7 with gain 2^R.
0 mismatches in 508 + 508 + 506 outputs, and no other shift fits. Open points the hardware decides
(T1): accumulator width (26 bits assumed, from RM0440) and the order of the B coefficients
(natural order assumed; ST's B vectors are symmetric, but their asymmetric A vector fits only
natural order).

## Test protocol and pass criteria (fixed 2026-11-28, before any hardware result)
Limits are not loosened after results are seen. A failure is reported with its root cause.

| # | Test | Method | Pass |
|---|---|---|---|
| T1 | Bit-exact FMAC | `XFER`: 12 vector types (random full and ¼ scale, impulses, steps, ±full-scale square, sine sweep) through LPF, HPF, BPF, BYPASS, an asymmetric 8-tap probe (r = 0 and r = 3) and an overflow probe (64 × 32767) with clip on and with clip off. Only clip on can show the accumulator width. Compare with `fmac_model.fir` from zero state. | max \|FMAC − model\| = **0 LSB** on every vector (tightened from the ≤ 1 LSB draft, since the model is exact on ST's data). If not 0, report which variant matches (coefficient order, accumulator width 24–32 bits). |
| T2 | Real-time stream is gap-free | `CAP 4096` while a tone plays, LPF and BPF. Compare y[P−1:] with the model run on the captured x. | 0 LSB difference and 0 deadline misses during the capture. A dropped or repeated sample anywhere would break the match. |
| T3 | Frequency response | 40 log-spaced tones 100 Hz–20 kHz plus 7 tones within ±15 % of each model −6 dB point (so interpolation between sweep points does not dominate the cutoff error), all snapped to fs/2000 = 25 Hz bins; 4000-sample captures; H = Y(f)/X(f) from the same capture. Model: `freqz` of the q15 taps. | **≤ 1 dB** from the model wherever the model gain ≥ −3 dB; measured −6 dB frequency within **±5 %** of the model's −6 dB frequency. Stopband: report only. |
| T4 | ADC/DAC loopback quality | 1013 Hz tone (83 cycles in 4096 samples), −0.65 dBFS, raw ADC samples. | Report SNR, SINAD, THD (2nd–5th), SFDR, ENOB. Compare with the datasheet values (look them up; do not quote from memory). |
| T5 | DC accuracy | DAC codes 256, 1024, 2048, 3072, 3840. Multimeter on PA6 and on VREF+, mean of 4096 ADC samples. | Report DAC and ADC gain error (%) and offset (LSB, mV), and the fit residual. |
| T6 | Throughput and real time | `BENCH 1024` for LPF (31 taps) and BPF (63 taps); `STAT` after 60 s of streaming. | On-target model cross-check: max \|FMAC − fir_model.c\| = **0**. Stream: **0** deadline misses and **0** FMAC timeouts in 60 s. Report cycles/sample (FMAC, CMSIS-DSP `arm_fir_q15`, C model) and CPU load. |

**Simulator self-check** (verifies the analysis code, not the hardware): with `--sim`, the bench
compares what it measures with the parameters injected into the simulated analog loop. Gain errors
within 0.05 % (absolute), offsets within 1 LSB, SNR within 0.5 dB and THD within 1 dB of the values
expected from the injected noise and non-linearity. T1–T3 must also pass on the simulator.

## Tests added 2026-12-09 (limits fixed before any board run)

| # | Test | Method | Pass |
|---|---|---|---|
| T7 | IIR mode | `XFER` of the 12 T1 vectors (512 samples) through `IIR_LPF2`, `IIR_HPF2`, `IIR_LPF4` and an asymmetric probe (fixes the order of A); tones 100 Hz-20 kHz plus 7 around each model -6 dB point; a full-scale impulse then silence | 0 LSB vs `fmac_model.iir`; passband (model >= -3 dB) within 1 dB of `freqz` of the q15 coefficients and -6 dB points within 5 %; last 256 samples of the impulse response <= 33 LSB (-60 dBFS) |
| T8 | DMA stream | For LPF, BPF, IIR_LPF4 in `POLL` and `DMA`: `CAP 4096` vs the model; then 20 s of streaming | 0 LSB, 0 deadline misses, 0 FMAC timeouts in both modes. CPU load (all ISRs / budget) is reported for both, with the DMA/POLL ratio; no pass limit on it |
| T9 | Block LMS | Plant = 8 taps, x = random +-1/4 FS (4096 samples), d = plant(x) through the FMAC model, 8 taps, shift 18, engines FMAC and CPU | e and final weights 0 LSB vs `fmac_model.lms`; weights within 8 LSB of the plant; error power in the last 1024 samples <= -50 dB of d. Cycles/sample (total and filter part) are reported for both engines |

| T10 | Live DAC output | `OUT ON`, BYPASS, DC input codes 512, 1024, 2048, 3072, 3584; mean of 64 `OUTCODE` reads (DAC1 DOR2 on the board) vs mean of the filtered samples | within 3 codes. Analog voltage on PA5 (multimeter) and latency (scope) are not tested; both are listed as open |

**Deviation, T7 (2026-12-09):** the first draft limit for the impulse-response tail was 4 LSB, a guess. The first simulator
run showed truncation limit cycles of 5 LSB (`IIR_HPF2`) and 9 LSB (`IIR_LPF4`), which the bit-exact model predicts the FMAC
will show too. The limit became the stability bound above (33 LSB) and the amplitude is reported. This was changed after
seeing a result; the first run's numbers are in this note. T8 and T9 limits were set from the model before any run.

**What the simulator cannot show:** T8's DMA path (the simulator has no DMA, so its T8 only exercises the protocol and the bench)
and every cycle count. T7 and T9 on the simulator test the C code against the Python model, not the FMAC.

## Change on 2026-12-03: DAC1 → DAC2
The first board run showed that DAC1 channel 1 (PA4) on this board is faulty (evidence in the README and
`docs/results/board/dac1_fault_run/`). The test signal moved to DAC2 (PA6 = D12). Same trigger, DMA channel
and settings; test methods and limits unchanged. T1–T4 and T6 were rerun in full on the new Release build.
T5 was run the same day. Deviation: VREF+ was measured on the 3V3 pin, not AREF, with 10 mV resolution.

## Running it on the board
1. Flash: `tools/flash.sh Release`. Expect `PASS: 508/508 ...` then `READY ...` on the serial port.
2. Wire one jumper D12 (PA6) to A0 (PA0).
3. `python3 test/run_tests.py --port /dev/ttyACM0` (T5 asks for multimeter readings).

## Board run of 2026-12-12
T1-T4 and T6-T10 run on the board. First run: T7 and the IIR part of T8 failed, because the driver never configured
the FMAC for IIR. Fixed in `fmac_fir.c`; limits unchanged; full rerun all PASS. Stages 6-10 are therefore
bench-measured (stage 7, CI, runs without a board). Failing run: `results/board/iir_fir_mode_bug/`.
