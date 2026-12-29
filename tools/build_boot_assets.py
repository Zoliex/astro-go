#!/usr/bin/env python3
"""
Astro-Go 8-bit retro boot animation asset pipeline (pure Python sprite grids).

Usage:
  py tools/build_boot_assets.py                  # Export sprite grids from boot_sprites.py, synth boot.wav, emit C header + previews
  py tools/build_boot_assets.py --from-sprites   # Rebuild C header from edited PNG grids in assets/boot_anim/sprites/
  py tools/build_boot_assets.py --keep-audio     # Reuse existing assets/boot_anim/audio/boot.wav
"""

from __future__ import annotations

import argparse
import math
import struct
import sys
import wave
from pathlib import Path
from typing import Dict, List, Tuple

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import boot_sprites  # noqa: E402

ASSET_DIR = ROOT / "assets" / "boot_anim"
SPRITES_DIR = ASSET_DIR / "sprites"
AUDIO_DIR = ASSET_DIR / "audio"
AUDIO_WAV = AUDIO_DIR / "boot.wav"
OUT_HEADER = ROOT / "launcher" / "main" / "boot_anim_assets.h"
PREVIEW_PNG = ASSET_DIR / "preview_spritesheet.png"
PREVIEW_SCENES_PNG = ASSET_DIR / "preview_scenes.png"
SCREENSHOT_LIFTOFF_PNG = ROOT / "assets" / "screenshots" / "boot_liftoff.png"

# (name, frame_w, frame_h, num_frames)
GRID_SPECS: List[Tuple[str, int, int, int]] = [
    ("rocket_grid",  25, 33, 2),
    ("flame_grid",   11, 15, 4),
    ("martian_grid", 18, 24, 4),
    ("launchpad",    76, 30, 1),
    ("moon",         36, 36, 1),
    ("saturn",       30, 16, 1),
    ("logo",         136, 34, 1),
]

IMA_INDEX_TABLE = [
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8,
]

IMA_STEP_TABLE = [
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
]


def rgb_to_rgb565_be(r: int, g: int, b: int) -> int:
    val = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
    return ((val & 0xFF) << 8) | ((val >> 8) & 0xFF)


def snap_rgb565(r: int, g: int, b: int) -> Tuple[int, int, int]:
    return (r & 0xF8, g & 0xFC, b & 0xF8)


def render_grid_from_matrices(frames: List[List[str]]) -> Image.Image:
    fh = len(frames[0])
    fw = len(frames[0][0])
    nf = len(frames)
    img = Image.new("RGBA", (fw * nf, fh), (0, 0, 0, 0))
    px = img.load()
    for fi, mat in enumerate(frames):
        ox = fi * fw
        for y, row in enumerate(mat):
            for x, ch in enumerate(row):
                r, g, b, a = boot_sprites.PALETTE[ch]
                if a:
                    r, g, b = snap_rgb565(r, g, b)
                px[ox + x, y] = (r, g, b, a)
    return img


GLYPHS_5X7 = {
    "A": [".###.", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"],
    "S": [".####", "#....", "#....", ".###.", "....#", "....#", "####."],
    "T": ["#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."],
    "R": ["####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"],
    "O": [".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."],
    "G": [".####", "#....", "#....", "#.###", "#...#", "#...#", ".####"],
    " ": [".....", ".....", ".....", ".....", ".....", ".....", "....."],
    "p": [".....", ".....", "####.", "#...#", "####.", "#....", "#...."],
    "o": [".....", ".....", ".###.", "#...#", "#...#", "#...#", ".###."],
    "w": [".....", ".....", "#...#", "#...#", "#.#.#", "##.##", "#...#"],
    "e": [".....", ".....", ".###.", "#...#", "#####", "#....", ".###."],
    "r": [".....", ".....", "#.###", "##...", "#....", "#....", "#...."],
    "d": ["....#", "....#", ".####", "#...#", "#...#", "#...#", ".####"],
    "b": ["#....", "#....", "####.", "#...#", "#...#", "#...#", "####."],
    "y": [".....", ".....", "#...#", "#...#", ".####", "....#", ".###."],
    "t": ["..#..", "..#..", "#####", "..#..", "..#..", "..#..", "...##"],
    "g": [".....", ".....", ".####", "#...#", ".####", "....#", "####."],
    "D": ["####.", "#...#", "#...#", "#...#", "#...#", "#...#", "####."],
    "E": ["#####", "#....", "#....", "####.", "#....", "#....", "#####"],
    "L": ["#....", "#....", "#....", "#....", "#....", "#....", "#####"],
    "N": ["#...#", "##..#", "#.#.#", "#..##", "#...#", "#...#", "#...#"],
    "C": [".####", "#....", "#....", "#....", "#....", "#....", ".####"],
    "H": ["#...#", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"],
    "Y": ["#...#", "#...#", ".#.#.", "..#..", "..#..", "..#..", "..#.."],
    "U": ["#...#", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."],
    "-": [".....", ".....", ".....", ".###.", ".....", ".....", "....."],
}


def make_logo_sprite() -> Image.Image:
    """Authentic 1980s 8-bit ASTROGO logo from scratch: zero clutter, zero borders, pure dithered sunset gradient."""
    w, h = 136, 34
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    px = img.load()

    def put_safe(x: int, y: int, c: Tuple[int, int, int]) -> None:
        if 0 <= x < w and 0 <= y < h:
            px[x, y] = snap_rgb565(*c) + (255,)

    title = "ASTROGO"
    gw, gh, gap = 16, 20, 2
    tw = len(title) * gw + (len(title) - 1) * gap  # 124 px
    tx0 = (w - tw) // 2  # 6
    ty0 = 2

    mask = set()
    for ci, ch in enumerate(title):
        mat = boot_sprites.LOGO_FONT_16X20[ch]
        gx0 = tx0 + ci * (gw + gap)
        for gy, row in enumerate(mat):
            for gx, bit in enumerate(row):
                if bit == "#":
                    mask.add((gx0 + gx, ty0 + gy))

    # Crisp minimal 1980s drop shadow ONLY (no bulky outer border!)
    shadow = (10, 10, 26)
    for x, y in mask:
        for dx, dy in ((1, 2), (2, 2)):
            nx, ny = x + dx, y + dy
            if (nx, ny) not in mask:
                put_safe(nx, ny, shadow)

    # Classic 1980s 8-bit sunset raster palette with crisp checkerboard dither rows
    bands = [
        (255, 244, 148),  # 0: pale cream-gold
        (252, 224, 76),   # 1: bright solar gold
        (252, 180, 48),   # 2: arcade amber
        (244, 112, 36),   # 3: 80s sunset orange
        (220, 56, 44),    # 4: coral red
        (176, 32, 56),    # 5: deep crimson
        (108, 24, 76),    # 6: retro plum-violet
    ]
    row_spec = [
        (0, 0, False),  # 0
        (0, 1, True),   # 1
        (1, 1, False),  # 2
        (1, 1, False),  # 3
        (1, 2, True),   # 4
        (2, 2, False),  # 5
        (2, 2, False),  # 6
        (2, 3, True),   # 7
        (3, 3, False),  # 8
        (3, 3, False),  # 9
        (3, 4, True),   # 10
        (4, 4, False),  # 11
        (4, 4, False),  # 12
        (4, 5, True),   # 13
        (5, 5, False),  # 14
        (5, 5, False),  # 15
        (5, 6, True),   # 16
        (6, 6, False),  # 17
        (6, 6, False),  # 18
        (6, 6, False),  # 19
    ]
    specular = (255, 252, 224)

    for x, y in mask:
        yr = y - ty0
        # Subtle classic 1px top specular edge where empty space sits above
        if (x, y - 1) not in mask and yr <= 1:
            put_safe(x, y, specular)
            continue
        i0, i1, dither = row_spec[max(0, min(19, yr))]
        col = bands[i1] if (dither and ((x + y) & 1)) else bands[i0]
        put_safe(x, y, col)

    # Clean minimalist 'powered by retro-go' subtitle with single (+1, +1) shadow
    # "powered by " in soft cosmic silver; "retro-go" in 2-tone 80s cosmic cyan gradient
    sub = "powered by retro-go"
    sub_w = len(sub) * 6 - 1
    sx0 = (w - sub_w) // 2
    sy0 = 26
    silver_col = (164, 184, 214)
    retro_top = (168, 244, 255)
    retro_mid = (72, 188, 248)
    retro_bot = (44, 136, 224)
    for ci, ch in enumerate(sub):
        g = GLYPHS_5X7[ch]
        gx0 = sx0 + ci * 6
        for gy, row in enumerate(g):
            for gx, bit in enumerate(row):
                if bit == "#":
                    put_safe(gx0 + gx + 1, sy0 + gy + 1, shadow)
    for ci, ch in enumerate(sub):
        g = GLYPHS_5X7[ch]
        gx0 = sx0 + ci * 6
        is_retro = (ci >= 11) # "retro-go"
        for gy, row in enumerate(g):
            if is_retro:
                col = retro_top if gy < 3 else (retro_mid if gy < 5 else retro_bot)
            else:
                col = silver_col
            for gx, bit in enumerate(row):
                if bit == "#":
                    put_safe(gx0 + gx, sy0 + gy, col)

    return img


def note_freq(name: str) -> float:
    notes = {"C": -9, "C#": -8, "D": -7, "D#": -6, "E": -5, "F": -4, "F#": -3,
             "G": -2, "G#": -1, "A": 0, "A#": 1, "B": 2}
    key, octv = (name[:2], int(name[2:])) if (len(name) >= 2 and name[1] == "#") else (name[0], int(name[1:]))
    return 440.0 * (2.0 ** ((notes[key] + (octv - 4) * 12) / 12.0))


def synthesize_boot_wav(out_path: Path, sr: int = 32000, duration: float = 8.8) -> None:
    n_samples = int(sr * duration)
    buf = [0.0] * n_samples
    lfsr = 0x7FFF
    noise_hold = 0.0
    noise_cnt = 0.0

    def step_noise(rate_hz: float) -> float:
        nonlocal lfsr, noise_hold, noise_cnt
        noise_cnt += rate_hz / sr
        while noise_cnt >= 1.0:
            noise_cnt -= 1.0
            bit = ((lfsr >> 0) ^ (lfsr >> 1)) & 1
            lfsr = (lfsr >> 1) | (bit << 14)
            noise_hold = 1.0 if (lfsr & 1) else -1.0
        return noise_hold

    def add_tone(t0: float, dur: float, f0: float, f1: float | None, vol: float,
                 wt: str = "square", duty: float = 0.5, att: float = 0.005, rel: float = 0.025) -> None:
        i0, i1 = max(0, int(t0 * sr)), min(n_samples, int((t0 + dur) * sr))
        phase = 0.0
        fe = f0 if f1 is None else f1
        for i in range(i0, i1):
            lt = (i - i0) / sr
            phase = (phase + (f0 + (fe - f0) * (lt / max(dur, 1e-6))) / sr) % 1.0
            s = (1.0 if phase < duty else -1.0) if wt == "square" else ((4.0 * phase - 1.0 if phase < 0.5 else 3.0 - 4.0 * phase) if wt == "triangle" else math.sin(2.0 * math.pi * phase))
            env = (lt / att) if (att > 0 and lt < att) else (max(0.0, (dur - lt) / rel) if (rel > 0 and dur - lt < rel) else 1.0)
            buf[i] += s * vol * env

    def add_noise(t0: float, dur: float, r0: float, r1: float, v0: float, v1: float) -> None:
        i0, i1 = max(0, int(t0 * sr)), min(n_samples, int((t0 + dur) * sr))
        for i in range(i0, i1):
            u = (i - i0) / max(1, i1 - i0)
            buf[i] += step_noise(r0 + (r1 - r0) * u) * (v0 + (v1 - v0) * u)

    # 0.00, 0.32, 0.64: crisp 3 / 2 / 1 countdown beeps
    for tb in (0.00, 0.32, 0.64):
        add_tone(tb, 0.13, note_freq("C5"), None, 0.24, "square", 0.5, 0.003, 0.04)
        add_tone(tb, 0.13, note_freq("C4"), None, 0.10, "triangle", att=0.003, rel=0.04)

    # 0.96: LIFT OFF! chime + rocket roar + ascending 8-bit arpeggio
    add_tone(0.96, 0.34, note_freq("C6"), None, 0.24, "square", 0.25, 0.003, 0.14)
    add_noise(0.96, 1.04, 1900, 5200, 0.23, 0.14)
    add_tone(0.96, 0.58, 120, 54, 0.17, "triangle", att=0.01, rel=0.16)
    for idx, n in enumerate(("C4", "E4", "G4", "C5", "E5", "G5", "C6")):
        add_tone(1.06 + idx * 0.072, 0.10, note_freq(n), None, 0.14, "square", 0.25, 0.002, 0.03)

    # 2.00 - 4.25: heroic 8-bit space chiptune flight melody
    add_noise(2.00, 2.15, 3200, 2400, 0.055, 0.04)
    for t, d, n in [
        (2.00, 0.16, "C5"), (2.18, 0.16, "E5"), (2.36, 0.16, "G5"), (2.54, 0.26, "C6"),
        (2.84, 0.15, "B5"), (3.01, 0.15, "G5"), (3.18, 0.16, "A5"), (3.36, 0.24, "G5"),
        (3.64, 0.14, "F5"), (3.80, 0.14, "G5"), (3.96, 0.15, "A5"), (4.12, 0.14, "B5"),
    ]:
        add_tone(t, d, note_freq(n), None, 0.18, "square", 0.25, 0.004, 0.035)
    for t, d, n in [
        (2.00, 0.40, "C3"), (2.42, 0.40, "G3"), (2.84, 0.40, "A2"),
        (3.26, 0.38, "E3"), (3.64, 0.32, "F3"), (3.98, 0.28, "G3"),
    ]:
        add_tone(t, d, note_freq(n), None, 0.18, "triangle", att=0.008, rel=0.045)
    for t0, chd in [
        (2.00, ("C4", "E4", "G4")), (2.42, ("C4", "E4", "G4")), (2.84, ("A3", "C4", "E4")),
        (3.26, ("G3", "B3", "D4")), (3.64, ("F3", "A3", "C4")), (3.98, ("G3", "B3", "D4")),
    ]:
        for s in range(5):
            add_tone(t0 + s * 0.068, 0.052, note_freq(chd[s % 3]), None, 0.055, "square", 0.125, 0.002, 0.015)

    # 3.75 - 4.28: rising approach tension sweep into Moon impact
    add_tone(3.75, 0.53, note_freq("E4"), note_freq("E5"), 0.12, "square", 0.25, 0.02, 0.02)
    add_noise(3.75, 0.53, 1800, 5600, 0.04, 0.16)

    # 4.30 - 5.35: BIG 8-bit Moon Explosion SFX!
    add_tone(4.30, 0.72, 190, 28, 0.42, "triangle", att=0.002, rel=0.22)
    add_tone(4.30, 0.30, 320, 48, 0.24, "square", 0.5, 0.002, 0.10)
    add_noise(4.30, 1.05, 4200, 550, 0.38, 0.04)
    # Crackle debris pops
    for tp, r0, r1, vol in [(4.55, 6200, 1400, 0.22), (4.78, 5400, 1100, 0.18), (5.02, 4800, 900, 0.13)]:
        add_noise(tp, 0.14, r0, r1, vol, 0.02)
        add_tone(tp, 0.07, 160, 55, 0.14, "triangle", att=0.002, rel=0.03)

    # 5.60 - 8.75: rising victory arpeggio + lush 2-bar cosmic chord progression (no fireworks)
    for idx, n in enumerate(("C5", "E5", "G5", "C6")):
        add_tone(5.60 + idx * 0.075, 0.16, note_freq(n), None, 0.17, "square", 0.5, 0.003, 0.05)

    # Bar 1: Cmaj9 shimmer (5.76 - 6.75 s)
    for idx, n in enumerate(("C4", "E4", "G4", "B4", "D5")):
        add_tone(5.76, 1.04, note_freq(n), None, 0.15 if idx == 0 else 0.065,
                 "triangle" if idx == 0 else "square", 0.25, 0.015, 0.20)
    # Bar 2: Fmaj7 warm lift (6.75 - 7.42 s)
    for idx, n in enumerate(("F3", "A3", "C4", "E4", "A4")):
        add_tone(6.75, 0.72, note_freq(n), None, 0.15 if idx == 0 else 0.060,
                 "triangle" if idx == 0 else "square", 0.25, 0.015, 0.18)
    # Final Cmaj9 resolution sustain while logo glides up & Démarrage fades in (7.40 - 8.75 s)
    for idx, n in enumerate(("C4", "E4", "G4", "B4", "D5", "C5")):
        add_tone(7.40, 1.35, note_freq(n), None, 0.15 if idx == 0 else 0.056,
                 "triangle" if idx == 0 else "square", 0.25, 0.020, 0.50)

    fade_len = int(0.50 * sr)
    pcm = bytearray()
    for i, s in enumerate(buf):
        if i >= n_samples - fade_len:
            s *= (n_samples - i) / fade_len
        pcm.extend(struct.pack("<h", max(-32767, min(32767, int(math.tanh(s * 1.15) * 0.85 * 32767)))))
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(out_path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(bytes(pcm))


def load_wav_as_mono_16k(wav_path: Path, target_sr: int = 16000) -> List[int]:
    with wave.open(str(wav_path), "rb") as wf:
        ch, sw, sr = wf.getnchannels(), wf.getsampwidth(), wf.getframerate()
        raw = wf.readframes(wf.getnframes())
    if sw != 2:
        raise ValueError(f"{wav_path} must be 16-bit PCM WAV")
    total = len(raw) // (2 * ch)
    samples = struct.unpack(f"<{total * ch}h", raw)
    mono = list(samples) if ch == 1 else [sum(samples[i * ch:(i + 1) * ch]) // ch for i in range(total)]
    if sr == target_sr or len(mono) < 2:
        return mono
    out_len = max(1, int(round(len(mono) * target_sr / sr)))
    return [
        max(-32768, min(32767, int(round(
            mono[int(p)] * (1.0 - (p - int(p))) + mono[min(len(mono) - 1, int(p) + 1)] * (p - int(p))
        ))))
        for p in (i * (len(mono) - 1) / max(1, out_len - 1) for i in range(out_len))
    ]


def encode_ima_adpcm(samples: List[int]) -> bytes:
    pred, idx, low = 0, 0, None
    out = bytearray()
    for s in samples:
        step = IMA_STEP_TABLE[idx]
        diff = s - pred
        code = 8 if diff < 0 else 0
        diff = abs(diff)
        ts, mask = step, 4
        for _ in range(3):
            if diff >= ts:
                code |= mask
                diff -= ts
            ts >>= 1
            mask >>= 1
        vp = step >> 3
        if code & 4: vp += step
        if code & 2: vp += step >> 1
        if code & 1: vp += step >> 2
        pred = max(-32768, min(32767, pred - vp if (code & 8) else pred + vp))
        idx = max(0, min(88, idx + IMA_INDEX_TABLE[code]))
        if low is None:
            low = code & 0x0F
        else:
            out.append(low | ((code & 0x0F) << 4))
            low = None
    if low is not None:
        out.append(low)
    return bytes(out)


def grid_to_indexed(img: Image.Image) -> Tuple[int, int, List[int], List[int]]:
    rgba = img.convert("RGBA")
    w, h = rgba.size
    px = rgba.load()
    pal_map: Dict[int, int] = {}
    pal: List[int] = []
    pix: List[int] = []
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if a < 128 or (r > 245 and g < 15 and b > 245):
                pix.append(0)
            else:
                cbe = rgb_to_rgb565_be(r, g, b)
                i = pal_map.get(cbe)
                if i is None:
                    pal.append(cbe)
                    i = len(pal)
                    pal_map[cbe] = i
                pix.append(i)
    return w, h, pal, pix


def emit_c_header(header_path: Path, grids: Dict[str, Image.Image], adpcm: bytes, audio_sr: int, total_samples: int) -> None:
    lines = [
        "#pragma once",
        "// Auto-generated by tools/build_boot_assets.py from tools/boot_sprites.py.",
        "",
        "#include <stdint.h>",
        "",
        "typedef struct {",
        "    uint16_t frame_w;",
        "    uint16_t frame_h;",
        "    uint16_t num_frames;",
        "    uint16_t palette_len;",
        "    const uint16_t *palette_be;",
        "    const uint8_t *pixels;",
        "} boot_static_grid_t;",
        "",
    ]
    for name, fw, fh, nf in GRID_SPECS:
        w, h, pal, pix = grid_to_indexed(grids[name])
        assert w == fw * nf and h == fh
        lines.append(f"static const uint16_t boot_pal_{name}[{max(1, len(pal))}] = {{")
        for i in range(0, len(pal), 12):
            lines.append("    " + ", ".join(f"0x{c:04X}" for c in pal[i:i + 12]) + ",")
        lines.append("};")
        lines.append(f"static const uint8_t boot_pix_{name}[{len(pix)}] = {{")
        for i in range(0, len(pix), 20):
            lines.append("    " + ", ".join(str(p) for p in pix[i:i + 20]) + ",")
        lines.append("};")
        lines.append(f"static const boot_static_grid_t boot_grid_{name} = {{")
        lines.append(f"    .frame_w = {fw}, .frame_h = {fh}, .num_frames = {nf}, .palette_len = {len(pal)},")
        lines.append(f"    .palette_be = boot_pal_{name}, .pixels = boot_pix_{name},")
        lines.append("};")
        lines.append("")
    lines += [
        f"#define BOOT_AUDIO_SAMPLE_RATE {audio_sr}",
        f"#define BOOT_AUDIO_NUM_SAMPLES {total_samples}",
        f"static const uint32_t boot_audio_adpcm_len = {len(adpcm)};",
        f"static const uint8_t boot_audio_adpcm[{len(adpcm)}] = {{",
    ]
    for i in range(0, len(adpcm), 20):
        lines.append("    " + ", ".join(f"0x{b:02X}" for b in adpcm[i:i + 20]) + ",")
    lines += ["};", ""]
    header_path.write_text("\n".join(lines), encoding="utf-8")


def render_preview_sheet(grids: Dict[str, Image.Image], out_path: Path) -> None:
    sheet = Image.new("RGBA", (960, 680), (10, 14, 28, 255))
    draw = ImageDraw.Draw(sheet)
    try:
        font = ImageFont.truetype("arial.ttf", 14)
    except Exception:
        font = ImageFont.load_default()

    cards = [
        ("rocket_grid",  20,  20, 260, 195, 4),
        ("flame_grid",   296, 20, 294, 195, 4),
        ("launchpad",    606, 20, 334, 195, 3),
        ("martian_grid", 20,  235, 920, 190, 5),
        ("moon",         20,  445, 220, 215, 4),
        ("saturn",       260, 445, 200, 215, 4),
        ("logo",         480, 445, 460, 215, 3),
    ]
    spec_map = {n: (fw, fh, nf) for n, fw, fh, nf in GRID_SPECS}
    for name, x, y, cw, ch, sc in cards:
        fw, fh, nf = spec_map[name]
        draw.rectangle([x, y, x + cw, y + ch], fill=(18, 24, 48, 255), outline=(64, 96, 152, 255), width=2)
        draw.text((x + 10, y + 8), f"{name} ({nf} x {fw}x{fh})", fill=(220, 238, 255), font=font)
        sp = grids[name]
        slot_w = (cw - 20) // nf
        for fi in range(nf):
            crop = sp.crop((fi * fw, 0, (fi + 1) * fw, fh))
            sw, sh = fw * sc, fh * sc
            if sw > slot_w - 8 or sh > ch - 46:
                ssc = max(1, min((slot_w - 8) // fw, (ch - 46) // fh))
                sw, sh = fw * ssc, fh * ssc
            sx0 = x + 10 + fi * slot_w
            draw.rectangle([sx0 + 2, y + 32, sx0 + slot_w - 2, y + ch - 8], outline=(42, 60, 96, 255), width=1)
            sheet.alpha_composite(crop.resize((sw, sh), Image.Resampling.NEAREST),
                                  (sx0 + (slot_w - sw) // 2, y + 32 + (ch - 40 - sh) // 2))
    sheet.save(out_path)


def render_scene_preview(grids: Dict[str, Image.Image], out_path: Path) -> None:
    """Render a 2x2 contact sheet of the 4 actual 160x120 retro scenes (scaled 2x -> 320x240 each)."""
    def make_sky(mars: bool = False) -> Image.Image:
        im = Image.new("RGBA", (160, 120), (8, 12, 28, 255))
        d = ImageDraw.Draw(im)
        for y in range(120):
            if mars:
                r = 10 + (y * 62) // 120
                g = 12 + (y * 22) // 120
                b = 32 + (y * 12) // 120
            else:
                r = 8 + (y * 8) // 120
                g = 12 + (y * 10) // 120
                b = 28 + (y * 20) // 120
            d.line([(0, y), (159, y)], fill=(r, g, b, 255))
        for sx, sy, c in [(18, 14, (220, 236, 255)), (48, 26, (160, 185, 225)), (92, 12, (240, 248, 255)),
                          (132, 22, (128, 232, 255)), (74, 34, (190, 210, 240)), (26, 48, (180, 200, 235)),
                          (144, 54, (240, 248, 255)), (108, 42, (160, 180, 220))]:
            d.point((sx, sy), fill=c)
        return im

    def draw_puff(d: ImageDraw.ImageDraw, cx: int, cy: int, r: int) -> None:
        d.ellipse([cx - r, cy - r + 1, cx + r, cy + r + 1], fill=(110, 126, 156, 255))
        d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(196, 208, 226, 255))
        if r >= 2:
            d.ellipse([cx - r + 1, cy - r, cx + r - 1, cy + r - 2], fill=(236, 242, 250, 255))

    def crop(name: str, fi: int) -> Image.Image:
        fw, fh, _ = {n: (a, b, c) for n, a, b, c in GRID_SPECS}[name]
        return grids[name].crop((fi * fw, 0, (fi + 1) * fw, fh))

    def draw_outlined_text_pos(im: Image.Image, x0: int, y: int, txt: str, fg: Tuple[int, int, int], centered: bool) -> None:
        px = im.load()
        if centered:
            x0 = (160 - (len(txt) * 6 - 1)) // 2
        gmap = {
            "A": [".###.", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"],
            "p": [".....", ".....", "####.", "#...#", "####.", "#....", "#...."],
            "u": [".....", ".....", "#...#", "#...#", "#...#", "#..##", ".##.#"],
            "y": [".....", ".....", "#...#", "#...#", ".####", "....#", ".###."],
            "e": [".....", ".....", ".###.", "#...#", "#####", "#....", ".###."],
            "z": [".....", ".....", "#####", "...#.", "..#..", ".#...", "#####"],
            "s": [".....", ".....", ".####", "#....", ".###.", "....#", "####."],
            "r": [".....", ".....", "#.###", "##...", "#....", "#....", "#...."],
            " ": [".....", ".....", ".....", ".....", ".....", ".....", "....."],
            "D": ["####.", "#...#", "#...#", "#...#", "#...#", "#...#", "####."],
            "é": ["..#..", ".#...", ".###.", "#...#", "#####", "#....", ".###."],
            "m": [".....", ".....", "##.#.", "#.#.#", "#.#.#", "#.#.#", "#.#.#"],
            "a": [".....", ".....", ".###.", "....#", ".####", "#...#", ".####"],
            "g": [".....", ".....", ".####", "#...#", ".####", "....#", ".###."],
            "v": [".....", ".....", "#...#", "#...#", "#...#", ".#.#.", "..#.."],
            "4": ["...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#."],
            "c": [".....", ".....", ".###.", "#....", "#....", "#....", ".###."],
            "d": ["....#", "....#", ".####", "#...#", "#...#", "#...#", ".####"],
            "1": ["..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."],
            "-": [".....", ".....", ".....", "#####", ".....", ".....", "....."],
            "i": ["..#..", ".....", ".##..", "..#..", "..#..", "..#..", ".###."],
            "t": [".#...", ".#...", "###..", ".#...", ".#...", ".#..#", "..##."],
            "0": [".###.", "#..##", "#.#.#", "#.#.#", "##..#", "#...#", ".###."],
            "2": [".###.", "#...#", "....#", "..##.", ".#...", "#....", "#####"],
            "3": ["####.", "....#", "....#", ".###.", "....#", "....#", "####."],
            "5": ["#####", "#....", "####.", "....#", "....#", "#...#", ".###."],
            "6": [".###.", "#....", "####.", "#...#", "#...#", "#...#", ".###."],
            "7": ["#####", "....#", "...#.", "..#..", ".#...", ".#...", ".#..."],
            "8": [".###.", "#...#", "#...#", ".###.", "#...#", "#...#", ".###."],
            "9": [".###.", "#...#", "#...#", ".####", "....#", "....#", ".###."],
            ".": [".....", ".....", ".....", ".....", ".....", "..#..", "..#.."],
            "n": [".....", ".....", "####.", "#...#", "#...#", "#...#", "#...#"],
            "h": ["#....", "#....", "####.", "#...#", "#...#", "#...#", "#...#"],
            "l": [".##..", "..#..", "..#..", "..#..", "..#..", "..#..", ".###."],
            "L": ["#....", "#....", "#....", "#....", "#....", "#....", "#####"],
            "f": ["..##.", ".#..#", ".#...", "###..", ".#...", ".#...", ".#..."],
            "o": [".....", ".....", ".###.", "#...#", "#...#", "#...#", ".###."],
        }
        pts = set()
        for ci, ch in enumerate(txt):
            g = gmap.get(ch, gmap[" "])
            gx = x0 + ci * 6
            for r, row in enumerate(g):
                for c, bit in enumerate(row):
                    if bit == "#":
                        pts.add((gx + c, y + r))
        for x, yy in pts:
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    if 0 <= x + dx < 160 and 0 <= yy + dy < 120:
                        px[x + dx, yy + dy] = (0, 0, 0, 255)
        for x, yy in pts:
            if 0 <= x < 160 and 0 <= yy < 120:
                px[x, yy] = fg + (255,)

    def draw_outlined_text(im: Image.Image, y: int, txt: str, fg: Tuple[int, int, int]) -> None:
        draw_outlined_text_pos(im, 0, y, txt, fg, True)

    # Scene 1: Rich textured Mars + launchpad sprite + cute Martian + borderless "Appuyez sur A"
    s1 = make_sky(mars=True)
    d1 = ImageDraw.Draw(s1)
    s1.alpha_composite(crop("saturn", 0), (12, 18))
    d1.point((138, 28), fill=(96, 184, 255, 255))
    # Jagged Martian mountain/mesa silhouette
    for x in range(160):
        if x < 18:
            mh = 68 + (x % 3 == 0)
        elif x < 28:
            mh = 68 + (x - 18) * 1
        elif x < 44:
            mh = 78 - (x % 5 == 0)
        elif x < 114:
            mh = 83
        elif x < 126:
            mh = 80 - (x - 114) // 2
        elif x < 142:
            mh = 72 + (x % 4 == 0)
        else:
            mh = 66 + (x - 142) // 3
        d1.line([(x, mh), (x, 86)], fill=(94, 36, 40, 255))
        d1.point((x, mh), fill=(160, 66, 50, 255))
    # Bayer-dithered Martian terrain layers
    px1 = s1.load()
    for x in range(160):
        hill = 0
        if x < 36:
            hill = -int(((36 - x) / 36.0) ** 2 * 5)
        elif x > 128:
            hill = -int(((x - 128) / 32.0) ** 2 * 4)
        gy = 85 + hill
        for y in range(gy, 120):
            dy = y - gy
            if dy == 0:
                c = (220, 108, 60, 255)
            elif dy < 4:
                c = (184, 68, 36, 255)
            elif dy == 4:
                c = (138, 46, 30, 255) if ((x + y) & 1) else (184, 68, 36, 255)
            elif dy < 10:
                c = (138, 46, 30, 255)
            elif dy == 10:
                c = (76, 24, 22, 255) if ((x + y) & 1) else (138, 46, 30, 255)
            else:
                c = (76, 24, 22, 255)
            px1[x, y] = c
    for cx, cy, rx, ry in [(22, 95, 11, 3), (138, 94, 12, 3), (12, 112, 8, 2), (146, 111, 9, 2)]:
        d1.ellipse([cx - rx, cy - ry, cx + rx, cy + ry], fill=(168, 60, 34, 255))
        d1.ellipse([cx - rx, cy - ry, cx + rx, cy], fill=(80, 26, 20, 255))
    s1.alpha_composite(crop("launchpad", 0), (42, 57))
    d1.rectangle([50, 56, 51, 57], fill=(252, 180, 48, 255))
    d1.rectangle([108, 62, 109, 63], fill=(252, 180, 48, 255))
    s1.alpha_composite(crop("rocket_grid", 0), (67, 50))
    s1.alpha_composite(crop("martian_grid", 1), (120, 62))
    ver_file = ROOT / "VERSION"
    ver_str = ver_file.read_text(encoding="utf-8").strip() if ver_file.exists() else "1.0.0-nightly"
    if not ver_str:
        ver_str = "1.0.0-nightly"
    ver_label = ver_str if ver_str.startswith("v") else f"v{ver_str}"
    draw_outlined_text_pos(s1, 4, 4, ver_label, (164, 184, 214), False)
    draw_outlined_text(s1, 101, "Appuyez sur A", (255, 248, 244))

    # Scene 2: Diagonal flight straight toward Moon
    s2 = make_sky()
    d2 = ImageDraw.Draw(s2)
    s2.alpha_composite(crop("saturn", 0), (6, 24))
    s2.alpha_composite(crop("moon", 0), (106, 18))
    for px, py, pr in [(36, 98, 5), (44, 88, 4), (52, 78, 3), (58, 72, 2)]:
        draw_puff(d2, px, py, pr)
    s2.alpha_composite(crop("rocket_grid", 1), (62, 42))

    # Scene 3: BIG Moon Explosion
    s3 = make_sky()
    d3 = ImageDraw.Draw(s3)
    s3.alpha_composite(crop("moon", 0), (106, 18))
    d3.ellipse([102, 14, 146, 58], fill=(208, 44, 24, 255))
    d3.ellipse([108, 19, 140, 51], fill=(248, 124, 28, 255))
    d3.ellipse([114, 24, 134, 44], fill=(252, 224, 68, 255))
    d3.ellipse([119, 30, 129, 40], fill=(255, 252, 240, 255))
    for ang_deg in range(0, 360, 30):
        ang = math.radians(ang_deg)
        d3.rectangle([124 + int(math.cos(ang) * 28), 36 + int(math.sin(ang) * 28),
                      125 + int(math.cos(ang) * 28), 37 + int(math.sin(ang) * 28)], fill=(252, 212, 72, 255))

    # Scene 4: Raised 1980s ASTROGO (no fireworks!) + Démarrage + spinner BELOW + version at bottom
    s4 = make_sky()
    dark = Image.new("RGBA", (160, 120), (0, 0, 0, 180))
    s4.alpha_composite(dark)
    d4 = ImageDraw.Draw(s4)
    s4.alpha_composite(crop("logo", 0), (12, 12))
    draw_outlined_text(s4, 58, "Démarrage", (255, 248, 244))
    for i in range(12):
        ang = (i / 12.0) * 2.0 * math.pi - math.pi * 0.5
        dx = 80 + int(round(math.cos(ang) * 9))
        dy = 82 + int(round(math.sin(ang) * 9))
        c = (120, 248, 255, 255) if i < 2 else (48, 156, 232, 255)
        r = 2 if i < 2 else 1
        d4.ellipse([dx - r, dy - r, dx + r, dy + r], fill=c)
    draw_outlined_text(s4, 109, ver_label, (164, 184, 214))

    sheet = Image.new("RGBA", (676, 520), (6, 8, 16, 255))
    for sc, x, y in [(s1, 12, 12), (s2, 344, 12), (s3, 12, 268), (s4, 344, 268)]:
        sheet.alpha_composite(sc.resize((320, 240), Image.Resampling.NEAREST), (x, y))
    sheet.save(out_path)

    # Dedicated 320x240 screenshot: Mars launchpad rocket liftoff with "Liftoff"
    s_liftoff = make_sky(mars=True)
    dl = ImageDraw.Draw(s_liftoff)
    s_liftoff.alpha_composite(crop("saturn", 0), (12, 18))
    dl.point((138, 28), fill=(96, 184, 255, 255))
    for x in range(160):
        if x < 18:
            mh = 68 + (x % 3 == 0)
        elif x < 28:
            mh = 68 + (x - 18) * 1
        elif x < 44:
            mh = 78 - (x % 5 == 0)
        elif x < 114:
            mh = 83
        elif x < 126:
            mh = 80 - (x - 114) // 2
        elif x < 142:
            mh = 72 + (x % 4 == 0)
        else:
            mh = 66 + (x - 142) // 3
        dl.line([(x, mh), (x, 86)], fill=(94, 36, 40, 255))
        dl.point((x, mh), fill=(160, 66, 50, 255))
    pxl = s_liftoff.load()
    for x in range(160):
        hill = 0
        if x < 36:
            hill = -int(((36 - x) / 36.0) ** 2 * 5)
        elif x > 128:
            hill = -int(((x - 128) / 32.0) ** 2 * 4)
        gy = 85 + hill
        for y in range(gy, 120):
            dy = y - gy
            if dy == 0:
                c = (220, 108, 60, 255)
            elif dy < 4:
                c = (184, 68, 36, 255)
            elif dy == 4:
                c = (138, 46, 30, 255) if ((x + y) & 1) else (184, 68, 36, 255)
            elif dy < 10:
                c = (138, 46, 30, 255)
            elif dy == 10:
                c = (76, 24, 22, 255) if ((x + y) & 1) else (138, 46, 30, 255)
            else:
                c = (76, 24, 22, 255)
            pxl[x, y] = c
    for cx, cy, rx, ry in [(22, 95, 11, 3), (138, 94, 12, 3), (12, 112, 8, 2), (146, 111, 9, 2)]:
        dl.ellipse([cx - rx, cy - ry, cx + rx, cy + ry], fill=(168, 60, 34, 255))
        dl.ellipse([cx - rx, cy - ry, cx + rx, cy], fill=(80, 26, 20, 255))
    s_liftoff.alpha_composite(crop("launchpad", 0), (42, 57))
    dl.rectangle([50, 56, 51, 57], fill=(252, 180, 48, 255))
    dl.rectangle([108, 62, 109, 63], fill=(252, 180, 48, 255))
    for px_c, py_c, pr in [(70, 86, 4), (88, 86, 4), (79, 85, 6), (64, 88, 3), (94, 88, 3)]:
        draw_puff(dl, px_c, py_c, pr)
    s_liftoff.alpha_composite(crop("flame_grid", 0), (74, 68))
    s_liftoff.alpha_composite(crop("rocket_grid", 0), (67, 36))
    s_liftoff.alpha_composite(crop("martian_grid", 1), (120, 62))
    draw_outlined_text_pos(s_liftoff, 4, 4, ver_label, (164, 184, 214), False)
    draw_outlined_text(s_liftoff, 101, "Liftoff", (255, 224, 96))
    SCREENSHOT_LIFTOFF_PNG.parent.mkdir(parents=True, exist_ok=True)
    s_liftoff.resize((320, 240), Image.Resampling.NEAREST).save(SCREENSHOT_LIFTOFF_PNG)


def main() -> None:
    parser = argparse.ArgumentParser(description="Build Astro-Go pure-Python 8-bit sprite grids and audio.")
    parser.add_argument("--from-sprites", action="store_true")
    parser.add_argument("--keep-audio", action="store_true")
    args = parser.parse_args()

    SPRITES_DIR.mkdir(parents=True, exist_ok=True)
    AUDIO_DIR.mkdir(parents=True, exist_ok=True)
    grids: Dict[str, Image.Image] = {}

    if not args.from_sprites:
        boot_sprites.validate_all()
        grids["rocket_grid"] = render_grid_from_matrices(boot_sprites.ROCKET_FRAMES)
        grids["flame_grid"] = render_grid_from_matrices(boot_sprites.FLAME_FRAMES)
        grids["martian_grid"] = render_grid_from_matrices(boot_sprites.MARTIAN_FRAMES)
        grids["launchpad"] = render_grid_from_matrices([boot_sprites.LAUNCHPAD_MATRIX])
        grids["moon"] = render_grid_from_matrices([boot_sprites.MOON_MATRIX])
        grids["saturn"] = render_grid_from_matrices([boot_sprites.SATURN_MATRIX])
        grids["logo"] = make_logo_sprite()
        for name, img in grids.items():
            img.save(SPRITES_DIR / f"{name}.png")
            print(f"Generated {name}.png ({img.width}x{img.height})")
    else:
        for name, fw, fh, nf in GRID_SPECS:
            p = SPRITES_DIR / f"{name}.png"
            img = Image.open(p).convert("RGBA")
            assert img.size == (fw * nf, fh), f"{p}: {img.size} != {(fw * nf, fh)}"
            grids[name] = img

    if not (args.keep_audio and AUDIO_WAV.exists()):
        synthesize_boot_wav(AUDIO_WAV, sr=32000, duration=8.8)
        print(f"Synthesized 8-bit WAV -> {AUDIO_WAV}")
    else:
        print(f"Reusing existing WAV -> {AUDIO_WAV}")

    mono_16k = load_wav_as_mono_16k(AUDIO_WAV, target_sr=16000)
    adpcm = encode_ima_adpcm(mono_16k)
    emit_c_header(OUT_HEADER, grids, adpcm, 16000, len(mono_16k))
    render_preview_sheet(grids, PREVIEW_PNG)
    render_scene_preview(grids, PREVIEW_SCENES_PNG)
    print(f"Wrote C header ({len(adpcm)}B ADPCM) & previews!")


if __name__ == "__main__":
    main()
