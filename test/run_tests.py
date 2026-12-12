#!/usr/bin/env python3
"""Automated test bench for g474-fmac-filter-bench: tests T1-T10 of docs/PLAN.md.

  Board:      python3 test/run_tests.py --port /dev/ttyACM0 [--dmm dmm.csv]
  Simulator:  python3 test/run_tests.py --sim

Writes docs/results/<bench|sim>/results.json, results.md and plots. Every number and plot is
labelled BENCH-MEASURED (board) or SIMULATED (host simulator). Pass limits come from PLAN.md
and are fixed; do not edit them to make a run pass.

dmm.csv (optional, for T5 on the board):   vref,3.2987
                                            256,0.2071
                                            ...one line per DAC code in T5_CODES
Without it, T5 asks for the readings when run from a terminal.
"""
import argparse
import datetime
import json
import os
import pathlib
import subprocess
import sys
import time

import numpy as np
from scipy import signal

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))
import analysis  # noqa: E402
import fmac_model as fm  # noqa: E402
from bench_link import Bench, BenchError  # noqa: E402

# Simulated analog loop: arbitrary stimuli for checking the analysis code (not datasheet values)
SIM = dict(dac_gain=0.003, dac_offset=2.5, adc_gain=-0.002, adc_offset=-1.5,
           hd2=1.0, hd3=0.5, noise=0.8, seed=1)
SIM_VREF = 3.300

# Conversion formulas as RM0440 gives them (DAC: V = VREF+ * DOR / 4096;
# ADC: V = VREF+ * data / 4095). Confirm against the reference manual before the board run.
DAC_FULL_SCALE = 4096.0
ADC_FULL_SCALE = 4095.0

T3_LEN = 2000            # DAC table length: tones on a 25 Hz grid
T3_CAP = 4000            # capture = two table periods
T3_AMP = 1200            # DAC codes (about 0.59 FS), headroom for the HPF's gain
T4_K, T4_LEN, T4_AMP = 83, 4096, 1900
T5_CODES = [256, 1024, 2048, 3072, 3840]
LIMITS = dict(t3_passband_db=1.0, t3_cutoff_pct=5.0)


class Run:
    def __init__(self, bench, sim, out):
        self.b = bench
        self.sim = sim
        self.label = "SIMULATED" if sim else "BENCH-MEASURED"
        self.out = out
        self.rows = []
        self.data = {}
        self.filters = {f["name"]: f for f in json.loads((ROOT / "docs/filters.json").read_text())["filters"]}
        self.fs = bench.info["fs"]

    def row(self, test, item, value, limit="", passed=None):
        self.rows.append(dict(test=test, item=item, value=value, limit=limit, passed=passed))
        mark = "" if passed is None else ("PASS" if passed else "FAIL")
        print(f"  {test:3s} {item:46s} {str(value):>28s} {limit:>16s} {mark}")

    def title(self, text):
        return f"{self.label}: {text}"

    def device_taps(self):
        t = self.b.get_taps()
        return np.array(t["taps"]), t["r"], t["clip"]


# ------------------------------------------------------------------ T1
def t1_vectors(n=1024):
    rng = np.random.default_rng(2026)
    z = np.zeros(n, np.int64)
    v = {}
    v["random_full"] = rng.integers(-32768, 32768, n)
    v["random_quarter"] = rng.integers(-8192, 8192, n)
    v["small"] = rng.integers(-16, 16, n)
    v["impulse_pos"] = z.copy(); v["impulse_pos"][0] = 32767
    v["impulse_neg"] = z.copy(); v["impulse_neg"][100] = -32768
    v["step_pos"] = z.copy(); v["step_pos"][10:] = 32767
    v["step_neg"] = z.copy(); v["step_neg"][10:] = -32768
    v["square7"] = np.where((np.arange(n) // 7) % 2 == 0, 32767, -32768)
    v["alternate"] = np.where(np.arange(n) % 2 == 0, 32767, -32768)
    v["all_max"] = np.full(n, 32767)
    v["all_min"] = np.full(n, -32768)
    t = np.arange(n) / n
    v["chirp"] = np.round(30000 * np.sin(2 * np.pi * (5 * t + 200 * t * t))).astype(np.int64)
    return v


ASYM = [20000, -12000, 7000, 0, -3000, 1500, 600, -50]   # asymmetric: fixes the coefficient order


def t1(run):
    print("T1 bit-exact FMAC vs model (XFER)")
    probes = [("LPF", None), ("HPF", None), ("BPF", None), ("BYPASS", None),
              ("ASYM", (ASYM, 0, 1)), ("ASYM_R3", ([v // 8 for v in ASYM], 3, 1)),
              # 64 x 32767 overflows a 26-bit accumulator. Only clip=1 can show the accumulator
              # width (clip=0 keeps bits 7..22, the same for any width), so both are run.
              ("OVF_CLIPON", ([32767] * 64, 0, 1)), ("OVF_CLIPOFF", ([32767] * 64, 0, 0))]
    vecs = t1_vectors()
    overall = 0
    detail = {}
    for name, custom in probes:
        if custom is None:
            run.b.set_filter(name)
        else:
            run.b.set_taps(custom[0], r=custom[1], clip=custom[2])
        taps, r, clip = run.device_taps()
        if custom is None:
            assert list(taps) == run.filters[name]["taps"], f"{name}: device taps differ from docs/filters.json"
        worst = 0
        got = {}
        for vn, x in vecs.items():
            y = run.b.xfer(x)
            got[vn] = (x, y)
            worst = max(worst, int(np.abs(y - fm.fir(x, taps, r=r, clip=bool(clip))).max()))
        variant = "default model"
        if worst != 0:
            fits = {}
            for rev in (False, True):
                for acc in (24, 25, 26, 27, 28, 32, 40):
                    if all(np.array_equal(y, fm.fir(x, taps, r=r, clip=bool(clip), acc_bits=acc,
                                                    reverse_coeffs=rev)) for x, y in got.values()):
                        fits.setdefault(rev, []).append(acc)
            variant = "; ".join(f"fits with reverse_coeffs={rev}, acc_bits in {accs}"
                                for rev, accs in fits.items()) or "no model variant fits"
        detail[name] = dict(max_diff=worst, variant=variant, taps=len(taps), r=r, clip=clip)
        overall = max(overall, worst)
        run.row("T1", f"{name} ({len(taps)} taps, r={r}, clip={clip}), {len(vecs)} vectors",
                f"max diff {worst} LSB", "0 LSB", worst == 0)
        if worst != 0:
            run.row("T1", f"  {name} diagnosis", variant)
    run.data["T1"] = detail
    run.b.set_filter("LPF")
    return overall == 0


# ------------------------------------------------------------------ T2
def t2(run):
    print("T2 real-time stream is gap-free (CAP vs model)")
    ok_all = True
    run.data["T2"] = {}
    for name in ("LPF", "BPF"):
        run.b.set_filter(name)
        taps, r, clip = run.device_taps()
        run.b.tone(45, 2000, 1500)
        x, y, miss = run.b.capture(4096, skip=8)
        ref = fm.fir_valid(x, taps, r=r, clip=bool(clip))
        d = int(np.abs(y[len(taps) - 1:] - ref).max())
        ok = (d == 0) and (miss == 0)
        ok_all &= ok
        run.data["T2"][name] = dict(max_diff=d, miss=miss, n=len(x))
        run.row("T2", f"{name}: 4096 streamed samples vs model", f"diff {d} LSB, {miss} misses",
                "0 LSB, 0 misses", ok)
    run.b.set_filter("LPF")
    return ok_all


# ------------------------------------------------------------------ T3
def model_response(taps, r, freqs, fs):
    _, h = signal.freqz(np.asarray(taps, float) * 2.0 ** r / 32768.0, worN=np.asarray(freqs, float), fs=fs)
    return h


def model_crossings(taps, r, fs, level=-6.0):
    f = np.linspace(10, fs / 2 - 10, 20000)
    g = 20 * np.log10(np.maximum(np.abs(model_response(taps, r, f, fs)), 1e-12))
    return analysis.crossing(f, g, level, True), analysis.crossing(f, g, level, False)


def t3(run):
    print("T3 frequency response vs freqz of the q15 taps")
    fs = run.fs
    ok_all = True
    run.data["T3"] = {}
    for name in ("LPF", "HPF", "BPF"):
        run.b.set_filter(name)
        taps, r, _ = run.device_taps()
        rise, fall = model_crossings(taps, r, fs)
        freqs = list(np.logspace(np.log10(100), np.log10(20000), 40))
        for fc in rise + fall:
            freqs += list(np.linspace(0.85 * fc, 1.15 * fc, 7))
        ks = sorted({max(1, int(round(f * T3_LEN / fs))) for f in freqs})
        f_meas, h_meas, loop = [], [], []
        for k in ks:
            f = run.b.tone(k, T3_LEN, T3_AMP)
            x, y, miss = run.b.capture(T3_CAP, skip=8)
            kk = k * T3_CAP // T3_LEN
            hx, hy = analysis.bin_phasor(x, kk), analysis.bin_phasor(y, kk)
            f_meas.append(f)
            h_meas.append(hy / hx)
            loop.append(abs(hx) / (T3_AMP * 16.0))
        f_meas = np.array(f_meas)
        h_meas = np.array(h_meas)
        h_mod = model_response(taps, r, f_meas, fs)
        g_meas = 20 * np.log10(np.maximum(np.abs(h_meas), 1e-12))
        g_mod = 20 * np.log10(np.maximum(np.abs(h_mod), 1e-12))
        pb = g_mod >= -3.0
        pb_err = float(np.abs(g_meas[pb] - g_mod[pb]).max())
        m_rise = analysis.crossing(f_meas, g_meas, -6.0, True)
        m_fall = analysis.crossing(f_meas, g_meas, -6.0, False)
        cut_errs = []
        for model_list, meas_list in ((rise, m_rise), (fall, m_fall)):
            for fc in model_list:
                if meas_list:
                    nearest = min(meas_list, key=lambda v: abs(v - fc))
                    cut_errs.append((fc, nearest, 100.0 * (nearest - fc) / fc))
                else:
                    cut_errs.append((fc, None, float("inf")))
        ok_pb = pb_err <= LIMITS["t3_passband_db"]
        ok_cut = all(abs(e[2]) <= LIMITS["t3_cutoff_pct"] for e in cut_errs)
        ok_all &= ok_pb and ok_cut
        stop = g_mod < -40.0
        run.data["T3"][name] = dict(
            freqs_hz=f_meas.tolist(), gain_meas_db=g_meas.tolist(), gain_model_db=g_mod.tolist(),
            phase_err_deg=np.degrees(np.angle(h_meas / h_mod)).tolist(),
            loop_gain=loop, passband_err_db=pb_err, cutoffs=cut_errs,
            stopband_meas_max_db=float(g_meas[stop].max()) if stop.any() else None)
        run.row("T3", f"{name}: passband error ({pb.sum()} points)", f"{pb_err:.3f} dB",
                f"<= {LIMITS['t3_passband_db']} dB", ok_pb)
        for fc, fm_, e in cut_errs:
            run.row("T3", f"{name}: -6 dB at model {fc:.0f} Hz",
                    "not found" if fm_ is None else f"{fm_:.0f} Hz ({e:+.2f} %)",
                    f"+/- {LIMITS['t3_cutoff_pct']} %", abs(e) <= LIMITS["t3_cutoff_pct"])
        if stop.any():
            run.row("T3", f"{name}: worst measured gain where model < -40 dB",
                    f"{g_meas[stop].max():.1f} dB", "report")
        run.row("T3", f"{name}: DAC->ADC loop gain, min..max", f"{min(loop):.4f}..{max(loop):.4f}", "report")

        fig, (a1, a2) = plt.subplots(2, 1, figsize=(8, 6.5), sharex=True,
                                     gridspec_kw=dict(height_ratios=[3, 1]))
        ff = np.logspace(np.log10(50), np.log10(fs / 2), 2000)
        a1.semilogx(ff, 20 * np.log10(np.maximum(np.abs(model_response(taps, r, ff, fs)), 1e-9)),
                    label="model: freqz of the q15 taps")
        a1.semilogx(f_meas, g_meas, "o", ms=4, label="measured: Y(f)/X(f)")
        a1.axhline(-6, color="gray", lw=0.6, ls=":")
        a1.set_ylim(-100, 5)
        a1.set_ylabel("Gain (dB)")
        a1.set_title(run.title(f"T3 {name} frequency response ({len(taps)} taps, fs {fs} Hz)"))
        a1.grid(True, which="both", alpha=0.3)
        a1.legend()
        a2.semilogx(f_meas[pb], g_meas[pb] - g_mod[pb], "o", ms=4)
        a2.axhline(1, color="r", lw=0.8)
        a2.axhline(-1, color="r", lw=0.8)
        a2.set_ylabel("Passband\nerror (dB)")
        a2.set_xlabel("Frequency (Hz)")
        a2.grid(True, which="both", alpha=0.3)
        fig.tight_layout()
        fig.savefig(run.out / f"t3_{name.lower()}.png", dpi=120)
        plt.close(fig)
    run.b.set_filter("LPF")
    return ok_all


# ------------------------------------------------------------------ T4
def expected_sim_tone():
    a_u = T4_AMP * (1 + SIM["dac_gain"]) / 2048.0
    noise = SIM["noise"] ** 2 + 2.0 / 12.0           # analog noise + ADC and DAC-table rounding
    ps = (T4_AMP * (1 + SIM["dac_gain"]) * (1 + SIM["adc_gain"])) ** 2 / 2
    h2 = SIM["hd2"] * a_u ** 2 / 2
    h3 = SIM["hd3"] * a_u ** 3 / 4
    return 10 * np.log10(ps / noise), 20 * np.log10(np.hypot(h2, h3) / np.sqrt(2 * ps))


def t4(run):
    print("T4 ADC/DAC loopback quality (raw ADC samples)")
    run.b.set_filter("BYPASS")
    f = run.b.tone(T4_K, T4_LEN, T4_AMP)
    x, _, _ = run.b.capture(T4_LEN, skip=8)
    codes = x / 16.0 + 2048.0
    m = analysis.tone_metrics(codes, T4_K, 2048.0)
    run.data["T4"] = dict(freq_hz=f, **{k: float(v) for k, v in m.items()})
    run.row("T4", f"tone {f:.1f} Hz, level", f"{m['dbfs']:.2f} dBFS", "report")
    for key, unit in (("snr_db", "dB"), ("sinad_db", "dB"), ("thd_db", "dBc"), ("sfdr_db", "dB"), ("enob", "bits")):
        run.row("T4", key.replace("_db", "").upper(), f"{m[key]:.2f} {unit}", "report")
    ok = True
    if run.sim:
        snr_e, thd_e = expected_sim_tone()
        ok_snr = abs(m["snr_db"] - snr_e) <= 0.5
        ok_thd = abs(m["thd_db"] - thd_e) <= 1.0
        run.row("T4", "sim self-check: SNR vs injected", f"{m['snr_db']:.2f} vs {snr_e:.2f} dB", "+/- 0.5 dB", ok_snr)
        run.row("T4", "sim self-check: THD vs injected", f"{m['thd_db']:.2f} vs {thd_e:.2f} dB", "+/- 1 dB", ok_thd)
        ok = ok_snr and ok_thd
    spec = analysis.spectrum_dbfs(codes, 2048.0)
    fig, ax = plt.subplots(figsize=(8, 4))
    ax.plot(np.arange(len(spec)) * run.fs / T4_LEN, spec, lw=0.7)
    ax.set_xlabel("Frequency (Hz)")
    ax.set_ylabel("dBFS")
    ax.set_ylim(-140, 5)
    ax.set_title(run.title(f"T4 loopback spectrum, {f:.1f} Hz, SINAD {m['sinad_db']:.1f} dB, ENOB {m['enob']:.2f}"))
    ax.grid(True, alpha=0.3)
    fig.tight_layout()
    fig.savefig(run.out / "t4_spectrum.png", dpi=120)
    plt.close(fig)
    run.b.set_filter("LPF")
    return ok


# ------------------------------------------------------------------ T5
def dmm_readings(run, dmm_file):
    if run.sim:
        v = {c: round(SIM_VREF * (c * (1 + SIM["dac_gain"]) + SIM["dac_offset"]) / DAC_FULL_SCALE, 4) for c in T5_CODES}
        return SIM_VREF, v, "simulated multimeter (4 decimals)"
    if dmm_file:
        vals = dict(line.strip().split(",") for line in open(dmm_file) if line.strip() and not line.startswith("#"))
        return float(vals["vref"]), {c: float(vals[str(c)]) for c in T5_CODES}, f"multimeter, from {dmm_file}"
    if sys.stdin.isatty():
        vref = float(input("    Multimeter: VREF+ in volts (check UM2505 for where to probe it): "))
        return vref, None, "multimeter, typed in"
    return None, None, None


def t5(run, dmm_file):
    print("T5 DC accuracy")
    vref, volts, src = dmm_readings(run, dmm_file)
    adc_mean = {}
    typed = volts is None and vref is not None
    volts = {} if volts is None else volts
    for c in T5_CODES:
        run.b.dc(c)
        x, _, _ = run.b.capture(4096, skip=16)
        adc_mean[c] = float(np.mean(x) / 16.0 + 2048.0)
        if typed:
            volts[c] = float(input(f"    DAC code {c}: multimeter on PA6 (D12) to GND, volts: "))
    codes = np.array(T5_CODES, float)
    adc = np.array([adc_mean[c] for c in T5_CODES])
    g, o, res = analysis.linfit(codes, adc)
    run.data["T5"] = dict(codes=T5_CODES, adc_mean=adc.tolist(), source=src)
    run.row("T5", "loop: ADC code vs DAC code, gain error", f"{(g - 1) * 100:+.3f} %", "report")
    run.row("T5", "loop: offset", f"{o:+.2f} LSB", "report")
    run.row("T5", "loop: worst fit residual", f"{res:.2f} LSB", "report")
    ok = True
    if vref is None:
        run.row("T5", "DAC / ADC vs multimeter", "skipped (no readings)", "needs DMM")
    else:
        v = np.array([volts[c] for c in T5_CODES])
        lsb_dac = vref / DAC_FULL_SCALE
        gd, od, rd = analysis.linfit(codes, v)
        ga, oa, ra = analysis.linfit(v, adc)
        dac_gain = (gd / lsb_dac - 1) * 100
        dac_off = od / lsb_dac
        adc_gain = (ga / (ADC_FULL_SCALE / vref) - 1) * 100
        adc_off = oa
        run.data["T5"].update(vref=vref, volts=v.tolist(), dac_gain_pct=dac_gain, dac_offset_lsb=dac_off,
                              adc_gain_pct=adc_gain, adc_offset_lsb=adc_off)
        run.row("T5", f"VREF+ ({src})", f"{vref:.4f} V", "report")
        run.row("T5", "DAC gain error", f"{dac_gain:+.3f} %", "report")
        run.row("T5", "DAC offset", f"{dac_off:+.2f} LSB ({od * 1000:+.2f} mV)", "report")
        run.row("T5", "DAC worst fit residual", f"{rd / lsb_dac:.2f} LSB", "report")
        run.row("T5", "ADC gain error", f"{adc_gain:+.3f} %", "report")
        run.row("T5", "ADC offset", f"{adc_off:+.2f} LSB", "report")
        run.row("T5", "ADC worst fit residual", f"{ra:.2f} LSB", "report")
        if run.sim:
            exp_adc_gain = ((1 + SIM["adc_gain"]) * DAC_FULL_SCALE / ADC_FULL_SCALE - 1) * 100
            checks = [("DAC gain", dac_gain, SIM["dac_gain"] * 100, 0.05, "%"),
                      ("DAC offset", dac_off, SIM["dac_offset"], 1.0, "LSB"),
                      ("ADC gain", adc_gain, exp_adc_gain, 0.05, "%"),
                      ("ADC offset", adc_off, SIM["adc_offset"], 1.0, "LSB")]
            for nm, got, exp, tol, u in checks:
                good = abs(got - exp) <= tol
                ok &= good
                run.row("T5", f"sim self-check: {nm} vs injected", f"{got:+.3f} vs {exp:+.3f} {u}", f"+/- {tol} {u}", good)
        fig, (a1, a2) = plt.subplots(1, 2, figsize=(10, 4))
        a1.plot(codes, (v - (codes * lsb_dac)) * 1000, "o-")
        a1.set_xlabel("DAC code")
        a1.set_ylabel("V(PA6) - ideal (mV)")
        a1.set_title("DAC error vs multimeter")
        a1.grid(True, alpha=0.3)
        a2.plot(codes, adc - v * ADC_FULL_SCALE / vref, "o-")
        a2.set_xlabel("DAC code")
        a2.set_ylabel("ADC code - ideal (LSB)")
        a2.set_title("ADC error vs multimeter")
        a2.grid(True, alpha=0.3)
        fig.suptitle(run.title("T5 DC accuracy"))
        fig.tight_layout()
        fig.savefig(run.out / "t5_dc.png", dpi=120)
        plt.close(fig)
    run.b.dc(2048)
    return ok


# ------------------------------------------------------------------ T6
def t6(run, stream_s):
    print("T6 throughput and real time")
    if run.sim:
        run.row("T6", "BENCH / STAT cycle counts", "needs the board", "n/a")
        return None
    ok = True
    run.data["T6"] = {}
    for name in ("LPF", "BPF"):
        run.b.set_filter(name)
        b = run.b.bench(1024)
        run.data["T6"][name] = b
        n = b["n"]
        ok_m = b["model_maxdiff"] == 0
        ok &= ok_m
        run.row("T6", f"{name} ({b['taps']} taps): on-target FMAC vs fir_model.c", f"{b['model_maxdiff']} LSB", "0 LSB", ok_m)
        run.row("T6", f"{name}: FMAC cycles/sample", f"{b['fmac_cyc'] / n:.1f}", "report")
        run.row("T6", f"{name}: CMSIS arm_fir_q15 cycles/sample", f"{b['cmsis_cyc'] / n:.1f}", "report")
        run.row("T6", f"{name}: C model cycles/sample", f"{b['model_cyc'] / n:.1f}", "report")
        run.row("T6", f"{name}: max |FMAC - CMSIS| (rounding differs)", f"{b['cmsis_maxdiff']} LSB", "report")
    run.b.set_filter("BPF")              # the longest built-in filter: worst case for the stream
    run.b.tone(45, 2000, 1500)
    run.b.stat_reset()
    print(f"    streaming BPF for {stream_s} s ...")
    time.sleep(stream_s)
    s = run.b.stats()
    run.data["T6"]["stream"] = s
    ok_s = s["miss"] == 0 and s["fmac_to"] == 0 and s["blocks"] > 0
    ok &= ok_s
    run.row("T6", f"stream {stream_s} s, BPF: blocks / misses / FMAC timeouts",
            f"{s['blocks']} / {s['miss']} / {s['fmac_to']}", "misses 0, to 0", ok_s)
    run.row("T6", "stream: CPU load avg / worst block",
            f"{100 * s['cyc_avg'] / s['budget']:.2f} % / {100 * s['cyc_max'] / s['budget']:.2f} %", "report")
    run.row("T6", "stream: flags fmac_sr / adc_ovr / dac_udr",
            f"{s['fmac_sr']:#x} / {s['adc_ovr']} / {s['dac_udr']}", "report")
    run.b.set_filter("LPF")
    return ok


# ------------------------------------------------------------------ T7 (IIR)
IIR_ASYM = ([16384, -8000, 3000, 500], [12000, -6000, 2000], 0, 1)   # asymmetric: fixes the A order
# |y| allowed in the last 256 samples after a full-scale impulse: 33 LSB = -60 dBFS, i.e. the response has
# decayed and is not growing or ringing. The first draft limit was 4 LSB, a guess with no basis; the
# first simulator run showed truncation limit cycles of 5 (HPF2) and 9 LSB (LPF4), so the limit was
# changed to a stability bound and the measured amplitude is reported (see docs/PLAN.md, stage 8).
IIR_TAIL_LSB = 33


def iir_model_response(b, a, r, freqs, fs):
    s = 2.0 ** r / 32768.0
    den = np.concatenate([[1.0], -np.asarray(a, float) * s])
    _, h = signal.freqz(np.asarray(b, float) * s, den, worN=np.asarray(freqs, float), fs=fs)
    return h


def t7(run):
    print("T7 IIR mode: bit-exact, frequency response, stability")
    fs = run.fs
    iirs = {f["name"]: f for f in json.loads((ROOT / "docs/filters.json").read_text())["iir_filters"]}
    probes = [(n, None) for n in iirs] + [("IIR_ASYM", IIR_ASYM)]
    vecs = t1_vectors(512)
    ok_all = True
    run.data["T7"] = {}
    for name, custom in probes:
        if custom is None:
            run.b.set_filter(name)
        else:
            run.b.set_iir(custom[0], custom[1], r=custom[2], clip=custom[3])
        d = run.b.get_iir()
        if custom is None:
            assert d["b"] == iirs[name]["b"] and d["a"] == iirs[name]["a"], f"{name}: device coefficients differ"
        b, a, r, clip = d["b"], d["a"], d["r"], bool(d["clip"])
        worst = 0
        for vn, x in vecs.items():
            y = run.b.xfer(x)
            worst = max(worst, int(np.abs(y - fm.iir(x, b, a, r=r, clip=clip)).max()))
        ok_a = worst == 0
        # stability: impulse, then silence. Truncation can leave a limit cycle of a few LSB.
        imp = np.zeros(1024, np.int64)
        imp[0] = 32767
        y = run.b.xfer(imp)
        tail = int(np.abs(y[-256:]).max())
        ok_c = tail <= IIR_TAIL_LSB
        ent = dict(max_diff=worst, tail_lsb=tail, p=len(b), q=len(a), r=r)
        run.row("T7", f"{name} (p={len(b)}, q={len(a)}, r={r}): XFER vs model, {len(vecs)} vectors",
                f"max diff {worst} LSB", "0 LSB", ok_a)
        run.row("T7", f"{name}: impulse response tail, last 256 samples", f"max |y| {tail} LSB",
                f"<= {IIR_TAIL_LSB} LSB", ok_c)
        ok_all &= ok_a and ok_c
        if custom is None:
            ok_f = t7_response(run, name, b, a, r, ent, fs)
            ok_all &= ok_f
        run.data["T7"][name] = ent
    run.b.set_filter("LPF")
    return ok_all


def t7_response(run, name, b, a, r, ent, fs):
    ff = np.linspace(10, fs / 2 - 10, 20000)
    g = 20 * np.log10(np.maximum(np.abs(iir_model_response(b, a, r, ff, fs)), 1e-12))
    rise, fall = analysis.crossing(ff, g, -6.0, True), analysis.crossing(ff, g, -6.0, False)
    freqs = list(np.logspace(np.log10(100), np.log10(20000), 30))
    for fc in rise + fall:
        freqs += list(np.linspace(0.85 * fc, 1.15 * fc, 7))
    ks = sorted({max(1, int(round(f * T3_LEN / fs))) for f in freqs})
    f_meas, h_meas = [], []
    for k in ks:
        f = run.b.tone(k, T3_LEN, T3_AMP)
        x, y, _ = run.b.capture(T3_CAP, skip=8)
        kk = k * T3_CAP // T3_LEN
        f_meas.append(f)
        h_meas.append(analysis.bin_phasor(y, kk) / analysis.bin_phasor(x, kk))
    f_meas = np.array(f_meas)
    g_meas = 20 * np.log10(np.maximum(np.abs(h_meas), 1e-12))
    g_mod = 20 * np.log10(np.maximum(np.abs(iir_model_response(b, a, r, f_meas, fs)), 1e-12))
    pb = g_mod >= -3.0
    pb_err = float(np.abs(g_meas[pb] - g_mod[pb]).max())
    ok_pb = pb_err <= LIMITS["t3_passband_db"]
    cut_ok = True
    for model_list, meas in ((rise, analysis.crossing(f_meas, g_meas, -6.0, True)),
                             (fall, analysis.crossing(f_meas, g_meas, -6.0, False))):
        for fc in model_list:
            if not meas:
                cut_ok = False
                run.row("T7", f"{name}: -6 dB at model {fc:.0f} Hz", "not found", "+/- 5 %", False)
                continue
            near = min(meas, key=lambda v: abs(v - fc))
            e = 100.0 * (near - fc) / fc
            cut_ok &= abs(e) <= LIMITS["t3_cutoff_pct"]
            run.row("T7", f"{name}: -6 dB at model {fc:.0f} Hz", f"{near:.0f} Hz ({e:+.2f} %)", "+/- 5 %",
                    abs(e) <= LIMITS["t3_cutoff_pct"])
    run.row("T7", f"{name}: passband error ({pb.sum()} points)", f"{pb_err:.3f} dB",
            f"<= {LIMITS['t3_passband_db']} dB", ok_pb)
    ent.update(passband_err_db=pb_err, freqs_hz=f_meas.tolist(), gain_meas_db=g_meas.tolist(),
               gain_model_db=g_mod.tolist())
    fig, ax = plt.subplots(figsize=(8, 4.5))
    fq = np.logspace(np.log10(50), np.log10(fs / 2), 2000)
    ax.semilogx(fq, 20 * np.log10(np.maximum(np.abs(iir_model_response(b, a, r, fq, fs)), 1e-9)),
                label="model: freqz of the q15 coefficients")
    ax.semilogx(f_meas, g_meas, "o", ms=4, label="measured: Y(f)/X(f)")
    ax.set_ylim(-100, 5)
    ax.set_xlabel("Frequency (Hz)")
    ax.set_ylabel("Gain (dB)")
    ax.set_title(run.title(f"T7 {name} frequency response"))
    ax.grid(True, which="both", alpha=0.3)
    ax.legend()
    fig.tight_layout()
    fig.savefig(run.out / f"t7_{name.lower()}.png", dpi=120)
    plt.close(fig)
    return ok_pb and cut_ok


# ------------------------------------------------------------------ T8 (DMA mode)
T8_STREAM_S = 20          # seconds of streaming per filter and mode on the board (fixed in PLAN.md)


def stream_ref_ok(run, name, x, y):
    """Max |y - model| for a captured stream block, using the capture's own history."""
    if name.startswith("IIR"):
        d = run.b.get_iir()
        p, q = len(d["b"]), len(d["a"])
        s = max(p - 1, q)
        ref = fm.iir(x[s:], d["b"], d["a"], r=d["r"], clip=bool(d["clip"]),
                     x_hist=x[s - (p - 1):s], y_hist=y[s - q:s])
        return int(np.abs(y[s:] - ref).max())
    taps, r, clip = run.device_taps()
    return int(np.abs(y[len(taps) - 1:] - fm.fir_valid(x, taps, r=r, clip=bool(clip))).max())


def t8(run, stream_s):
    print("T8 FMAC stream by DMA vs polling")
    ok_all = True
    run.data["T8"] = {}
    for name in ("LPF", "BPF", "IIR_LPF4"):
        run.b.set_filter(name)
        load = {}
        for mode in ("POLL", "DMA"):
            got = run.b.set_mode(mode)
            run.b.tone(45, 2000, 1500)
            run.b.stat_reset()
            x, y, miss = run.b.capture(4096, skip=8)
            d = stream_ref_ok(run, name, x, y)
            ok = d == 0 and miss == 0
            ok_all &= ok
            run.row("T8", f"{name} {mode}: 4096 streamed samples vs model", f"diff {d} LSB, {miss} misses",
                    "0 LSB, 0 misses", ok)
            if run.sim:
                continue
            run.b.stat_reset()
            time.sleep(stream_s)
            s = run.b.stats()
            ok_s = s["miss"] == 0 and s["fmac_to"] == 0 and s["blocks"] > 0 and s["dma"] == (mode == "DMA")
            ok_all &= ok_s
            load[mode] = 100.0 * s["cyc_avg"] / s["budget"]
            run.data["T8"].setdefault(name, {})[mode] = dict(stat=s, cap_diff=d, cap_miss=miss)
            run.row("T8", f"{name} {mode}: {stream_s} s stream, blocks / misses / FMAC timeouts",
                    f"{s['blocks']} / {s['miss']} / {s['fmac_to']}", "misses 0, to 0", ok_s)
            run.row("T8", f"{name} {mode}: CPU load, all ISRs, avg / worst ISR",
                    f"{load[mode]:.2f} % / {100.0 * s['cyc_max'] / s['budget']:.2f} %", "report")
        if "POLL" in load and "DMA" in load:
            run.row("T8", f"{name}: DMA CPU load / polling CPU load", f"{load['DMA'] / load['POLL']:.2f}", "report")
    if run.sim:
        run.row("T8", "CPU load and 20 s streams", "needs the board", "n/a")
    run.b.set_mode("POLL")
    run.b.set_filter("LPF")
    return ok_all


# ------------------------------------------------------------------ T9 (adaptive LMS)
# Limits fixed from the Python model before any device run (model: max weight error 3 LSB, tail error
# -66 dB for this input and shift 18); they leave margin for nothing but a correct implementation.
T9_TAPS, T9_SHIFT, T9_N = 8, 18, 4096
T9_PLANT = [9830, 6554, -4915, 3277, 1638, -655, 328, 164]     # unknown system: 8 taps in q1.15
T9_W_LIMIT_LSB = 8
T9_TAIL_DB = -50.0


def t9(run):
    print("T9 adaptive filter: block LMS, FMAC filtering + CPU weight update")
    rng = np.random.default_rng(7)
    x = rng.integers(-8192, 8192, T9_N)
    d = fm.fir(x, T9_PLANT, r=0, clip=True)
    e_ref, w_ref, _ = fm.lms(x, d, T9_TAPS, T9_SHIFT)
    ok_all = True
    run.data["T9"] = {}
    for engine in ("FMAC", "CPU"):
        e, w, info = run.b.lms(x, d, T9_TAPS, T9_SHIFT, engine)
        de = int(np.abs(e - e_ref).max())
        dw = int(np.abs(w - w_ref).max())
        ok_a = de == 0 and dw == 0
        werr = int(np.abs(w - np.array(T9_PLANT)).max())
        tail = 10 * np.log10(max(np.mean(e[-1024:].astype(float) ** 2), 1e-9) / np.mean(d.astype(float) ** 2))
        ok_b = werr <= T9_W_LIMIT_LSB and tail <= T9_TAIL_DB
        ok_all &= ok_a and ok_b
        run.data["T9"][engine] = dict(e_diff=de, w_diff=dw, w_err=werr, tail_db=float(tail), **info)
        run.row("T9", f"{engine}: error e and final weights vs Python model", f"e {de} LSB, w {dw} LSB", "0 LSB", ok_a)
        run.row("T9", f"{engine}: converged weights vs plant (max)", f"{werr} LSB", f"<= {T9_W_LIMIT_LSB} LSB", werr <= T9_W_LIMIT_LSB)
        run.row("T9", f"{engine}: error power, last 1024 samples vs d", f"{tail:.1f} dB", f"<= {T9_TAIL_DB:.0f} dB", tail <= T9_TAIL_DB)
        if not run.sim:
            run.row("T9", f"{engine}: cycles/sample total (filter part)",
                    f"{info['cyc_total'] / T9_N:.0f} ({info['cyc_filter'] / T9_N:.0f})", "report")
    if run.sim:
        run.row("T9", "cycle counts", "needs the board", "n/a")
    fig, (a1, a2) = plt.subplots(2, 1, figsize=(8, 6))
    _, _, hw = fm.lms(x, d, T9_TAPS, T9_SHIFT)
    hw = np.array(hw)
    for k in range(T9_TAPS):
        a1.plot(np.arange(1, len(hw) + 1) * 32, hw[:, k] / 32768.0, lw=1)
        a1.axhline(T9_PLANT[k] / 32768.0, color="gray", lw=0.4, ls=":")
    a1.set_ylabel("weights (q1.15 as float)")
    a1.set_title(run.title("T9 block LMS: weights converge to the plant (dotted), Python model trace"))
    a1.grid(True, alpha=0.3)
    e_dev = e
    a2.semilogy(np.arange(len(e_dev)), np.maximum(np.abs(e_dev), 1), lw=0.5)
    a2.set_ylabel("|e| (LSB)")
    a2.set_xlabel("sample (device e, last engine run)")
    a2.grid(True, alpha=0.3)
    fig.tight_layout()
    fig.savefig(run.out / "t9_lms.png", dpi=120)
    plt.close(fig)
    return ok_all


# ------------------------------------------------------------------ T10 (live DAC output)
T10_CODES = [512, 1024, 2048, 3072, 3584]
T10_TOL_CODES = 3          # fixed before any run: mean DAC1 code (64 reads) vs mean filtered sample


def t10(run):
    print("T10 live filtered output on DAC1 CH2 (OUT ON), BYPASS filter, DC input")
    run.b.set_filter("BYPASS")
    run.b.set_out(True)
    ok_all = True
    run.data["T10"] = {}
    for c in T10_CODES:
        run.b.dc(c)
        x, y, _ = run.b.capture(1024, skip=16)
        expect = float(np.mean(y[-256:]) / 16.0 + 2048.0)        # what the output stage should convert
        got = float(np.mean([run.b.out_code() for _ in range(64)]))   # mean of 64 reads: averages ADC noise
        diff = got - expect
        ok = abs(diff) <= T10_TOL_CODES
        ok_all &= ok
        run.data["T10"][c] = dict(expect=expect, got=got)
        run.row("T10", f"DC code {c}: DAC1 code vs filtered sample", f"{got:.1f} vs {expect:.1f} ({diff:+.1f})",
                f"+/- {T10_TOL_CODES} codes", ok)
    run.b.set_out(False)
    run.b.set_filter("LPF")
    run.row("T10", "analog voltage on PA5 / latency", "needs multimeter + scope" if not run.sim else "needs the board", "n/a")
    return ok_all


# ------------------------------------------------------------------ main
def start_sim():
    subprocess.run(["make", "-s", "-C", str(HERE / "hostsim")], check=True)
    # HOSTSIM_BIN: run a deliberately broken simulator build (mutation test of the bench)
    args = [os.environ.get("HOSTSIM_BIN", str(HERE / "hostsim/build/hostsim"))]
    for k, v in SIM.items():
        args += [f"--{k.replace('_', '-')}", str(v)]
    proc = subprocess.Popen(args, stdout=subprocess.PIPE, text=True)
    line = proc.stdout.readline().strip()
    if not line.startswith("PTY "):
        proc.kill()
        raise RuntimeError(f"hostsim did not start: {line!r}")
    return proc, line.split(" ", 1)[1]


def summary(results):
    word = {True: "PASS", False: "FAIL", None: "n/a"}
    return ", ".join(f"{k} {word[v]}" for k, v in results.items())


def write_report(run, results, t0):
    info = run.b.info
    stamp = datetime.datetime.now().isoformat(timespec="seconds")
    (run.out / "results.json").write_text(json.dumps(
        dict(label=run.label, date=stamp, info=info, results=results, rows=run.rows, data=run.data),
        indent=1, default=float) + "\n")
    lines = [f"# {run.label} results", "",
             f"Run {stamp}, {time.monotonic() - t0:.0f} s. Target: "
             + ("host simulator (cmd.c + fir_model.c + simulated analog loop)" if run.sim else "NUCLEO-G474RE")
             + f". fs = {info['fs']} Hz, block {info['block']}.", "",
             "| Test | Item | Value | Limit | Result |", "|---|---|---|---|---|"]
    for r in run.rows:
        res = "" if r["passed"] is None else ("PASS" if r["passed"] else "**FAIL**")
        lines.append(f"| {r['test']} | {r['item']} | {r['value']} | {r['limit']} | {res} |")
    lines += ["", "Summary: " + summary(results), ""]
    (run.out / "results.md").write_text("\n".join(lines))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--port", help="serial port of the ST-LINK VCP, e.g. /dev/ttyACM0")
    g.add_argument("--sim", action="store_true", help="run against the host simulator")
    ap.add_argument("--tests", default="T1,T2,T3,T4,T5,T6,T7,T8,T9,T10")
    ap.add_argument("--dmm", help="CSV with multimeter readings for T5")
    ap.add_argument("--stream-seconds", type=int, default=60)
    ap.add_argument("--out", help="output directory (default docs/results/sim or docs/results/bench)")
    a = ap.parse_args()

    proc = None
    port = a.port
    if a.sim:
        proc, port = start_sim()
    out = pathlib.Path(a.out) if a.out else ROOT / "docs/results" / ("sim" if a.sim else "bench")
    out.mkdir(parents=True, exist_ok=True)
    t0 = time.monotonic()
    try:
        bench = Bench(port)
        if bool(bench.info.get("sim", 0)) != a.sim:
            raise BenchError("INFO sim flag does not match --sim/--port")
        run = Run(bench, a.sim, out)
        print(f"{run.label}: {port}  INFO {bench.info}")
        wanted = [t.strip().upper() for t in a.tests.split(",")]
        fns = dict(T1=lambda: t1(run), T2=lambda: t2(run), T3=lambda: t3(run), T4=lambda: t4(run),
                   T5=lambda: t5(run, a.dmm), T6=lambda: t6(run, a.stream_seconds),
                   T7=lambda: t7(run), T8=lambda: t8(run, T8_STREAM_S), T9=lambda: t9(run), T10=lambda: t10(run))
        results = {}
        for t in wanted:
            r = fns[t]()
            results[t] = None if r is None else bool(r)
        write_report(run, results, t0)
        print("\nSummary:", summary(results))
        print(f"Wrote {out.relative_to(ROOT) if out.is_relative_to(ROOT) else out}/results.md")
        return 0 if all(v is not False for v in results.values()) else 1
    finally:
        if proc is not None:
            proc.kill()


if __name__ == "__main__":
    sys.exit(main())
