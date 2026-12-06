"""Fiverb control-behaviour tests.

Renders the engine offline (tests/render.cpp) and measures whether each of the
five controls does what its words promise, monotonically and audibly, while the
others stay put. Also checks stability, levels and automation.

Usage: python tests/measure.py <path-to-fiverb_render>
"""
import os
import subprocess
import sys
import tempfile

import numpy as np
from scipy import signal

RENDER = sys.argv[1] if len(sys.argv) > 1 else "./fiverb_render"
FS = 48000
TMP = tempfile.mkdtemp()
DEFAULT = dict(space=0.5, surface=0.5, distance=0.5, texture=0.3, motion=0.3)
STEPS = [0.0, 0.25, 0.5, 0.75, 1.0]
failures = []


def render(dims, sig="impulse", seconds=4.0, wet_only=True, fs=FS):
    out = os.path.join(TMP, "o.f32")
    args = [RENDER] + [str(dims[k]) for k in ("space", "surface", "distance", "texture", "motion")]
    args += ["1" if wet_only else "0", str(seconds), sig, str(fs), out]
    subprocess.run(args, check=True)
    x = np.fromfile(out, dtype=np.float32).reshape(-1, 2)
    return x


def with_(**kw):
    d = dict(DEFAULT)
    d.update(kw)
    return d


def rt60(ir, fs=FS, band=None):
    x = ir.mean(axis=1).astype(np.float64)
    if band:
        sos = signal.butter(4, band, btype="band", fs=fs, output="sos")
        x = signal.sosfilt(sos, x)
    e = np.cumsum((x ** 2)[::-1])[::-1]
    e_db = 10 * np.log10(e / e[0] + 1e-30)
    i5 = np.argmax(e_db <= -5)
    i25 = np.argmax(e_db <= -25)
    if i25 <= i5:
        return float("nan")
    t = np.arange(len(x)) / fs
    slope, _ = np.polyfit(t[i5:i25], e_db[i5:i25], 1)  # T20 extrapolated
    return -60.0 / slope


def centroid(x, fs=FS):
    m = x.mean(axis=1)
    f, p = signal.welch(m, fs, nperseg=4096)
    return float((f * p).sum() / p.sum())


def onset_ms(ir, fs=FS):
    a = np.abs(ir).max(axis=1)
    return 1000.0 * np.argmax(a > 0.02 * a.max()) / fs


def echo_density(ir, fs=FS, t0=0.01, t1=0.12):
    """Abel & Huang normalized echo density, averaged over t0..t1 (1 = Gaussian/dense)."""
    x = ir.mean(axis=1)
    win = int(0.02 * fs)
    w = np.hanning(win)
    w /= w.sum()
    vals = []
    for c in range(int(t0 * fs), int(t1 * fs), win // 4):
        seg = x[c:c + win]
        if len(seg) < win:
            break
        sd = np.sqrt((w * seg ** 2).sum())
        if sd == 0:
            continue
        vals.append((w * (np.abs(seg) > sd)).sum() / 0.3173)
    return float(np.mean(vals))


def mod_spread(x, fs=FS):
    """Steady 1 kHz tone through the reverb: RMS frequency spread (Hz) of the output
    around 1 kHz. A time-invariant (unmodulated) reverb keeps everything at exactly 1 kHz."""
    tail = x[int(2.0 * fs):int(6.0 * fs)].mean(axis=1)
    spec = np.abs(np.fft.rfft(tail * np.hanning(len(tail)))) ** 2
    f = np.fft.rfftfreq(len(tail), 1 / fs)
    band = np.abs(f - 1000) < 80
    return float(np.sqrt((spec[band] * (f[band] - 1000) ** 2).sum() / spec[band].sum()))


def slow_pitch_drift(x, fs=FS):
    """Steady 1 kHz tone through the reverb: how far the tone's centre frequency wanders
    (Hz, std) when tracked in 0.5 s windows. Fast beating between closely spaced partials
    (chorus richness) averages out over 0.5 s; a slow sharp-and-flat sway (vibrato, seasick
    drift) does not. Calibration: a single tone with vibrato scores ~1.0 x its spread
    (see mod_spread); a static chorus cloud with no movement at all scores ~0.3-0.45."""
    m = x[int(2.0 * fs):].mean(axis=1)
    n, hop = int(0.5 * fs), 512
    w = np.hanning(n)
    f = np.fft.rfftfreq(n, 1 / fs)
    band = np.abs(f - 1000) < 80
    cents = []
    for i in range(0, len(m) - n, hop):
        p = np.abs(np.fft.rfft(m[i:i + n] * w))[band] ** 2
        cents.append((f[band] * p).sum() / p.sum())
    return float(np.std(cents))


def onset_grain(ir, fs=FS):
    """How much single reflections stick out of the first 150 ms of the reverb: kurtosis of
    the (>1 kHz) impulse response divided by its own 20 ms envelope. Smooth, noise-like
    diffusion scores 3 (Gaussian); distinct clicks and echoes push it up."""
    sos = signal.butter(4, 1000, btype="high", fs=fs, output="sos")
    onset = int(np.argmax(np.abs(ir).max(axis=1) > 1e-4))
    w = np.hanning(int(0.02 * fs) + 1)
    w /= w.sum()
    k = []
    for c in (0, 1):
        x = signal.sosfilt(sos, ir[:, c])[onset:onset + int(0.15 * fs)]
        env = np.sqrt(np.maximum(0.0, signal.convolve(x ** 2, w, mode="same"))) + 1e-20
        z = x / env
        k.append(np.mean(z ** 4) / np.mean(z ** 2) ** 2)
    return float(np.mean(k))


def drr_db(ir, fs=FS):
    x = ir.mean(axis=1)
    n = int(0.0005 * fs)
    return 10 * np.log10((x[:n] ** 2).sum() / ((x[n:] ** 2).sum() + 1e-30))


def rms_db(x):
    return 20 * np.log10(np.sqrt((x ** 2).mean()) + 1e-30)


def check(name, values, increasing=True, min_range=None):
    v = np.array(values)
    d = np.diff(v)
    mono = np.all(d > 0) if increasing else np.all(d < 0)
    rng = abs(v[-1] - v[0])
    ok = mono and (min_range is None or rng >= min_range)
    print(f"  {'PASS' if ok else 'FAIL'}  {name}: " + "  ".join(f"{x:.3g}" for x in v))
    if not ok:
        failures.append(name)


def check_bound(name, ok, detail):
    print(f"  {'PASS' if ok else 'FAIL'}  {name}: {detail}")
    if not ok:
        failures.append(name)


print("\nSPACE  Closet -> Cathedral")
irs = [render(with_(space=s), seconds=30) for s in STEPS]
check("RT60 (s) grows", [rt60(x) for x in irs], min_range=4.0)
check("early-reflection spread / onset of tail grows (pre-delay ms, near-ish)",
      [onset_ms(render(with_(space=s, distance=0.2))) for s in STEPS], min_range=10)
noise = [render(with_(space=s), sig="noise", seconds=3) for s in STEPS]
lv = [rms_db(x[int(0.5 * FS):int(1.0 * FS)]) for x in noise]
check_bound("steady-state wet loudness stays within 3 dB across Space", max(lv) - min(lv) < 3,
            "  ".join(f"{x:.1f}" for x in lv))

print("\nSURFACE  Velvet -> Glass")
irs = [render(with_(surface=u), seconds=8) for u in STEPS]
check("tail brightness (spectral centroid Hz) rises", [centroid(x[int(0.05 * FS):]) for x in irs], min_range=800)
ratios = [rt60(x, band=(2800, 5600)) / rt60(x, band=(350, 700)) for x in irs]
check("HF/LF decay ratio rises", ratios, min_range=0.4)
check_bound("RT60 at mids stays similar (within 35%)",
            np.ptp([rt60(x, band=(350, 700)) for x in irs]) / np.mean([rt60(x, band=(350, 700)) for x in irs]) < 0.35,
            "  ".join(f"{rt60(x, band=(350, 700)):.2f}" for x in irs))

print("\nDISTANCE  Near -> Far")
irs = [render(with_(distance=d), wet_only=False, seconds=6) for d in STEPS]
check("direct-to-reverb ratio (dB) falls", [drr_db(x) for x in irs], increasing=False, min_range=15)
check("pre-delay (ms) shrinks", [onset_ms(render(with_(distance=d))) for d in STEPS], increasing=False, min_range=8)

print("\nTEXTURE  Mist -> Gravel")
irs = [render(with_(texture=t), seconds=3) for t in STEPS]
check("echo density falls (sparser, grainier)", [echo_density(x) for x in irs], increasing=False, min_range=0.15)
grain = [onset_grain(render(with_(texture=0.0, space=s), seconds=1)) for s in (0.25, 0.5, 0.8)]
check_bound("Mist is a smooth swell from the start: onset grain < 3.5 (noise = 3; Space 25/50/80%)",
            max(grain) < 3.5, "  ".join(f"{g:.2f}" for g in grain))

print("\nMOTION  Frozen -> Breathing")
xs = [render(with_(motion=m, space=0.7), sig="sine", seconds=6) for m in STEPS]
check("movement (Hz spread around a 1 kHz tone) rises", [mod_spread(x) for x in xs], min_range=3.0)
ratios = []
for m in (0.75, 1.0):
    x = render(with_(motion=m, space=0.7), sig="sine", seconds=12)
    ratios.append(slow_pitch_drift(x) / mod_spread(x))
check_bound("moves without vibrato: slow pitch drift < 35% of the movement (Motion 75%, 100%)",
            max(ratios) < 0.35, "  ".join(f"{r:.2f}" for r in ratios))

print("\nSTABILITY & SAFETY")
worst = 0.0
for corner in [dict(space=a, surface=b, distance=1, texture=c, motion=m)
               for a in (0, 1) for b in (0, 1) for c in (0, 1) for m in (0, 1)]:
    x = render(corner, seconds=40)
    finite = np.all(np.isfinite(x))
    peak = np.abs(x).max()
    end = np.abs(x[-FS:]).max()
    worst = max(worst, peak)
    if not finite or end > 1e-3:
        failures.append(f"corner {corner}")
        print(f"  FAIL  corner {corner}: finite={finite} peak={peak:.3f} end={end:.2e}")
check_bound("all 16 corners finite and fully decayed after 40 s", not any(f.startswith("corner") for f in failures),
            f"worst peak {worst:.3f}")
x = render(DEFAULT, sig="sweep", seconds=20)
hp = signal.sosfilt(signal.butter(6, 6000, btype="high", fs=FS, output="sos"), x[:, 0])[FS // 10:]
check_bound("automation stress (all five moving): finite, bounded",
            np.all(np.isfinite(x)) and np.abs(x).max() < 4.0, f"peak {np.abs(x).max():.3f}")
hf_db = 20 * np.log10(np.abs(hp).max() / np.abs(x[:, 0]).max())
check_bound("automation stress: no clicks or zipper noise (peak >6 kHz vs signal)", hf_db < -60, f"{hf_db:.1f} dB")
for fs in (44100, 96000, 192000):
    a = render(with_(space=0.6), seconds=20, fs=fs)
    ref = rt60(render(with_(space=0.6), seconds=20), band=(200, 4000))
    got = rt60(a, fs=fs, band=(200, 4000))
    check_bound(f"RT60 (200 Hz-4 kHz) consistent at {fs} Hz", abs(got - ref) / ref < 0.05, f"{got:.2f} s vs {ref:.2f} s at 48 kHz")

print()
if failures:
    print(f"{len(failures)} FAILED: {failures}")
    sys.exit(1)
print("ALL PASSED")
