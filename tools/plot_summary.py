#!/usr/bin/env python3
"""README pictures from the saved board results (no board needed): python3 tools/plot_summary.py"""
import json
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from matplotlib.ticker import NullLocator
from PIL import Image

R = Path(__file__).resolve().parents[1] / "docs" / "results"
data = json.loads((R / "bench_2026-12-12" / "results.json").read_text())["data"]
SURFACE, INK, MUTED, GRID = "#fcfcfb", "#0b0b0b", "#52514e", "#e4e3df"
BLUE, ORANGE, MODEL = "#2a78d6", "#eb6834", "#8a8984"
plt.rcParams.update({"font.size": 10, "text.color": INK, "axes.labelcolor": MUTED, "xtick.color": MUTED, "ytick.color": MUTED,
                     "figure.facecolor": SURFACE, "axes.facecolor": SURFACE, "savefig.facecolor": SURFACE})


def clean(ax):
    for s in ax.spines.values():
        s.set_visible(False)
    ax.tick_params(length=0)


def bars(ax, title, groups, series, unit, fmt):
    y = np.arange(len(groups))
    for k, (name, colour, values) in enumerate(series):
        pos = y + (k - 0.5) * 0.38
        ax.barh(pos, values, 0.36, color=colour, label=name)
        for p, v in zip(pos, values):
            ax.text(v, p, "  " + fmt.format(v) + unit, va="center", fontsize=9.5, color=INK)
    ax.set_yticks(y, groups)
    ax.invert_yaxis()
    ax.set_xticks([])
    ax.set_xlim(0, max(max(s[2]) for s in series) * 1.22)
    ax.set_title(title, loc="left", fontsize=11.5, fontweight="bold")
    ax.legend(frameon=False, fontsize=9, loc="upper left", bbox_to_anchor=(0, -0.01), ncol=2, borderaxespad=0)
    clean(ax)


t6, t8 = data["T6"], data["T8"]
fig, (a, b) = plt.subplots(1, 2, figsize=(10, 3.5))
bars(a, "Processor cycles per sample (lower is better)", ["31-tap low-pass", "63-tap band-pass"],
     [("FMAC hardware", BLUE, [t6[n]["fmac_cyc"] / t6[n]["n"] for n in ("LPF", "BPF")]),
      ("software (CMSIS-DSP)", ORANGE, [t6[n]["cmsis_cyc"] / t6[n]["n"] for n in ("LPF", "BPF")])],
     "", "{:.0f}")
names = ("LPF", "BPF", "IIR_LPF4")
load = lambda n, m: 100 * t8[n][m]["stat"]["cyc_avg"] / t8[n][m]["stat"]["budget"]
bars(b, "Processor busy while filtering", ["low-pass", "band-pass", "IIR 4th order"],
     [("with DMA", BLUE, [load(n, "DMA") for n in names]), ("without DMA", ORANGE, [load(n, "POLL") for n in names])], " %", "{:.1f}")
fig.tight_layout(w_pad=3)
fig.savefig(R / "performance.png", dpi=110)
plt.close(fig)

fig, axs = plt.subplots(2, 3, figsize=(10, 5.2), sharex=True, sharey=True)
panels = [("T3", "LPF", "Low-pass (FIR)"), ("T3", "HPF", "High-pass (FIR)"), ("T3", "BPF", "Band-pass (FIR)"),
          ("T7", "IIR_LPF2", "Low-pass (IIR, 2nd order)"), ("T7", "IIR_HPF2", "High-pass (IIR, 2nd order)"),
          ("T7", "IIR_LPF4", "Low-pass (IIR, 4th order)")]
for ax, (t, key, title) in zip(axs.flat, panels):
    e = data[t][key]
    f = np.array(e["freqs_hz"]); o = np.argsort(f)
    ax.semilogx(f[o], np.array(e["gain_model_db"])[o], color=MODEL, lw=1.5, label="expected")
    ax.semilogx(f[o], np.array(e["gain_meas_db"])[o], "o", ms=3.5, color=BLUE, label="measured on the board")
    ax.set(ylim=(-70, 6), xlim=(90, 22000))
    ax.set_xticks([100, 1000, 10000], ["100 Hz", "1 kHz", "10 kHz"])
    ax.xaxis.set_minor_locator(NullLocator())
    ax.set_title(title, fontsize=10.5)
    ax.grid(color=GRID, lw=0.8)
    clean(ax)
for ax in axs[:, 0]:
    ax.set_ylabel("gain (dB)")
fig.legend(*axs[0, 0].get_legend_handles_labels(), loc="lower center", ncol=2, frameon=False)
fig.tight_layout(rect=(0, 0.05, 1, 1))
fig.savefig(R / "filters.png", dpi=110)
plt.close(fig)

# the adaptive-filter plot from the bench, without its long title
im = Image.open(R / "bench_2026-12-12" / "t9_lms.png")
im.crop((0, 40, im.width, im.height)).save(R / "lms_learning.png", optimize=True)
