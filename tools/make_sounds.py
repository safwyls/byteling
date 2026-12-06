#!/usr/bin/env python3
"""Byteling sounds for the AMOLED-1.8's speaker.

    make_sounds.py --packs DIR     cut sounds/src/*.wav from the unzipped packs (needs ffmpeg)
    make_sounds.py --image OUT     build the sounds image the board reads (needs numpy only)

sounds/sounds.txt says which file each sound comes from. --packs decodes it, makes it mono 16 kHz,
takes out rumble the little speaker can't play, trims silence off effects and evens out loudness,
then writes sounds/src/<name>.wav (16-bit). Those files are what's kept in the repo.

--image packs sounds/src into one file, flashed at 0x310000 (the unused second app slot of the
app3M_fat9M_16MB layout; Byteling has no over-the-air updates):

    header   "BYSN", u16 version 1, u16 count, u32 total bytes, u32 sample rate, 16 bytes spare
    entries  count x { char name[16]; u32 offset; u32 samples; u8 codec; u8 loop; i16 first;
                       u32 bytes }   (32 bytes)
    data     effects as 16-bit PCM (codec 0); music as 8-bit mu-law (G.711, codec 2), half the
             size of PCM and about 37 dB of signal to noise. (IMA ADPCM would be half again, but
             it smears these square-wave tunes: about 15 dB.)
"""
import argparse
import os
import shutil
import struct
import subprocess
import sys
import wave

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SND = os.path.join(ROOT, "sounds")
SRC = os.path.join(SND, "src")
RATE = 16000


def read_list():
    rows = []
    for line in open(os.path.join(SND, "sounds.txt"), encoding="utf-8"):
        line = line.split("#")[0].strip()
        if not line:
            continue
        name, rest = line.split(None, 1)
        gain = drive = 0.0
        if " drive=" in rest:
            rest, d = rest.rsplit(" drive=", 1)
            drive = float(d)
        if " gain=" in rest:
            rest, g = rest.rsplit(" gain=", 1)
            gain = float(g)
        # "a + b" plays b after a; "a & b" plays them together (layered from the start).
        files = [[f.strip() for f in part.split(" & ")] for part in rest.split(" + ")]
        if len(name) > 15:
            sys.exit(f"{name}: names are at most 15 characters")
        rows.append((name, files, gain, drive))
    return rows


# ---- --packs: decode, clean up, write sounds/src -----------------------------------------------

def find(packs, fname):
    hits = []
    for d, _, files in os.walk(packs):
        if fname in files:
            hits.append(os.path.join(d, fname))
    if not hits:
        sys.exit(f"not found under {packs}: {fname}")
    return sorted(hits, key=len)[0]


def decode(path):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-ac", "1", "-ar", str(RATE), "-f", "f32le", "-"],
                         capture_output=True, check=True).stdout
    return np.frombuffer(raw, dtype=np.float32).astype(np.float64)


def highpass(x, fc=220.0):
    # Two first-order passes: a gentle cut below ~220 Hz, where the speaker only buzzes.
    a = np.exp(-2 * np.pi * fc / RATE)
    for _ in range(2):
        y = np.empty_like(x)
        prev_x = prev_y = 0.0
        for i, v in enumerate(x):
            prev_y = a * (prev_y + v - prev_x)
            prev_x = v
            y[i] = prev_y
        x = y
    return x


def trim(x):
    a = np.abs(x)
    if a.max() <= 0:
        return x
    on = np.nonzero(a > a.max() * 0.01)[0]
    x = x[on[0]:on[-1] + 1]
    fade = min(len(x), int(0.006 * RATE))
    if fade:
        x[-fade:] *= np.linspace(1, 0, fade)
    return x


def level(x, rms_db, peak_db=-1.0):
    rms = np.sqrt(np.mean(x ** 2)) if len(x) else 0
    if rms <= 0:
        return x
    g = 10 ** (rms_db / 20) / rms
    g = min(g, 10 ** (peak_db / 20) / np.abs(x).max())
    return x * g


def layer(xs):
    # Mixed from the start, each at the level it has in its pack.
    out = np.zeros(max(len(x) for x in xs))
    for x in xs:
        out[:len(x)] += x
    return out


def cut(packs, only=None):
    if not shutil.which("ffmpeg"):
        sys.exit("--packs needs ffmpeg on the PATH")
    os.makedirs(SRC, exist_ok=True)
    for name, files, gain, drive in read_list():
        if only and name not in only:
            continue
        music = name.startswith("mus_")
        parts = []
        for group in files:
            x = layer([decode(find(packs, f)) for f in group])
            if not music:
                x = trim(highpass(x))
            parts.append(x)
            parts.append(np.zeros(int(0.02 * RATE)))
        x = np.concatenate(parts[:-1])
        if music:
            # Filtered as a loop (the end run in ahead of the start), so the loop point stays seamless.
            run_in = min(len(x), RATE // 2)
            x = highpass(np.concatenate([x[-run_in:], x]))[run_in:]
            x = level(x, -17.0)   # under the effects
        else:
            if drive:
                # Soft saturation: the peaks come down and the body comes up, so a short hit sounds
                # bigger on the little speaker at the same peak level.
                k = 10 ** (drive / 20)
                x = np.tanh(x / np.abs(x).max() * k) / np.tanh(k)
            x = level(x, -15.0 + gain)   # a gain is a louder target, still under the peak limit
            gain = 0.0
        x *= 10 ** (gain / 20)
        pcm = np.clip(np.round(x * 32767), -32768, 32767).astype("<i2")
        with wave.open(os.path.join(SRC, name + ".wav"), "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(RATE)
            w.writeframes(pcm.tobytes())
        print(f"{name:12s} {len(pcm) / RATE:6.2f}s  {' + '.join(' & '.join(g) for g in files)}")


# ---- --image: pack sounds/src ------------------------------------------------------------------

def mulaw_encode(pcm):
    BIAS, CLIP = 0x84, 32635
    out = bytearray(len(pcm))
    for i, s in enumerate(pcm.tolist()):
        sign = 0x80 if s < 0 else 0
        s = min(CLIP, -s if s < 0 else s) + BIAS
        exp = 7
        mask = 0x4000
        while exp > 0 and not (s & mask):
            exp -= 1
            mask >>= 1
        mant = (s >> (exp + 3)) & 0x0F
        out[i] = ~(sign | (exp << 4) | mant) & 0xFF
    return bytes(out)


def build_image(out_path):
    rows = read_list()
    datas, entries = [], []
    hdr_len = 32 + 32 * len(rows)
    off = hdr_len
    for name, _, _, _ in rows:
        path = os.path.join(SRC, name + ".wav")
        with wave.open(path) as w:
            if w.getnchannels() != 1 or w.getsampwidth() != 2 or w.getframerate() != RATE:
                sys.exit(f"{path}: must be mono 16-bit {RATE} Hz (run --packs)")
            pcm = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2")
        music = name.startswith("mus_")
        if music:
            first = int(pcm[0])
            data = mulaw_encode(pcm)
        else:
            first = 0
            data = pcm.tobytes()
        data += b"\0" * (-len(data) % 4)
        entries.append(struct.pack("<16sIIBBhI", name.encode(), off, len(pcm), 2 if music else 0,
                                   1 if music else 0, first, len(data)))
        datas.append(data)
        off += len(data)
    head = struct.pack("<4sHHII16s", b"BYSN", 1, len(rows), off, RATE, b"")
    blob = head + b"".join(entries) + b"".join(datas)
    assert len(blob) == off
    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(blob)
    print(f"{out_path}: {len(rows)} sounds, {off / 1024:.0f} KB (the slot holds 3072 KB)")
    if off > 3 * 1024 * 1024:
        sys.exit("too big for the 3 MB slot")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--packs", help="folder with the unzipped sound packs")
    ap.add_argument("--image", help="write the board's sounds image here")
    ap.add_argument("--only", help="with --packs: cut just these sounds (comma-separated names)")
    a = ap.parse_args()
    if not a.packs and not a.image:
        ap.error("give --packs and/or --image")
    if a.packs:
        cut(a.packs, set(a.only.split(",")) if a.only else None)
    if a.image:
        build_image(a.image)


if __name__ == "__main__":
    main()
