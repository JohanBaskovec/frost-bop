#!/usr/bin/env python3
"""The menu's sounds, made from scratch (sines and envelopes):
  data/sound_9.ogg    moving to an item: a soft bubble blip, rising
  data/sound_10.ogg   picking one: a pop, then a little bell
Mono, 22050 Hz, like the game's other sounds. Needs numpy and libsndfile
(its Ogg Vorbis encoder, through ctypes).
  python3 tools/menu_sounds.py"""
import ctypes
import os

import numpy as np

RATE = 22050


def sweep(f0, f1, seconds):
    """A sine gliding from f0 to f1 Hz (exponentially), its phase going on smoothly."""
    t = np.arange(int(RATE * seconds)) / RATE
    freq = f0 * (f1 / f0) ** (t / seconds)
    return np.sin(2 * np.pi * np.cumsum(freq) / RATE)


def envelope(n, attack, decay):
    """Up in `attack` seconds, then down exponentially (time constant `decay`), to 0 at the end."""
    t = np.arange(n) / RATE
    env = np.minimum(t / attack, 1) * np.exp(-np.maximum(t - attack, 0) / decay)
    fade = np.minimum((n - np.arange(n)) / (0.004 * RATE), 1)   # (no click at the end)
    return env * fade


def tone(freq, seconds, attack, decay, partials=((1, 1.0),)):
    t = np.arange(int(RATE * seconds)) / RATE
    wave = sum(a * np.sin(2 * np.pi * freq * k * t) for k, a in partials)
    return wave * envelope(len(t), attack, decay)


def move():
    blip = sweep(720, 1180, 0.07)
    blip += 0.25 * sweep(1440, 2360, 0.07)   # (a little brighter)
    return 0.32 * blip * envelope(len(blip), 0.003, 0.018) / 1.25


def pick():
    pop = sweep(380, 900, 0.035) * envelope(int(RATE * 0.035), 0.002, 0.012)
    bell = tone(1318.5, 0.22, 0.003, 0.06, partials=((1, 1.0), (2, 0.35), (2.76, 0.18)))   # E6, and bell-like partials
    out = np.zeros(int(RATE * 0.25))
    out[:len(pop)] += 0.55 * pop
    start = int(RATE * 0.03)
    out[start:start + len(bell)] += 0.42 * bell / 1.53
    return out


# ----------------------------------------------------------- Ogg Vorbis out
class SF_INFO(ctypes.Structure):
    _fields_ = [('frames', ctypes.c_int64), ('samplerate', ctypes.c_int), ('channels', ctypes.c_int),
                ('format', ctypes.c_int), ('sections', ctypes.c_int), ('seekable', ctypes.c_int)]


def write_ogg(path, samples, quality=0.5):
    lib = ctypes.CDLL('libsndfile.so.1')
    lib.sf_open.restype = ctypes.c_void_p
    lib.sf_open.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.POINTER(SF_INFO)]
    lib.sf_writef_float.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int64]
    lib.sf_command.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_int]
    lib.sf_close.argtypes = [ctypes.c_void_p]
    lib.sf_strerror.restype = ctypes.c_char_p
    SFM_WRITE, SF_FORMAT_OGG, SF_FORMAT_VORBIS, SFC_SET_VBR_ENCODING_QUALITY = 0x20, 0x200000, 0x0060, 0x1300
    data = np.ascontiguousarray(np.clip(samples, -1, 1), np.float32)
    info = SF_INFO(0, RATE, 1, SF_FORMAT_OGG | SF_FORMAT_VORBIS, 0, 0)
    f = lib.sf_open(path.encode(), SFM_WRITE, ctypes.byref(info))
    if not f:
        raise OSError(f'{path}: {lib.sf_strerror(None).decode()}')
    q = ctypes.c_double(quality)
    lib.sf_command(f, SFC_SET_VBR_ENCODING_QUALITY, ctypes.byref(q), ctypes.sizeof(q))
    lib.sf_writef_float(f, data.ctypes.data, len(data))
    lib.sf_close(f)


if __name__ == '__main__':
    data = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'data')
    for name, samples in (('sound_9.ogg', move()), ('sound_10.ogg', pick())):
        write_ogg(os.path.join(data, name), samples)
        print(f'{name}: {len(samples) / RATE:.3f} s, peak {np.abs(samples).max():.2f}')
