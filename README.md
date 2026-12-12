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

## Where this is useful
Any product that has to clean up a sensor signal while its processor is busy with something else. For example, **watching a motor or pump for faults**: a vibration or current sensor gives a noisy signal, a filter keeps only the frequencies where a worn bearing shows up, and the processor is left free to judge the result and report it.

| Application | What the filter does | Which part of this project |
|---|---|---|
| Machine health monitoring | keeps the vibration frequencies that matter | band-pass filter |
| Sensor front ends (current, pressure, temperature) | removes high-pitched electrical noise | low-pass filter |
| Audio and voice pre-processing | removes rumble or hiss | high-pass and low-pass filters |
| Noise cancellation, system identification | learns an unknown path and adapts | block LMS adaptive filter |
| Power converters and motor control | runs the compensator, which is an IIR filter | IIR mode (see the limit below) |

These are places the technique fits; this project has not been tried in any of them. As built, it works on blocks of 32 samples, so a result arrives about 0.6 ms late (1.3 ms for the live output). That is fine for monitoring and audio, but **too slow for a fast control loop**, which would need the filter run one sample at a time.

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

## How it is set up
![STM32CubeMX pinout view showing the pins this project uses](docs/cubemx_view/pinout.png)

*Pins in use, shown in STM32CubeMX. This view comes from [`docs/cubemx_view/board_view.ioc`](docs/cubemx_view/board_view.ioc), which is **for reference only**: do not generate code from it.*

The project's working `.ioc` is ST's original example and configures just the clock, FMAC and its DMA. The timer, converters and serial port are set up by hand in [`backend_target.c`](src/FMAC_FIR_DMAToIT/Src/backend_target.c).

| Pin | Board label | Used for |
|---|---|---|
| PA6 | D12 | test signal out (DAC2) |
| PA0 | A0 | signal in (ADC1), wired to D12 |
| PA5 | D13, green LED | optional filtered output (DAC1), otherwise the heartbeat LED |
| PA2, PA3 | ST-Link USB | serial link to the laptop (LPUART1) |

| Setting | Value | Why it matters |
|---|---|---|
| Clock | 170 MHz from the 16 MHz internal oscillator (÷4, ×85, ÷2) | the chip's full speed |
| Sample rate | 50,000 per second (TIM2 counts 3400) | handles signals up to 25 kHz |
| DAC timing | updated by TIM2 | steady test tone |
| ADC | 12-bit, 42.5 MHz, 47.5-cycle sampling, half a sample after the DAC changes | never reads the signal while it is moving |
| Data movement | DMA, in two halves of 32 samples | the processor is not interrupted for every sample |
| Number format | 16-bit fixed point (q1.15) | what the FMAC works in |
| Serial | 115200 baud | commands and captured data, with a checksum |

### The filters
| Name | Type | Size | Keeps |
|---|---|---|---|
| `LPF` | FIR low-pass | 31 taps | below about 5 kHz |
| `HPF` | FIR high-pass | 31 taps | above about 5 kHz |
| `BPF` | FIR band-pass | 63 taps | 4 to 8 kHz |
| `IIR_LPF2`, `IIR_HPF2`, `IIR_LPF4` | IIR (Butterworth) | 2nd and 4th order | low or high frequencies, with less maths |

A **FIR** filter uses only past inputs; it is simple and always stable. An **IIR** filter also reuses its past outputs, so it needs far fewer steps for a sharp result but must be checked for stability.

## How "correct" is decided
The pass limits were written down before the board was tested.

| Test | What is checked |
|---|---|
| Exact match | the chip's output equals the laptop model, number for number |
| Real time | no sample is ever late or lost |
| Frequency response | within 1 dB of the design, cut-off within 5 % |
| Signal quality | noise and distortion of the signal loop (reported) |
| Speed | processor cycles against standard software |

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
