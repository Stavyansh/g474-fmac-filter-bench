# Filtering signals in hardware on an STM32

The **FMAC** is a small maths unit inside the STM32G474 chip. This project uses it to filter a live signal, and **proves it works without an oscilloscope**.

A filter keeps some frequencies and removes others, like the bass and treble knobs on a speaker. Doing that in software keeps the processor busy; the FMAC does the multiplying and adding itself.

![The filter working on the board: as the test tone rises, less of it gets through](docs/results/filter_working.gif)

This was captured from the board. Orange is the signal going in and blue is what comes out of a low-pass filter. Low tones pass through unchanged. As the pitch rises past about 5 kHz, the output shrinks to nearly nothing, and the measured dots follow the expected curve.

## How it works
```mermaid
flowchart LR
    A[DAC<br/>makes a test tone] -- one wire<br/>D12 to A0 --> B[ADC<br/>reads it back]
    B -- DMA --> C[FMAC<br/>filters it]
    C --> D[Laptop<br/>checks the result]
```

The board tests itself. It creates a tone, a single wire feeds it back into an input, and the FMAC filters what arrives. The laptop holds an exact copy of the chip's arithmetic, so a result only passes if it is **identical**, not just close. **DMA** moves the samples around without the processor handling each one.

## Results, measured on a NUCLEO-G474RE

![Cycles per sample and processor load](docs/results/performance.png)

- **Speed (left):** the FMAC needs about 3.7 times fewer processor cycles than ST and Arm's software filter.
- **Load (right):** with DMA the processor is busy only 1.7 % of the time. The short 4th-order IIR filter gains nothing from DMA.

| Question | Answer |
|---|---|
| Are the outputs right? | Identical to the model for all six filters (low-pass, high-pass and band-pass) |
| Does it keep up with 50,000 samples a second? | Yes, no late samples in 60 seconds |
| Can it learn an unknown system? | Yes, and 1.7 times faster with the FMAC than without |
| How clean is the signal? | About 9 bits of effective accuracy (output and input together) |

Graphs for every filter and the full table are in the [board results](docs/results/bench_2026-12-12/results.md).

## Where it could be used
One example is **watching a motor or pump for wear**. A vibration sensor gives a noisy signal, a band-pass filter keeps only the frequencies where a worn bearing shows up, and the processor is free to judge the result and raise a warning. The same idea cleans up sensor readings or removes hiss from audio.

These are uses the technique fits, not things tried here. The filter works on 32 samples at a time, so results arrive about 0.6 ms late: fine for monitoring and audio, **too slow for fast motor control**.

## How it is set up
| Pin | Label | Job |
|---|---|---|
| PA6 | D12 | test tone out |
| PA0 | A0 | signal in |
| PA5 | green LED | filtered output (optional) |
| PA2, PA3 | ST-Link USB | serial link to the laptop, 115200 baud |

The chip runs at **170 MHz** and takes **50,000 samples a second** with its 12-bit converters.

<details>
<summary>Show the STM32CubeMX pin view</summary>

![STM32CubeMX pinout view of the pins used](docs/cubemx_view/pinout.png)

This [view](docs/cubemx_view/board_view.ioc) is for reference only; do not generate code from it. The working `.ioc` sets up the clock, FMAC and DMA, and everything else is set in [code](src/FMAC_FIR_DMAToIT/Src/backend_target.c).

</details>

## Bugs the tests caught
| Bug | How it showed | Fix |
|---|---|---|
| IIR mode was really running as the other filter type | passed in simulation, **failed on the chip** ([run](docs/results/board/iir_fir_mode_bug/)) | configured correctly |
| One DAC output on my board is faulty | wrong values, confirmed with a multimeter | use the other output |

## Run it
NUCLEO-G474RE, one jumper wire **D12 to A0**, STM32CubeIDE and Python 3.

```bash
pip install -r requirements.txt
stm32cubeide -nosplash -application org.eclipse.cdt.managedbuilder.core.headlessbuild \
  -data build-ws -import src/FMAC_FIR_DMAToIT/STM32CubeIDE -build FMAC_FIR_DMAToIT/Release
tools/flash.sh Release
python3 test/run_tests.py --port /dev/ttyACM0   # about 10 minutes
python3 test/run_tests.py --sim                 # no board needed
```

## More
[Technical details](docs/TECHNICAL.md) · [Test plan and pass limits](docs/PLAN.md) · [Serial protocol](docs/PROTOCOL.md)

## Credits and licence
Built on ST's `FMAC_FIR_DMAToIT` example ([STM32CubeG4](https://github.com/STMicroelectronics/STM32CubeG4), BSD-3-Clause); `arm_fir_q15` from CMSIS-DSP (Apache-2.0); IIR test vectors from ST. Those files keep their own licences. The code added here is [MIT](LICENSE).
