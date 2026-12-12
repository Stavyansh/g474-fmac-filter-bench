"""Signal analysis for the bench. All tests use coherent sampling: the tone has exactly k
cycles in the N captured samples, so each tone falls on one FFT bin and no window is needed."""
import numpy as np


def bin_phasor(x, kk):
    """Complex amplitude of bin kk: A*exp(j*phi) for x = A*cos(2*pi*kk*n/N + phi)."""
    x = np.asarray(x, float)
    n = np.arange(len(x))
    return 2.0 / len(x) * np.sum(x * np.exp(-2j * np.pi * kk * n / len(x)))


def harmonic_bins(k, n_samples, n_harm=5):
    """Bins of harmonics 2..n_harm, folded back into 1..N/2 (aliasing)."""
    out = []
    for h in range(2, n_harm + 1):
        b = (h * k) % n_samples
        if b > n_samples // 2:
            b = n_samples - b
        out.append(b)
    return out


def tone_metrics(x, k, full_scale_peak, n_harm=5):
    """SNR, THD, SINAD, SFDR (dB) and ENOB of a coherently sampled tone at bin k.

    x: samples (any unit). full_scale_peak: peak amplitude of a full-scale sine in the same unit
    (2048 for 12-bit codes, 32768 for q15). Noise is everything except DC, the tone and its
    harmonics; it is scaled up for the excluded bins so it estimates noise over 0..fs/2."""
    x = np.asarray(x, float)
    n = len(x)
    p = np.abs(np.fft.rfft(x - x.mean())) ** 2
    p[0] = 0.0
    hb = [b for b in harmonic_bins(k, n, n_harm) if b not in (0, k)]
    ps = p[k]
    ph = sum(p[b] for b in set(hb))
    mask = np.ones(len(p), bool)
    mask[[0, k] + hb] = False
    pn = p[mask].sum() * (len(p) - 1) / max(mask.sum(), 1)
    spur = np.delete(p, [0, k]).max()          # largest bin other than DC and the tone
    amp = np.sqrt(ps) * 2.0 / n
    sinad = 10 * np.log10(ps / (pn + ph))
    return dict(
        amplitude=amp,
        dbfs=20 * np.log10(amp / full_scale_peak),
        snr_db=10 * np.log10(ps / pn),
        thd_db=10 * np.log10(ph / ps) if ph > 0 else -np.inf,
        sinad_db=sinad,
        sfdr_db=10 * np.log10(ps / spur),
        enob=(sinad - 1.76) / 6.02,
    )


def spectrum_dbfs(x, full_scale_peak):
    """Single-sided amplitude spectrum in dBFS (coherent, no window)."""
    x = np.asarray(x, float)
    n = len(x)
    a = np.abs(np.fft.rfft(x - x.mean())) * 2.0 / n
    return 20 * np.log10(np.maximum(a, 1e-12) / full_scale_peak)


def crossing(freqs, gain_db, level_db, rising):
    """Frequencies where gain_db crosses level_db (log-f linear interpolation)."""
    out = []
    lf = np.log10(freqs)
    for i in range(len(freqs) - 1):
        a, b = gain_db[i] - level_db, gain_db[i + 1] - level_db
        if (rising and a < 0 <= b) or ((not rising) and a >= 0 > b):
            t = a / (a - b)
            out.append(10 ** (lf[i] + t * (lf[i + 1] - lf[i])))
    return out


def linfit(xv, yv):
    """Least-squares y = g*x + o; returns g, o, max residual."""
    xv, yv = np.asarray(xv, float), np.asarray(yv, float)
    g, o = np.polyfit(xv, yv, 1)
    return float(g), float(o), float(np.abs(yv - (g * xv + o)).max())
