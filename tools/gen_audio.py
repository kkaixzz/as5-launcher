#!/usr/bin/env python3
"""
AS5 audio generator.

Every sound AS5 plays is synthesised here from scratch (additive and FM
synthesis, filtered noise, envelopes and a convolution reverb built from
seeded noise). Nothing is sampled or copied from any console or product.
The output is deterministic: the same script always writes the same files.

Output: 16-bit PCM WAV, 48 kHz. UI sounds are mono, boot, power and
ambient music are stereo. Files go to assets/audio/{boot,nav,system,ambient}.

Usage:  python3 tools/gen_audio.py            (needs numpy)
        python3 tools/gen_audio.py --check    (only report what exists)
"""
import os
import sys
import wave

import numpy as np

SR = 48000
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "assets", "audio")
TAU = 2.0 * np.pi


# ---------------------------------------------------------------- helpers
def t_axis(dur):
    return np.arange(int(round(dur * SR))) / SR


def note(semi, root=146.832):
    """Frequency of `semi` semitones above `root` (default D3)."""
    return root * 2.0 ** (semi / 12.0)


def env_ad(t, atk, dec):
    a = 1.0 - np.exp(-t / max(atk, 1e-4))
    return a * np.exp(-t / max(dec, 1e-4))


def raised_cos(n, rising=True):
    x = 0.5 - 0.5 * np.cos(np.linspace(0.0, np.pi, n))
    return x if rising else x[::-1]


def place(buf, sig, start):
    """Mix `sig` into `buf` (1-D or 2-D [ch, n]) starting at sample `start`."""
    if start >= buf.shape[-1]:
        return
    n = min(sig.shape[-1], buf.shape[-1] - start)
    buf[..., start:start + n] += sig[..., :n]


def fft_filter(x, lo, hi, soft=0.15):
    """Smooth band-pass in the frequency domain (lo/hi in Hz)."""
    X = np.fft.rfft(x)
    f = np.fft.rfftfreq(x.shape[-1], 1.0 / SR)
    m = np.ones_like(f)
    if lo > 0:
        m *= 1.0 / (1.0 + (lo / np.maximum(f, 1e-3)) ** 4)
    if hi > 0:
        m *= 1.0 / (1.0 + (f / hi) ** 4)
    return np.fft.irfft(X * m, n=x.shape[-1])


def fft_convolve(x, h):
    n = x.shape[-1] + h.shape[-1] - 1
    N = 1 << int(np.ceil(np.log2(n)))
    return np.fft.irfft(np.fft.rfft(x, N) * np.fft.rfft(h, N), N)[:n]


def make_ir(seconds, seed, bright=7000.0, predelay=0.012):
    rng = np.random.default_rng(seed)
    t = t_axis(seconds)
    ir = rng.standard_normal(t.size) * np.exp(-t * 6.9 / seconds)
    ir = fft_filter(ir, 120.0, bright)
    pd = np.zeros(int(predelay * SR))
    ir = np.concatenate([pd, ir])
    return ir / np.sqrt(np.sum(ir * ir) + 1e-12)


def reverb(x, seconds, mix, seed, stereo=True, bright=7000.0):
    """Returns [2, n] (stereo) or [n] (mono) with the tail appended."""
    if x.ndim == 1:
        x = np.vstack([x, x]) if stereo else x[None, :]
    chans = []
    for c in range(x.shape[0]):
        ir = make_ir(seconds, seed + 17 * c, bright)
        wet = fft_convolve(x[c], ir) * 0.5
        dry = np.concatenate([x[c], np.zeros(wet.size - x.shape[-1])])
        chans.append(dry * (1.0 - mix) + wet * mix)
    out = np.vstack(chans)
    return out if stereo else out[0]


def fade_out(x, seconds):
    n = min(int(seconds * SR), x.shape[-1])
    x[..., -n:] *= raised_cos(n, rising=False)
    return x


def trim_silence(x, thresh=1e-4):
    mag = np.abs(x) if x.ndim == 1 else np.max(np.abs(x), axis=0)
    idx = np.nonzero(mag > thresh)[0]
    end = idx[-1] + 1 if idx.size else 1
    return x[..., :end]


def normalize(x, peak):
    p = np.max(np.abs(x))
    return x * (peak / p) if p > 0 else x


def write_wav(rel, x):
    path = os.path.join(OUT, rel)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if x.ndim == 1:
        ch, data = 1, x
    else:
        ch, data = x.shape[0], x.T.reshape(-1)
    pcm = np.clip(np.round(data * 32767.0), -32768, 32767).astype("<i2")
    with wave.open(path, "wb") as w:
        w.setnchannels(ch)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(pcm.tobytes())
    print("  %-34s %6.2f s  %d ch  %7.1f KB" % (rel, x.shape[-1] / SR, ch, os.path.getsize(path) / 1024.0))


# ---------------------------------------------------------- instruments
def bell(freq, dur, atk=0.004, dec=0.6, ratio=3.5, index=1.4, idx_dec=0.25, bright=0.3):
    """Soft FM bell: carrier + one modulator whose depth decays."""
    t = t_axis(dur)
    mod = index * np.exp(-t / idx_dec) * np.sin(TAU * freq * ratio * t)
    sig = np.sin(TAU * freq * t + mod) + bright * np.sin(TAU * freq * 2.0 * t + 0.5 * mod)
    return sig * env_ad(t, atk, dec)


def blip(f0, f1, dur, atk=0.002, dec=0.05, h2=0.18):
    """Short pitched UI tone with an exponential glide f0 -> f1."""
    t = t_axis(dur)
    f = f0 * (f1 / f0) ** (t / dur)
    ph = TAU * np.cumsum(f) / SR
    sig = np.sin(ph) + h2 * np.sin(2.0 * ph)
    return sig * env_ad(t, atk, dec)


def air(dur, lo, hi, seed, atk=0.01, dec=0.08):
    rng = np.random.default_rng(seed)
    t = t_axis(dur)
    return fft_filter(rng.standard_normal(t.size), lo, hi) * env_ad(t, atk, dec)


def pad_voice(freq, dur, seed, atk, rel, bright=0.35, detune_cents=7.0, glide=1.0, glide_time=1.0):
    """Three slightly detuned additive voices with a slow amplitude drift."""
    rng = np.random.default_rng(seed)
    t = t_axis(dur)
    out = np.zeros(t.size)
    if glide != 1.0:
        gl = glide + (1.0 - glide) * np.clip(t / glide_time, 0.0, 1.0) ** 0.7
    else:
        gl = 1.0
    for k, cents in enumerate((-detune_cents, 0.0, detune_cents)):
        f = freq * 2.0 ** (cents / 1200.0) * gl
        ph = TAU * np.cumsum(np.broadcast_to(f, t.shape)) / SR + rng.uniform(0, TAU)
        v = np.sin(ph) + bright * np.sin(2.0 * ph) + 0.45 * bright * bright * np.sin(3.0 * ph)
        lfo = 1.0 + 0.18 * np.sin(TAU * rng.uniform(0.05, 0.13) * t + rng.uniform(0, TAU))
        out += v * lfo
    env = np.ones(t.size)
    na, nr = int(atk * SR), int(rel * SR)
    na, nr = min(na, t.size), min(nr, t.size)
    env[:na] *= raised_cos(na, True)
    env[t.size - nr:] *= raised_cos(nr, False)
    return out * env / 3.0


def pan(x, p):
    """Equal-power pan, p in -1..1."""
    a = (p + 1.0) * 0.25 * np.pi
    return np.vstack([x * np.cos(a), x * np.sin(a)])


# --------------------------------------------------------------- sounds
MOTIF = (440.0, 659.255, 739.989)  # A4, E5, F#5: the AS5 three-note signature


def make_boot():
    dur = 5.0
    buf = np.zeros((2, int(dur * SR)))
    # rising pad: D3 A3 E4 F#4, gliding up from slightly flat while it swells
    for i, semi in enumerate((0, 7, 14, 16)):
        v = pad_voice(note(semi), 4.2, 100 + i, atk=1.6, rel=1.6, bright=0.25 + 0.05 * i,
                      glide=0.94, glide_time=1.8)
        place(buf, pan(v * 0.22, (-0.5, 0.5, -0.25, 0.3)[i]), 0)
    # motif
    for i, (f, at) in enumerate(zip(MOTIF, (0.85, 1.25, 1.65))):
        b = bell(f, 2.4, dec=0.9 if i < 2 else 1.4, index=1.2, ratio=3.0)
        place(buf, pan(b * (0.36 if i < 2 else 0.42), (-0.25, 0.15, 0.0)[i]), int(at * SR))
    # shimmer: high partials of D with a light tremolo, swelling after the motif
    rng = np.random.default_rng(7)
    t = t_axis(2.6)
    sh = np.zeros(t.size)
    for k in range(10):
        f = 1174.66 * (1 + k * 0.5) * 2.0 ** (rng.uniform(-4, 4) / 1200.0)
        trem = 0.6 + 0.4 * np.sin(TAU * rng.uniform(5.0, 9.0) * t + rng.uniform(0, TAU))
        sh += np.sin(TAU * f * t + rng.uniform(0, TAU)) * trem / (1 + 0.4 * k)
    sh *= raised_cos(t.size, True) ** 2 * np.exp(-t / 1.4) * 2.0
    sh += air(2.6, 5000, 12000, 8, atk=0.6, dec=0.8) * 0.6
    place(buf, np.vstack([sh, np.roll(sh, 211)]) * 0.07, int(1.9 * SR))
    out = reverb(buf, 2.8, 0.38, 11)
    out = out[:, :int(5.0 * SR)]
    return normalize(fade_out(out, 0.9), 0.85)


def make_boot_ambience():
    dur = 8.0
    buf = np.zeros((2, int(dur * SR)))
    for i, semi in enumerate((-12, 0, 7, 16)):
        v = pad_voice(note(semi), dur, 200 + i, atk=2.5, rel=3.0, bright=0.2)
        place(buf, pan(v * 0.25, (-0.3, 0.3, -0.6, 0.6)[i]), 0)
    out = reverb(buf, 3.0, 0.35, 21)[:, :int(dur * SR)]
    return normalize(fade_out(out, 2.0), 0.45)


def ui(sig, verb=0.35, mix=0.14, seed=31, peak=0.5):
    out = reverb(sig, verb, mix, seed, stereo=False, bright=9000.0)
    out = trim_silence(normalize(out, 1.0), 3e-4)
    return normalize(fade_out(out, min(0.02, out.size / SR / 3)), peak)


def make_move():
    s = blip(1661.2, 1600.0, 0.07, dec=0.02, h2=0.04) + 0.12 * blip(4983.6, 4900.0, 0.07, dec=0.01, h2=0.0)
    s += 0.12 * air(0.07, 2500, 7000, 41, atk=0.001, dec=0.006)
    return ui(s, 0.22, 0.1, 32, 0.3)


def make_select():
    s = blip(988.0, 1046.5, 0.16, dec=0.05) * 0.8
    b = np.zeros(int(0.2 * SR))
    place(b, s, 0)
    place(b, blip(1479.98, 1567.98, 0.14, dec=0.05) * 0.6, int(0.035 * SR))
    return ui(b, 0.4, 0.15, 33, 0.45)


def make_back():
    b = np.zeros(int(0.2 * SR))
    place(b, blip(1318.5, 1244.5, 0.12, dec=0.04) * 0.6, 0)
    place(b, blip(880.0, 830.6, 0.14, dec=0.05) * 0.7, int(0.04 * SR))
    return ui(b, 0.35, 0.14, 34, 0.42)


def make_tab():
    s = air(0.16, 1800, 7000, 45, atk=0.03, dec=0.05) * 0.5
    place(s, blip(1760.0, 1975.5, 0.12, dec=0.03) * 0.35, int(0.01 * SR))
    return ui(s, 0.3, 0.15, 35, 0.36)


def sweep(f0, f1, dur, seed):
    rng = np.random.default_rng(seed)
    t = t_axis(dur)
    n = rng.standard_normal(t.size)
    # moving band-pass approximated by blending three static bands
    lo = fft_filter(n, f0 * 0.7, f0 * 1.4)
    hi = fft_filter(n, f1 * 0.7, f1 * 1.4)
    k = (t / dur) ** 1.2
    s = lo * (1 - k) + hi * k
    tone = blip(f0 * 0.5, f1 * 0.5, dur, atk=0.02, dec=dur * 0.6, h2=0.3) * 0.5
    return (s * 0.5 + tone) * raised_cos(t.size, True) ** 0.5 * np.exp(-t / (dur * 0.5))


def make_menu_open():
    return ui(sweep(700.0, 2400.0, 0.26, 51), 0.5, 0.2, 36, 0.42)


def make_menu_close():
    return ui(sweep(2200.0, 650.0, 0.24, 52), 0.5, 0.2, 37, 0.38)


def make_notification():
    b = np.zeros(int(0.9 * SR))
    place(b, bell(1318.5, 0.8, dec=0.35, index=0.9) * 0.6, 0)
    place(b, bell(1975.5, 0.8, dec=0.45, index=0.8) * 0.5, int(0.11 * SR))
    return ui(b, 0.9, 0.22, 38, 0.5)


def make_error():
    b = np.zeros(int(0.4 * SR))
    for i in range(2):
        t = t_axis(0.12)
        s = (np.sin(TAU * 196.0 * t) + 0.5 * np.sin(TAU * 293.7 * t) + 0.3 * np.sin(TAU * 392.0 * t))
        place(b, s * env_ad(t, 0.004, 0.05) * 0.6, int(i * 0.13 * SR))
    return ui(b, 0.4, 0.12, 39, 0.45)


def make_success():
    b = np.zeros(int(0.8 * SR))
    for i, f in enumerate((880.0, 1108.7, 1318.5)):
        place(b, bell(f, 0.6, dec=0.3, index=0.7, ratio=2.0) * 0.55, int(i * 0.07 * SR))
    return ui(b, 0.8, 0.2, 40, 0.48)


def make_login():
    b = np.zeros(int(1.3 * SR))
    for i, f in enumerate(MOTIF):
        place(b, bell(f, 0.9, dec=0.35 if i < 2 else 0.55, index=1.0, ratio=3.0) * 0.55, int(i * 0.11 * SR))
    place(b, pad_voice(note(12), 1.0, 300, 0.2, 0.7, bright=0.2) * 0.25, 0)
    return ui(b, 1.2, 0.25, 41, 0.5)


def make_logout():
    b = np.zeros(int(1.2 * SR))
    for i, f in enumerate(reversed(MOTIF)):
        place(b, bell(f * 0.5, 0.9, dec=0.35, index=0.8, ratio=3.0) * 0.55, int(i * 0.12 * SR))
    return ui(b, 1.0, 0.22, 42, 0.46)


def make_power_off():
    dur = 3.2
    buf = np.zeros((2, int(dur * SR)))
    for i, semi in enumerate((16, 14, 7, 0)):
        v = pad_voice(note(semi), 2.6, 400 + i, atk=0.08, rel=2.2, bright=0.25, glide=1.0)
        t = t_axis(2.6)
        v *= np.exp(-t / 0.9)
        place(buf, pan(v * 0.3, (0.4, -0.4, 0.2, -0.2)[i]), int(i * 0.14 * SR))
    place(buf, pan(bell(MOTIF[0] * 0.5, 2.0, dec=0.8, index=0.6), 0.0) * 0.3, int(0.05 * SR))
    out = reverb(buf, 2.5, 0.4, 43)[:, :int(dur * SR)]
    return normalize(fade_out(out, 1.2), 0.6)


CHORDS = (
    (0, 7, 14, 16),     # I add9
    (-3, 4, 7, 12),     # vi7
    (-7, 0, 4, 9),      # IV maj7 / 6
    (2, 9, 12, 16),     # ii9
    (-5, 2, 7, 9),      # V add9 (sus colour)
    (-8, -1, 4, 11),    # iii-ish colour
)
PENTA = (0, 2, 4, 7, 9, 12, 14, 16, 19, 21)


def make_ambient(seed, dur, root, cross=4.0, seg=9.0):
    """Slow evolving pads, sparse bells and air; loops seamlessly."""
    rng = np.random.default_rng(seed)
    total = dur + cross
    n = int(total * SR)
    buf = np.zeros((2, n))
    # pads
    last = -1
    t0 = -2.0
    while t0 < total:
        ci = int(rng.integers(len(CHORDS)))
        if ci == last:
            ci = (ci + 1 + int(rng.integers(len(CHORDS) - 1))) % len(CHORDS)
        last = ci
        length = seg + 4.0
        for j, semi in enumerate(CHORDS[ci]):
            v = pad_voice(note(semi, root), length, int(rng.integers(1 << 30)), atk=3.5, rel=4.0,
                          bright=0.18 + 0.06 * rng.random(), detune_cents=5.0 + 4.0 * rng.random())
            start = int(max(t0, 0.0) * SR)
            if t0 < 0:
                v = v[int(-t0 * SR):]
            place(buf, pan(v * 0.16, rng.uniform(-0.7, 0.7)), start)
        t0 += seg * rng.uniform(0.8, 1.15)
    # sparse bells from the pentatonic scale, never on a grid
    tb = rng.uniform(1.0, 3.0)
    while tb < total - 1.0:
        f = note(PENTA[int(rng.integers(len(PENTA)))] + 12, root)
        b = bell(f, 3.0, atk=0.01, dec=rng.uniform(0.8, 1.6), index=rng.uniform(0.3, 0.9), ratio=2.0, bright=0.15)
        place(buf, pan(b * rng.uniform(0.04, 0.08), rng.uniform(-0.8, 0.8)), int(tb * SR))
        tb += rng.uniform(2.2, 6.5)
    # air bed with slow movement
    t = t_axis(total)
    for c in range(2):
        a = fft_filter(np.random.default_rng(seed * 3 + c).standard_normal(n), 300, 2500)
        buf[c] += a * 0.012 * (0.6 + 0.4 * np.sin(TAU * 0.031 * t + c))
    out = reverb(buf, 3.6, 0.42, seed + 5)[:, :n]
    # seamless loop: fold the extra `cross` seconds onto the start (equal power)
    L, X = int(dur * SR), int(cross * SR)
    fin = np.sqrt(raised_cos(X, True))
    fout = np.sqrt(raised_cos(X, False))
    loop = out[:, :L].copy()
    loop[:, :X] = out[:, :X] * fin + out[:, L:L + X] * fout
    return normalize(loop, 0.55)


SOUNDS = [
    ("boot/as5_boot.wav", make_boot),
    ("boot/boot_ambience.wav", make_boot_ambience),
    ("nav/move.wav", make_move),
    ("nav/select.wav", make_select),
    ("nav/back.wav", make_back),
    ("nav/tab.wav", make_tab),
    ("system/menu_open.wav", make_menu_open),
    ("system/menu_close.wav", make_menu_close),
    ("system/notification.wav", make_notification),
    ("system/error.wav", make_error),
    ("system/success.wav", make_success),
    ("system/login.wav", make_login),
    ("system/logout.wav", make_logout),
    ("system/power_off.wav", make_power_off),
    ("ambient/ambient_1.wav", lambda: make_ambient(1001, 64.0, 146.832)),
    ("ambient/ambient_2.wav", lambda: make_ambient(2002, 56.0, 174.614)),
]


def main():
    if "--check" in sys.argv:
        missing = [r for r, _ in SOUNDS if not os.path.isfile(os.path.join(OUT, r))]
        print("missing:", ", ".join(missing) if missing else "none")
        return 1 if missing else 0
    print("AS5 audio -> %s" % OUT)
    for rel, fn in SOUNDS:
        write_wav(rel, fn())
    return 0


if __name__ == "__main__":
    sys.exit(main())
