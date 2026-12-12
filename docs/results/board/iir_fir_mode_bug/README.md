# Failing run, 2026-12-12: IIR mode configured as FIR

`results.md` here is the first board run of T7 and T8. The IIR rows fail because `fmac_fir_restart()` always selected
the FMAC's FIR function and never loaded the feedback coefficients. Fixed in `fmac_fir.c`; the passing rerun is in
`../../bench_2026-12-12/`. Kept as evidence that the bench catches what the simulator cannot.
