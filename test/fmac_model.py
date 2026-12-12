"""Bit-exact Python model of the STM32G4 FMAC filter datapath (FIR and IIR).

How the rounding was found (2026-11-28, no hardware): ST ships reference outputs that were
produced by the FMAC itself in its CubeG4 examples. Several candidate models were tried
against them (see test/test_offline.py):

* FIR_DMAToIT, 5 taps, R = 1, clip on and clip off: 508 outputs each.
* IIR_ITToPolling, 7 + 6 taps, R = 0: 506 outputs, with feedback, so errors would compound.

Exactly one variant gives 0 mismatches on all three: every 16 x 16 product (q2.30) is
truncated by 8 bits (to q2.22) before it is summed, and the sum is then shifted down by 7.
Truncating the full sum instead leaves 8 mismatches (FIR, clip on). Shifting by 7 or 9 bits
leaves 104 or more mismatches (IIR).

Still open, and checked by test T1 on hardware:
* Accumulator width. RM0440 describes a 26-bit accumulator. ST's vectors never come close to
  overflowing it, so any width from 24 bits up fits them. ACC_BITS = 26 is an assumption. Only
  clip-on outputs can reveal it: with clip off the output is accumulator bits 7..22, which are
  the same for any width >= 23 (found by a mutation test of the bench, 2026-11-28).
* Order of the feed-forward coefficients B. ST's B vectors are symmetric. The feedback vector A
  is not, and only natural order fits it (a[0] multiplies y[n-1]), so natural order is
  assumed for B too: b[0] multiplies x[n].
"""
import numpy as np

PRODUCT_SHIFT = 8   # fitted: the only value with 0 mismatches on all ST vectors
OUT_SHIFT = 15 - PRODUCT_SHIFT
ACC_BITS = 26       # assumption (RM0440 text); not exercised by ST's vectors


def wrap(v, bits):
    """Two's-complement wrap of integer array v to `bits` bits."""
    v = np.asarray(v, dtype=np.int64)
    m = np.int64(1) << bits
    return ((v + (m >> 1)) & (m - 1)) - (m >> 1)


def _finish(acc, r, clip, acc_bits):
    acc = wrap(acc, acc_bits)
    y = (acc << r) >> OUT_SHIFT
    return np.clip(y, -32768, 32767) if clip else wrap(y, 16)


def fir(x, b, r=0, clip=True, history=None, acc_bits=ACC_BITS, reverse_coeffs=False):
    """FMAC FIR: y[n] = 2^r * sum_k b[k] x[n-k], with the FMAC's truncation.

    history: the P-1 samples before x[0] (oldest first). None means zeros, which is the state
    after the firmware preloads P-1 zeros. Returns len(x) outputs.
    """
    x = np.asarray(x, dtype=np.int64)
    b = np.asarray(b, dtype=np.int64)
    if reverse_coeffs:
        b = b[::-1]
    p = len(b)
    h = np.zeros(p - 1, np.int64) if history is None else np.asarray(history, np.int64)
    assert len(h) == p - 1
    xp = np.concatenate([h, x])
    # window[n, j] = xp[n + j]; x[n-k] = xp[n + p-1-k]
    win = np.lib.stride_tricks.sliding_window_view(xp, p)
    acc = ((win * b[::-1][None, :]) >> PRODUCT_SHIFT).sum(axis=1)
    return _finish(acc, r, clip, acc_bits)


def fir_valid(x, b, **kw):
    """Outputs that depend only on samples inside x: y[p-1:], one for each n >= p-1."""
    p = len(b)
    x = np.asarray(x, dtype=np.int64)
    return fir(x[p - 1:], b, history=x[:p - 1], **kw)


def iir(x, b, a, r=0, clip=False, x_hist=None, y_hist=None, acc_bits=ACC_BITS):
    """FMAC IIR: y[n] = 2^r * (sum_k b[k] x[n-k] + sum_k a[k] y[n-1-k]), same truncation."""
    b = [int(v) for v in b]
    a = [int(v) for v in a]
    p, q = len(b), len(a)
    xs = list(np.zeros(p - 1, int) if x_hist is None else x_hist) + [int(v) for v in x]
    ys = list(np.zeros(q, int) if y_hist is None else y_hist)
    out = []
    for n in range(p - 1, len(xs)):
        acc = sum((b[k] * xs[n - k]) >> PRODUCT_SHIFT for k in range(p))
        acc += sum((a[k] * ys[-1 - k]) >> PRODUCT_SHIFT for k in range(q))
        y = int(_finish(np.array([acc]), r, clip, acc_bits)[0])
        out.append(y)
        ys.append(y)
    return np.array(out, dtype=np.int64)


def to_q15(h):
    """Round floats to q1.15, saturating at +32767 / -32768."""
    return np.clip(np.round(np.asarray(h, float) * 32768.0), -32768, 32767).astype(np.int64)


def adc_to_q15(code):
    """The firmware's ADC conversion: 12-bit unsigned code -> q1.15, (code - 2048) << 4."""
    return (np.asarray(code, np.int64) - 2048) * 16


LMS_BLOCK = 32


def lms(x, d, taps, shift, block=LMS_BLOCK):
    """Block LMS with FMAC filtering, bit-exact with Src/lms.c (arithmetic documented in Inc/lms.h).

    Returns (e, w_final, w_history): error samples, final q1.15 weights, weights after each block.
    """
    x = np.asarray(x, dtype=np.int64)
    d = np.asarray(d, dtype=np.int64)
    assert len(x) == len(d) and len(x) % block == 0 and 2 <= taps <= 32
    w = np.zeros(taps, np.int64)
    e_all = np.zeros(len(x), np.int64)
    hist_w = []
    half = 1 << (shift - 1)
    for j in range(0, len(x), block):
        xb = x[j:j + block]
        hist = np.zeros(taps - 1, np.int64)
        lo = j - (taps - 1)
        for m in range(taps - 1):
            if lo + m >= 0:
                hist[m] = x[lo + m]
        y = fir(xb, w, r=0, clip=True, history=hist)
        e = np.clip(d[j:j + block] - y, -32768, 32767)
        xe = np.concatenate([hist, xb])                      # xe[taps-1 + i] = x[i]
        for k in range(taps):
            g = int(np.sum(e * xe[taps - 1 - k: taps - 1 - k + block]))
            w[k] = np.clip(w[k] + ((g + half) >> shift), -32768, 32767)
        e_all[j:j + block] = e
        hist_w.append(w.copy())
    return e_all, w, hist_w
