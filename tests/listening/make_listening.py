"""Render a listening set: synthesized test sounds through Fiverb at many settings, as MP3.

Usage: python tests/listening/make_listening.py <fiverb_render> <out_dir>
Needs numpy, scipy and ffmpeg (with libmp3lame) on PATH.

Every source is run through each dimension at 0/25/50/75/100 (the other four held at the
baseline), through every factory preset, and dry. One global gain is applied to all files so
relative loudness between settings is preserved (loudness is part of what you judge).
"""
import json
import os
import subprocess
import sys
import tempfile

import numpy as np
from scipy import signal

FS = 48000
TAIL = 7.0
RENDER, OUT = sys.argv[1], sys.argv[2]
TMP = tempfile.mkdtemp()
rng = np.random.default_rng(7)

BASE = dict(space=50, surface=50, distance=50, texture=30, motion=30)
DIMS = ["space", "surface", "distance", "texture", "motion"]
STEPS = [0, 25, 50, 75, 100]
PRESETS = [  # keep in sync with source/Presets.h
    ("Late Chapel", [78, 30, 70, 15, 35]), ("Wooden Booth", [15, 25, 10, 30, 5]),
    ("Living Room", [30, 20, 35, 25, 15]), ("Tiled Stairwell", [40, 85, 50, 70, 10]),
    ("Concrete Garage", [55, 75, 60, 55, 20]), ("Glass Atrium", [70, 95, 55, 30, 30]),
    ("Underwater Hall", [90, 10, 85, 5, 90]), ("Old Spring Tank", [30, 70, 35, 95, 55]),
]


def t(sec):
    return np.arange(int(sec * FS)) / FS


def place(buf, x, at, pan=0.0):
    i = int(at * FS)
    n = min(len(x), len(buf) - i)
    gl, gr = np.cos((pan + 1) * np.pi / 4), np.sin((pan + 1) * np.pi / 4)
    buf[i:i + n, 0] += x[:n] * gl * np.sqrt(2)
    buf[i:i + n, 1] += x[:n] * gr * np.sqrt(2)


def drums():
    beat = 60 / 100
    buf = np.zeros((int(8 * beat * FS), 2))
    tt = t(0.6)
    kick = np.sin(2 * np.pi * np.cumsum(48 + 110 * np.exp(-tt / 0.04)) / FS) * np.exp(-tt / 0.18)
    kick[:60] += np.linspace(0.6, 0, 60) * rng.standard_normal(60) * 0.4
    ts = t(0.35)
    sn_noise = signal.sosfilt(signal.butter(2, [1200, 7000], "band", fs=FS, output="sos"), rng.standard_normal(len(ts)))
    snare = 0.55 * sn_noise * np.exp(-ts / 0.07) + 0.5 * np.sin(2 * np.pi * 190 * ts) * np.exp(-ts / 0.05)
    th = t(0.08)
    hat = signal.sosfilt(signal.butter(4, 7500, "high", fs=FS, output="sos"), rng.standard_normal(len(th))) * np.exp(-th / 0.015)
    for bar in range(2):
        o = bar * 4 * beat
        for k in (0, 1.5, 2.5 if bar == 1 else None):
            if k is not None:
                place(buf, 0.9 * kick, o + k * beat)
        for s in (1, 3):
            place(buf, 0.7 * snare, o + s * beat, pan=-0.05)
        for h in range(8):
            place(buf, (0.25 if h % 2 else 0.35) * hat, o + h * beat / 2, pan=0.35)
    return buf


def pluck():
    notes = [57, 60, 64, 67, 69, 67, 64, 72]  # A minor pentatonic-ish phrase
    buf = np.zeros((int(4.0 * FS), 2))
    for i, m in enumerate(notes):
        f = 440 * 2 ** ((m - 69) / 12)
        n = int(1.6 * FS)
        period = int(FS / f)
        ring = rng.uniform(-1, 1, period)
        out = np.zeros(n)
        for j in range(n):  # Karplus-Strong
            out[j] = ring[j % period]
            ring[j % period] = 0.4985 * (ring[j % period] + ring[(j + 1) % period])
        out *= np.exp(-np.arange(n) / (0.7 * FS))
        place(buf, 0.5 * out, 0.38 * i, pan=0.3 * np.sin(i))
    return buf


def voice():
    # Sung vowels a – o – i from a glottal pulse train through three formant resonators.
    phrases = [(220.0, (800, 1150, 2900)), (246.9, (450, 800, 2830)), (196.0, (300, 2300, 3000))]
    seg = 0.9
    tt = t(seg * len(phrases))
    f0 = np.zeros(len(tt))
    for k, (f, _) in enumerate(phrases):
        f0[int(k * seg * FS):int((k + 1) * seg * FS)] = f
    f0 = signal.lfilter([0.002], [1, -0.998], f0, zi=[f0[0] * 0.998])[0]
    f0 *= 1 + 0.012 * np.sin(2 * np.pi * 5.2 * tt) * np.clip(tt % seg / 0.3, 0, 1)
    phase = np.cumsum(f0) / FS
    src = signal.sawtooth(2 * np.pi * phase)
    src = signal.lfilter([1, -0.97], [1], src)  # brighten into a pulse-like source
    out = np.zeros(len(tt))
    for k, (_, forms) in enumerate(phrases):
        a, b = int(k * seg * FS), int((k + 1) * seg * FS)
        part = np.zeros(b - a)
        for fc, g in zip(forms, (1.0, 0.6, 0.25)):
            sos = signal.butter(2, [fc * 0.88, fc * 1.12], "band", fs=FS, output="sos")
            part += g * signal.sosfilt(sos, src[a:b])
        env = np.minimum(1, np.minimum(np.arange(b - a) / (0.06 * FS), (b - a - np.arange(b - a)) / (0.12 * FS)))
        out[a:b] = part * env
    out /= np.abs(out).max()
    buf = np.zeros((len(out), 2))
    place(buf, 0.45 * out, 0)
    return buf


def claps():
    buf = np.zeros((int(3.0 * FS), 2))
    tc = t(0.25)
    burst = signal.sosfilt(signal.butter(2, [900, 4000], "band", fs=FS, output="sos"), rng.standard_normal(len(tc)))
    env = np.zeros(len(tc))
    for k, dt in enumerate((0, 0.009, 0.018, 0.026)):
        i = int(dt * FS)
        env[i:] += (0.6 if k < 3 else 1.0) * np.exp(-(np.arange(len(tc) - i)) / FS / (0.006 if k < 3 else 0.05))
    clap = burst * env
    clap /= np.abs(clap).max()
    place(buf, 0.6 * clap, 0.05)
    place(buf, 0.6 * clap, 1.55, pan=0.1)
    return buf


SOURCES = {"drums": drums(), "pluck": pluck(), "voice": voice(), "claps": claps()}


def render(src, vals):
    inp, outp = os.path.join(TMP, "in.f32"), os.path.join(TMP, "out.f32")
    src.astype(np.float32).tofile(inp)
    args = [RENDER] + [str(v / 100) for v in vals] + ["0", str(TAIL), "file:" + inp, str(FS), outp]
    subprocess.run(args, check=True)
    return np.fromfile(outp, dtype=np.float32).reshape(-1, 2)


jobs = []  # (filename, source, values or None for dry)
for s in SOURCES:
    jobs.append((f"{s}-dry", s, None))
    for d in DIMS:
        for v in STEPS:
            vals = [BASE[k] for k in DIMS]
            vals[DIMS.index(d)] = v
            jobs.append((f"{s}-{d}-{v}", s, vals))
    for i, (_, vals) in enumerate(PRESETS):
        jobs.append((f"{s}-preset-{i}", s, vals))

audio = {}
for name, s, vals in jobs:
    if vals is None:
        x = np.concatenate([SOURCES[s], np.zeros((int(TAIL * FS), 2))])
    else:
        x = render(SOURCES[s], vals)
    fade = int(0.4 * FS)
    x[-fade:] *= np.linspace(1, 0, fade)[:, None]
    audio[name] = x

peak = max(np.abs(x).max() for x in audio.values())
gain = 10 ** (-1 / 20) / peak
print(f"global gain {20 * np.log10(gain):+.1f} dB (peak {peak:.3f})")

os.makedirs(os.path.join(OUT, "audio"), exist_ok=True)
for name, x in audio.items():
    wav = os.path.join(TMP, "x.wav")
    from scipy.io import wavfile
    wavfile.write(wav, FS, (np.clip(x * gain, -1, 1) * 32767).astype(np.int16))
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", wav, "-c:a", "libmp3lame", "-q:a", "4",
                    os.path.join(OUT, "audio", name + ".mp3")], check=True)

json.dump({"base": BASE, "steps": STEPS, "presets": [{"name": n, "values": v} for n, v in PRESETS],
           "sources": list(SOURCES)}, open(os.path.join(OUT, "manifest.json"), "w"), indent=1)
print(f"{len(audio)} files written to {OUT}")
