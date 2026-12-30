#!/usr/bin/env python3
"""Makes the AS5 interface sounds: move, click, back, tab, window open and close.

Everything is computed here from sine waves and filtered noise. Nothing is
sampled from, or copied from, a console or another launcher. Run by ci/build.sh;
it writes 16-bit mono WAV files at 48 kHz into assets/audio.
"""
import os
import wave

import numpy as np

RATE = 48000
OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets", "audio")


def times(seconds):
    return np.arange(int(RATE * seconds)) / RATE


def sweep(t, start, end, speed):
    """A sine that glides from start to end Hz."""
    freq = end + (start - end) * np.exp(-t * speed)
    return np.sin(2 * np.pi * np.cumsum(freq) / RATE)


def decay(t, attack, fall):
    return np.minimum(1.0, t / attack) * np.exp(-t / fall)


def noise(t, low, high, seed):
    """Noise between low and high Hz, peak 1."""
    spectrum = np.fft.rfft(np.random.default_rng(seed).normal(size=len(t)))
    hz = np.fft.rfftfreq(len(t), 1 / RATE)
    band = np.exp(-(np.maximum(0, low - hz) / (low * 0.3)) ** 2 - (np.maximum(0, hz - high) / (high * 0.3)) ** 2)
    out = np.fft.irfft(spectrum * band, len(t))
    return out / np.max(np.abs(out))


def move():
    """A short, soft tick: it plays on every step, so it stays quiet and dry."""
    t = times(0.09)
    return sweep(t, 1150, 760, 90) * decay(t, 0.001, 0.013) + 0.18 * noise(t, 2500, 7000, 1) * decay(t, 0.0005, 0.004)


def select():
    """A round click with a bright fifth just after it."""
    t = times(0.26)
    late = np.maximum(0.0, t - 0.035)
    body = sweep(t, 700, 523.25, 60) * decay(t, 0.0015, 0.035)
    ring = np.sin(2 * np.pi * 783.99 * late) * decay(late, 0.004, 0.06) * (t >= 0.035)
    return body + 0.6 * ring + 0.12 * noise(t, 2000, 8000, 2) * decay(t, 0.0005, 0.005)


def back():
    """The click turned around: lower, falling."""
    t = times(0.2)
    return sweep(t, 620, 330, 28) * decay(t, 0.002, 0.045) + 0.1 * noise(t, 1200, 4000, 3) * decay(t, 0.001, 0.008)


def tab():
    """A tick inside a short breath of air."""
    t = times(0.2)
    air = noise(t, 1500, 5000, 4) * np.sin(np.pi * np.minimum(1, t / 0.14)) ** 2
    return sweep(t, 900, 1040, 40) * decay(t, 0.002, 0.03) + 0.22 * air


def window(opening):
    t = times(0.34)
    a, b = (300, 620) if opening else (620, 300)
    air = noise(t, 700, 3000, 5 if opening else 6) * np.sin(np.pi * np.minimum(1, t / 0.28)) ** 2
    return sweep(t, a, b, 14) * decay(t, 0.012, 0.07) + 0.3 * air


def write(name, sound, peak):
    fade = int(RATE * 0.008)
    sound = np.array(sound)
    sound[-fade:] *= np.linspace(1, 0, fade)
    sound *= peak / np.max(np.abs(sound))
    path = os.path.join(OUT, *name.split("/"))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(RATE)
        f.writeframes((sound * 32767).astype("<i2").tobytes())
    print(name, len(sound), "samples")


if __name__ == "__main__":
    write("nav/move.wav", move(), 0.34)
    write("nav/select.wav", select(), 0.5)
    write("nav/back.wav", back(), 0.45)
    write("nav/tab.wav", tab(), 0.42)
    write("system/menu_open.wav", window(True), 0.4)
    write("system/menu_close.wav", window(False), 0.36)
