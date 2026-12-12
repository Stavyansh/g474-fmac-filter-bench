# Filtering signals in hardware on an STM32

The **FMAC** is a small maths unit inside the STM32G474 chip. This project makes it filter a live signal, and **proves it works without an oscilloscope**.

![The filter working on the board: as the test tone rises, less of it gets through](docs/results/filter_working.gif)

*Captured from the board: orange goes in, blue comes out.*

## How it works
```mermaid
flowchart LR
    A[DAC<br/>makes a test tone] -- one wire<br/>D12 to A0 --> B[ADC<br/>reads it back]
    B -- DMA --> C[FMAC<br/>filters it]
    C --> D[Laptop<br/>compares with an exact<br/>copy of the maths]
    D --> E{Identical?}
    E -- yes --> P([PASS])
    E -- no --> F([FAIL])
```

## Results, measured on a NUCLEO-G474RE

![Cycles per sample and processor load](docs/results/performance.png)

### Six filters, each following its design
![Measured frequency response of all six filters](docs/results/filters.png)

### It can also learn
The adaptive filter is given an unknown system and finds its eight values by itself; the error shrinks to almost nothing.

![Adaptive filter weights settling and error falling](docs/results/lms_learning.png)

| Exact match with the model | Late samples in 60 s | Signal quality | Test groups passed |
|:---:|:---:|:---:|:---:|
| **0** differences | **0** | **9** effective bits | **9 of 9**, plus the meter test |

[Full results table](docs/results/bench_2026-12-12/results.md)

## Where it could be used
```mermaid
flowchart LR
    M((Motor or pump)) --> S[Vibration<br/>sensor] --> F[FMAC<br/>band-pass filter] --> C[Processor, free to<br/>judge the result] --> W([Warn: bearing wearing out])
```

Also: cleaning up sensor readings, removing audio rumble or hiss, noise cancellation. These are fits for the technique, not things tried here. It processes 32 samples at a time (about 0.6 ms late), which suits monitoring and audio, **not fast motor control**.

## How it is set up
![STM32CubeMX pinout view of the pins used](docs/cubemx_view/pinout.png)

*[Reference view](docs/cubemx_view/board_view.ioc) only; do not generate code from it. The working `.ioc` sets up the clock, FMAC and DMA, and the rest is set in [code](src/FMAC_FIR_DMAToIT/Src/backend_target.c).*

| Pin | Label | Job |
|---|---|---|
| PA6 | D12 | test tone out |
| PA0 | A0 | signal in |
| PA5 | green LED | filtered output (optional) |
| PA2, PA3 | ST-Link USB | serial link, 115200 baud |

**170 MHz** clock · **50,000** samples per second · **12-bit** ADC and DAC · **16-bit** fixed-point maths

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
