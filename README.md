# Filtering signals in hardware on an STM32

This project uses the **FMAC**, a small maths unit inside the STM32G474 chip, to filter a signal as it arrives, and then **proves it works without an oscilloscope**.

![The filter working on the board: as the test tone rises, less of it gets through](docs/results/filter_working.gif)

*Captured from the board. Orange is the signal going in, blue is what comes out of the filter. As the pitch rises past about 5 kHz, the filter removes it, and the measured dots follow the expected curve.*

## What is a filter?
A filter keeps some frequencies and removes others, like the bass and treble knobs on a speaker. Doing it in software keeps the processor busy. The FMAC does the multiplying and adding itself.

## How it tests itself
The board makes its own test signal, a wire feeds it back in, and the board filters it:

```
 board makes a signal (DAC) ──one wire──► board measures it (ADC) ──► FMAC filters it
                                                                          │
                              laptop compares with what the answer should be
```

The laptop has an exact copy of the chip's arithmetic, so "correct" means **identical to the last digit**, not just close.

## Results (measured on a NUCLEO-G474RE)
| Question | Answer |
|---|---|
| Are the filtered numbers exactly right? | Yes, not one digit different, for both filter types (FIR and IIR) |
| Does it keep up with 50,000 samples a second? | Yes, no sample was late in a 60 second run |
| Is the FMAC faster than good software? | About 3.7 times fewer processor cycles |
| Does moving data automatically (DMA) help? | Processor load for the longest filter fell from 4.6 % to 1.7 % |
| Can it learn an unknown system? (adaptive filter) | Yes, and 1.7 times faster with the FMAC than without |
| How clean is the signal in and out? | About 9 bits of effective accuracy, DAC and ADC together |

Every number above comes from [the board run of 12 December](docs/results/bench_2026-12-12/results.md).

## Two bugs the tests caught
- **The IIR filter was silently running as the wrong filter type.** It passed on the computer simulation and failed badly on the real chip. Fixed, and the failing run is [kept](docs/results/board/iir_fir_mode_bug/).
- **One output of my board is faulty.** The test numbers looked wrong, a multimeter agreed, and the other output was fine, so the project uses the other one.

## Run it
You need a NUCLEO-G474RE, one jumper wire from **D12 to A0**, STM32CubeIDE and Python 3.

```bash
pip install -r requirements.txt
# build (first time also imports the project)
stm32cubeide -nosplash -application org.eclipse.cdt.managedbuilder.core.headlessbuild \
  -data build-ws -import src/FMAC_FIR_DMAToIT/STM32CubeIDE -build FMAC_FIR_DMAToIT/Release
tools/flash.sh Release
python3 test/run_tests.py --port /dev/ttyACM0   # about 10 minutes; also asks for multimeter readings
```

No board? `python3 test/run_tests.py --sim` runs the tests against a simulator.

`python3 tools/animate.py --port /dev/ttyACM0` recaptures the signals and redraws the animation above.

## What is where
| Folder | Contents |
|---|---|
| `src/` | The firmware, built on ST's example, plus ST's drivers |
| `test/` | The laptop test bench and the simulator |
| `tools/` | Filter design and flashing scripts |
| `docs/` | [Technical details](docs/TECHNICAL.md), [test plan and limits](docs/PLAN.md), [serial protocol](docs/PROTOCOL.md), results |

## Credits and licence
The firmware started from ST's `FMAC_FIR_DMAToIT` example ([STM32CubeG4](https://github.com/STMicroelectronics/STM32CubeG4), BSD-3-Clause); `arm_fir_q15` is from CMSIS-DSP (Apache-2.0); the IIR test vectors come from ST's FMAC example. The files from ST and Arm keep their own licences. The code added here is under the [MIT licence](LICENSE).
