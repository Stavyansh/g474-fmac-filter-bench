#!/usr/bin/env python3
"""Offline checks that need no board:  python3 test/test_offline.py

1. The FMAC model reproduces ST's FMAC reference outputs exactly (FIR clip on/off, IIR).
2. The model's fitted truncation is the only one that does (alternatives must fail).
3. The analysis code recovers known SNR / THD / amplitude from synthetic signals.
4. The generated filter tables match docs/filters.json and the designs.
5. CRC32 in cmd.c's algorithm equals zlib.crc32 (checked through the host simulator in T1-T3).
"""
import json
import pathlib
import re
import sys
import unittest

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))
import analysis  # noqa: E402
import fmac_model as fm  # noqa: E402


def st_fir_vectors():
    """ST's FMAC_FIR_DMAToIT data, read straight from main.c so it cannot drift."""
    src = (ROOT / "src/FMAC_FIR_DMAToIT/Src/main.c").read_text()

    def arr(name):
        return re.search(name + r"\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", src, re.S).group(1)

    x = []
    for i in range(1, 5):
        x += [int(v) for v in re.findall(r"-?\d+", arr(f"aInputValues{i}"))]
    b = [int(v) for v in re.findall(r"-?\d+", arr("aFilterCoeffB"))]
    ref = arr("aRefFilteredData")
    clip_txt, noclip_txt = ref.split("#else")
    clip_txt = clip_txt.split("#if defined(CLIP_ENABLED)")[1]
    noclip_txt = noclip_txt.split("#endif")[0]
    s16 = lambda t: np.array([((int(v, 16) + 32768) % 65536) - 32768 for v in re.findall(r"0x[0-9a-f]+", t)])
    gain = int(re.search(r"#define GAIN\s+(\d+)", (ROOT / "src/FMAC_FIR_DMAToIT/Inc/main.h").read_text()).group(1))
    return np.array(x), np.array(b), gain, s16(clip_txt), s16(noclip_txt)


def run_st_iir(d):
    """ST's IIR example has no preloaded x history: its first P-1 inputs serve as history,
    so 512 inputs give 512 - (P-1) = 506 outputs."""
    p = len(d["b"])
    x = d["x"]
    return fm.iir(x[p - 1:], d["b"], d["a"], r=d["R"], clip=d["clip"],
                  x_hist=x[:p - 1], y_hist=d["y_preload"])


class TestModelAgainstST(unittest.TestCase):
    def test_fir_clip_on(self):
        x, b, r, ref_clip, _ = st_fir_vectors()
        y = fm.fir_valid(x, b, r=r, clip=True)
        self.assertEqual(len(y), 508)
        self.assertEqual(int(np.abs(y - ref_clip).max()), 0)

    def test_fir_clip_off(self):
        x, b, r, _, ref_noclip = st_fir_vectors()
        y = fm.fir_valid(x, b, r=r, clip=False)
        self.assertEqual(int(np.abs(y - ref_noclip).max()), 0)

    def test_iir(self):
        d = json.loads((HERE / "vectors/st_iir_ittopolling.json").read_text())
        y = run_st_iir(d)
        self.assertEqual(len(y), len(d["y_ref"]))
        self.assertEqual(int(np.abs(y - np.array(d["y_ref"])).max()), 0)

    def test_other_truncations_fail(self):
        """Truncating by 7 or 9 bits instead of 8 must not fit (the fit is not a fluke)."""
        d = json.loads((HERE / "vectors/st_iir_ittopolling.json").read_text())
        for shift in (7, 9):
            saved = fm.PRODUCT_SHIFT, fm.OUT_SHIFT
            fm.PRODUCT_SHIFT, fm.OUT_SHIFT = shift, 15 - shift
            try:
                y = run_st_iir(d)
            finally:
                fm.PRODUCT_SHIFT, fm.OUT_SHIFT = saved
            self.assertGreater(int(np.count_nonzero(y - np.array(d["y_ref"]))), 50, f"shift {shift}")

    def test_bypass_is_exact(self):
        x = np.random.default_rng(1).integers(-32768, 32768, 5000)
        self.assertTrue(np.array_equal(fm.fir(x, [16384, 0], r=1), x))


class TestAnalysis(unittest.TestCase):
    def test_known_tone(self):
        n, k, amp, sigma = 4096, 83, 1900.0, 0.8
        rng = np.random.default_rng(7)
        t = np.arange(n)
        u = amp * np.sin(2 * np.pi * k * t / n)
        h2, h3 = 0.43, 0.10                       # harmonic amplitudes in LSB
        sig = u + h2 * np.cos(2 * np.pi * 2 * k * t / n) + h3 * np.sin(2 * np.pi * 3 * k * t / n)
        x = np.round(2048 + sig + sigma * rng.standard_normal(n))
        m = analysis.tone_metrics(x, k, 2048.0)
        snr_expect = 10 * np.log10((amp ** 2 / 2) / (sigma ** 2 + 1 / 12))
        thd_expect = 20 * np.log10(np.hypot(h2, h3) / amp)
        self.assertAlmostEqual(m["amplitude"], amp, delta=0.05)
        self.assertLess(abs(m["snr_db"] - snr_expect), 0.3)
        self.assertLess(abs(m["thd_db"] - thd_expect), 1.0)
        self.assertAlmostEqual(m["enob"], (m["sinad_db"] - 1.76) / 6.02, places=9)

    def test_phasor(self):
        n, kk = 4000, 37
        t = np.arange(n)
        x = 1000 * np.cos(2 * np.pi * kk * t / n + 0.3)
        p = analysis.bin_phasor(x, kk)
        self.assertAlmostEqual(abs(p), 1000, places=6)
        self.assertAlmostEqual(np.angle(p), 0.3, places=6)

    def test_crossing(self):
        f = np.array([1000, 2000, 4000, 8000.0])
        g = np.array([0, -3, -9, -20.0])
        c = analysis.crossing(f, g, -6, rising=False)
        self.assertEqual(len(c), 1)
        self.assertAlmostEqual(c[0], 10 ** (np.log10(2000) + 0.5 * np.log10(2)), places=6)

    def test_harmonic_folding(self):
        # 2*1500 = 3000 > 2048 folds to 4096 - 3000; 3*1500 = 4500 wraps to 404 (< 2048)
        self.assertEqual(analysis.harmonic_bins(1500, 4096, 3), [1096, 404])


class TestGeneratedTables(unittest.TestCase):
    def test_tables_current(self):
        sys.path.insert(0, str(ROOT / "tools"))
        import design_filters
        fresh = design_filters.design()
        stored = json.loads((ROOT / "docs/filters.json").read_text())["filters"]
        self.assertEqual([f["taps"] for f in fresh], [f["taps"] for f in stored],
                         "run tools/design_filters.py")
        c = (ROOT / "src/FMAC_FIR_DMAToIT/Src/filter_taps.c").read_text()
        for f in stored:
            m = re.search(r"taps_%s\[\d+\] = \{ ([^}]*) \}" % f["name"].lower(), c)
            self.assertIsNotNone(m, f["name"])
            self.assertEqual([int(v) for v in m.group(1).split(",")], f["taps"])

    def test_iir_tables_current_and_stable(self):
        sys.path.insert(0, str(ROOT / "tools"))
        import design_filters
        fresh = design_filters.design_iir()
        stored = json.loads((ROOT / "docs/filters.json").read_text())["iir_filters"]
        self.assertEqual([(f["b"], f["a"], f["r"]) for f in fresh], [(f["b"], f["a"], f["r"]) for f in stored],
                         "run tools/design_filters.py")
        c = (ROOT / "src/FMAC_FIR_DMAToIT/Src/filter_taps.c").read_text()
        for f in stored:
            n = f["name"].lower()
            for sym, key in (("taps_", "b"), ("fb_", "a")):
                m = re.search(r"%s%s\[\d+\] = \{ ([^}]*) \}" % (sym, n), c)
                self.assertIsNotNone(m, f["name"])
                self.assertEqual([int(v) for v in m.group(1).split(",")], f[key])
            # poles of the quantised coefficients (as the FMAC sees them) must be inside the unit circle
            den = np.concatenate([[1.0], -np.array(f["a"]) * 2.0 ** f["r"] / 32768.0])
            self.assertLess(np.abs(np.roots(den)).max(), 1.0, f["name"])

    def test_iir_matches_float_filter_for_small_signal(self):
        # IIR_LPF2 on a 1 kHz tone: fixed-point output must follow scipy lfilter of the quantised coefficients
        from scipy import signal
        f = json.loads((ROOT / "docs/filters.json").read_text())["iir_filters"][0]
        x = np.round(8000 * np.sin(2 * np.pi * 1000 * np.arange(2000) / 50000)).astype(np.int64)
        y = fm.iir(x, f["b"], f["a"], r=f["r"], clip=True)
        s = 2.0 ** f["r"] / 32768.0
        ref = signal.lfilter(np.array(f["b"]) * s, np.concatenate([[1.0], -np.array(f["a"]) * s]), x)
        # truncation of every product adds noise of a few LSB; 64 LSB = 0.2 % FS catches gross errors (wrong order, wrong scaling)
        self.assertLess(np.abs(y - ref)[500:].max(), 64.0)

    def test_lms_converges_to_plant(self):
        rng = np.random.default_rng(7)
        x = rng.integers(-8192, 8192, 4096)
        plant = [9830, 6554, -4915, 3277, 1638, -655, 328, 164]
        d = fm.fir(x, plant, r=0, clip=True)
        e, w, _ = fm.lms(x, d, 8, 18)
        self.assertLessEqual(int(np.abs(w - np.array(plant)).max()), 8)
        self.assertLess(np.mean(e[-1024:].astype(float) ** 2), 1e-5 * np.mean(d.astype(float) ** 2))

    def test_lms_zero_weights_first_block(self):
        # with zero weights y = 0, so the first block's error equals d
        x = np.arange(64) * 100
        d = np.arange(64) * 37
        e, _, _ = fm.lms(x, d, 4, 20)
        self.assertTrue(np.array_equal(e[:32], d[:32]))

    def test_fs_matches_firmware(self):
        hdr = (ROOT / "src/FMAC_FIR_DMAToIT/Inc/bench_config.h").read_text()
        fs = int(re.search(r"#define BENCH_FS_HZ\s+(\d+)", hdr).group(1))
        self.assertEqual(fs, json.loads((ROOT / "docs/filters.json").read_text())["fs_hz"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
