# DAC1 fault record, not the project result
First board run (2026-12-02, Debug build, DAC1 on PA4/A2). T1, T2, T3 and T6 passed, but T4 is invalid
because DAC1 channel 1 is non-linear. `dac1_vs_dac2_A2_open.log`: DAC1 with nothing on A2, next to DAC2.
T6 cycle counts here are from the -O0 build; do not quote them.
