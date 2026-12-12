#!/usr/bin/env python3
"""Animate the low-pass filter working, from signals captured on the board.

  python3 tools/animate.py --port /dev/ttyACM0   capture from the board (jumper D12 -> A0), then draw
  python3 tools/animate.py                       redraw from the saved capture

Capture: docs/results/sweep_capture.json. Picture: docs/results/filter_working.gif.
"""
import argparse
import json
import sys
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from matplotlib.ticker import FixedLocator, NullLocator
from PIL import Image
from scipy import signal

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "test"))
import analysis                      # noqa: E402
from bench_link import Bench         # noqa: E402

FS, LEN, CAP, AMP, SHOW = 50000, 2000, 4000, 1200, 200
DATA = ROOT / "docs" / "results" / "sweep_capture.json"
GIF = ROOT / "docs" / "results" / "filter_working.gif"
SURFACE, INK, MUTED, GRID = "#fcfcfb", "#0b0b0b", "#52514e", "#e4e3df"
IN_C, OUT_C, MODEL_C = "#eb6834", "#2a78d6", "#8a8984"


def capture(port):
    b = Bench(port)
    b.sync()
    b.set_filter("LPF")
    t = b.get_taps()
    ks = sorted({int(round(f * LEN / FS)) for f in np.geomspace(500, 12000, 36)})
    steps = []
    for k in ks:
        f = b.tone(k, LEN, AMP)
        x, y, miss = b.capture(CAP, skip=8)
        kk = k * CAP // LEN
        gain = abs(analysis.bin_phasor(y, kk) / analysis.bin_phasor(x, kk))
        steps.append(dict(f_hz=f, gain=float(gain), missed=int(miss),
                          x=[int(v) for v in x[:SHOW]], y=[int(v) for v in y[:SHOW]]))
        print(f"{f:8.0f} Hz  gain {gain:.4f}  missed {miss}")
    b.close()
    DATA.write_text(json.dumps(dict(label="bench-measured, NUCLEO-G474RE, LPF 31 taps, fs 50 kHz",
                                    taps=[int(v) for v in t["taps"]], r=int(t["r"]), steps=steps)))


def style(ax):
    ax.set_facecolor(SURFACE)
    ax.grid(color=GRID, lw=0.8)
    ax.tick_params(colors=MUTED, labelsize=9, length=0)
    for s in ax.spines.values():
        s.set_visible(False)


def draw():
    d = json.loads(DATA.read_text())
    ff = np.geomspace(400, 14000, 600)
    h = signal.freqz(np.array(d["taps"]) / 32768 * 2 ** d["r"], worN=ff, fs=FS)[1]
    model = 100 * np.abs(h)
    fig = plt.figure(figsize=(7.6, 6.0), dpi=100, facecolor=SURFACE)
    head = fig.text(0.5, 0.965, "", ha="center", color=INK, fontsize=14, fontweight="bold")
    fig.text(0.5, 0.928, "low-pass filter running on the STM32 board · measured", ha="center", color=MUTED, fontsize=10)
    a1 = fig.add_axes([0.1, 0.51, 0.86, 0.36]); style(a1)
    a2 = fig.add_axes([0.1, 0.09, 0.86, 0.29]); style(a2)
    t_ms = np.arange(SHOW) / FS * 1000
    l_in, = a1.plot(t_ms, t_ms * 0, color=IN_C, lw=1.6, label="signal going in")
    l_out, = a1.plot(t_ms, t_ms * 0, color=OUT_C, lw=2, label="signal coming out")
    a1.set(xlim=(0, t_ms[-1]), ylim=(-115, 155))
    a1.set_yticks([-100, -50, 0, 50, 100])
    a1.set_xlabel("time (ms)", color=MUTED, fontsize=9)
    a1.set_title("The signal (% of the test signal's size)", loc="left", color=MUTED, fontsize=10)
    a1.legend(loc="upper right", ncol=2, frameon=False, fontsize=9, labelcolor=INK)
    a2.semilogx(ff, model, color=MODEL_C, lw=1.5, label="expected")
    dots, = a2.semilogx([], [], "o", color=OUT_C, ms=5, label="measured")
    now, = a2.semilogx([], [], "o", ms=12, mfc="none", mec=INK, mew=1.5)
    a2.set(xlim=(ff[0], ff[-1]), ylim=(-5, 115))
    a2.xaxis.set_major_locator(FixedLocator([500, 1000, 2000, 5000, 10000]))
    a2.xaxis.set_minor_locator(NullLocator())
    a2.set_xticklabels(["500 Hz", "1 kHz", "2 kHz", "5 kHz", "10 kHz"])
    a2.set_title("How much gets through (%), by frequency", loc="left", color=MUTED, fontsize=10)
    a2.legend(loc="lower left", frameon=False, fontsize=9, labelcolor=INK)
    frames, fs_hz, gains = [], [], []
    scale = 100 / (AMP * 16)          # the ADC code is shifted up 4 bits into q15
    for s in d["steps"]:
        fs_hz.append(s["f_hz"]); gains.append(100 * s["gain"])
        l_in.set_ydata(np.array(s["x"]) * scale)
        l_out.set_ydata(np.array(s["y"]) * scale)
        dots.set_data(fs_hz, gains)
        now.set_data([s["f_hz"]], [100 * s["gain"]])
        head.set_text(f"{s['f_hz']:,.0f} Hz in  →  {100 * s['gain']:.0f} % gets through")
        fig.canvas.draw()
        frames.append(Image.fromarray(np.asarray(fig.canvas.buffer_rgba())[..., :3].copy()))
    plt.close(fig)
    mid = frames[len(frames) // 2]
    q = [f.quantize(colors=64, dither=Image.Dither.NONE) for f in frames]
    q[0].save(GIF, save_all=True, append_images=q[1:], duration=[350] * (len(q) - 1) + [3500], loop=0, optimize=True)
    return mid


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--port")
    args = ap.parse_args()
    if args.port:
        capture(args.port)
    mid = draw()
    (ROOT / "build-ws").mkdir(exist_ok=True)
    mid.save(ROOT / "build-ws" / "filter_mid.png")
    print("wrote", GIF)
