#!/usr/bin/env python3
"""
Hand-crafted minimalist 8-bit pixel-art sprite matrices for Astro-Go (PICO-8 inspired).

Zero auto-rotation, zero AI noise — every pixel is explicit in a readable matrix.
Edit any matrix below, then run:
    py tools/build_boot_assets.py --keep-audio
"""

from __future__ import annotations

import math
from typing import Dict, List, Tuple

RGBA = Tuple[int, int, int, int]

# Harmonious, limited retro arcade palette ('.' = transparent)
PALETTE: Dict[str, RGBA] = {
    ".": (0, 0, 0, 0),
    # Crisp dark-navy outline & shadow
    "K": (12, 16, 32, 255),
    # Rocket & astronaut body (warm off-white -> cool gray)
    "W": (255, 248, 238, 255),
    "w": (220, 228, 240, 255),
    "s": (156, 170, 196, 255),
    "g": (96, 112, 138, 255),
    "m": (52, 64, 88, 255),
    # Rocket red
    "R": (232, 44, 72, 255),
    "r": (168, 24, 52, 255),
    "h": (255, 112, 128, 255),
    # Porthole & visor cyan/blue
    "C": (96, 232, 255, 255),
    "c": (40, 168, 224, 255),
    "B": (24, 84, 152, 255),
    # French tricolor flag (bold Bleu | Blanc | Rouge)
    "F": (20, 84, 232, 255),
    "f": (64, 136, 255, 255),
    "V": (255, 248, 244, 255),
    "v": (204, 218, 236, 255),
    "E": (232, 40, 56, 255),
    "e": (255, 92, 100, 255),
    # Flame colors
    "Y": (255, 232, 76, 255),
    "O": (252, 132, 36, 255),
    "Q": (224, 56, 40, 255),
    # Moon grays
    "L": (228, 234, 244, 255),
    "M": (176, 188, 208, 255),
    "N": (124, 138, 164, 255),
    "n": (80, 94, 120, 255),
    # Saturn warm golds
    "G": (252, 228, 156, 255),
    "T": (228, 176, 92, 255),
    "t": (184, 124, 56, 255),
    "b": (128, 76, 40, 255),
    # Cute Martian alien greens & retro purple suit trim
    "A": (132, 236, 92, 255),
    "a": (76, 196, 68, 255),
    "d": (40, 128, 52, 255),
    "P": (168, 88, 224, 255),
    "p": (104, 48, 152, 255),
}

# =============================================================================
# 1. ROCKET_GRID — 2 hand-pixelled frames x 25x33 (50x33 sheet)
#    Frame 0: Upright, mathematically symmetric classic retro bullet rocket
#    Frame 1: Hand-crafted 45° diagonal flight (NO auto-rotation!)
# =============================================================================

ROCKET_F0: List[str] = [
    "............K............",
    "...........KhK...........",
    "..........KhRRK..........",
    "..........KhRRK..........",
    ".........KhRRRrK.........",
    ".........KhRRRrK.........",
    "........KhRRRRrK.........",
    "........KhRRRRrrK........",
    "........KRRRRRrrK........",
    ".......KWWWWWWWsK........",
    ".......KWWWWWWWWsK.......",
    ".......KWWKKKKWWsK.......",
    ".......KWKgmmgKWsK.......",
    ".......KWKCCWCKWsK.......",
    ".......KWKCWCCKWsK.......",
    ".......KWKCCccKWsK.......",
    ".......KWKccBBKWsK.......",
    ".......KWKgmmgKWsK.......",
    ".......KWWKKKKWWsK.......",
    "......KKWWWWWWWWsKK......",
    ".....KhKWWWWKWWWWKrK.....",
    "....KhRKWWWKRRKWWKrrK....",
    "...KhRRKWWWKRRKWWKrrrK...",
    "..KhRRrKWWWKRRKWWKrrrK...",
    "..KhRRrKWWWKRRKWWKrrrK...",
    ".KhRRrrKWWwKrrKwwKrrrrK..",
    ".KhRrrK.KKKmmmmKKK.KrrK..",
    ".KhRrK..KmmggggmmK..KrK..",
    ".KrrK...KmgWWWWgmK...KrK.",
    ".KKK....KmmggggmmK....KK.",
    "........KmmmmmmmmK.......",
    ".........KKKKKKKK........",
    ".........................",
]

# Frame 0 symmetric polish pass on every row so width == 25 and exact symmetry
ROCKET_F0 = [
    "............K............",
    "...........KhK...........",
    "..........KhRrK..........",
    "..........KhRrK..........",
    ".........KhRRrrK.........",
    ".........KhRRrrK.........",
    "........KhRRRRrrK........",
    "........KhRRRRrrK........",
    "........KRRRRRrrK........",
    ".......KWWWWWWWsK........",  # adjusted below
    ".......KWWWWWWWWsK.......",
    ".......KWWKKKKWWsK.......",
    ".......KWKgmmgKWsK.......",
    ".......KWKCCWCKWsK.......",
    ".......KWKCWCCKWsK.......",
    ".......KWKCCccKWsK.......",
    ".......KWKccBBKWsK.......",
    ".......KWKgmmgKWsK.......",
    ".......KWWKKKKWWsK.......",
    "......KKWWWWWWWWsKK......",
    ".....KhKWWWWKKWWWWKrK....",
    "....KhRKWWWKRRKWWWKrrK...",
    "...KhRRKWWWKRRKWWWKrrrK..",
    "..KhRRrKWWWKRRKWWWKrrrK..",
    "..KhRRrKWWWKRRKWWWKrrrK..",
    ".KhRRrrKWWwKrrKwwWKrrrrK.",
    ".KhRrrK.KKKmmmmKKK.KrrrK.",
    ".KhRrK..KmmggggmmK..KrrK.",
    ".KrrK...KmgWWWWgmK...KrK.",
    ".KKK....KmmggggmmK...KKK.",
    "........KmmmmmmmmK.......",
    ".........KKKKKKKK........",
    ".........................",
]

# Build an ultra-clean, mathematically symmetric upright rocket (25x33) directly from geometry + hand-tuning
def _build_rocket_upright() -> List[str]:
    w, h = 25, 33
    cx = 12
    g = [["." for _ in range(w)] for _ in range(h)]

    # Smooth bullet nosecone & body half-widths (rows 1..25)
    body_hw = {
        1: 0, 2: 1, 3: 1, 4: 2, 5: 2, 6: 3, 7: 3, 8: 4,
        9: 4, 10: 5, 11: 5, 12: 5, 13: 5, 14: 5, 15: 5, 16: 5,
        17: 5, 18: 5, 19: 5, 20: 5, 21: 5, 22: 5, 23: 5, 24: 4, 25: 4,
    }
    for y, hw in body_hw.items():
        for x in range(cx - hw, cx + hw + 1):
            if y <= 8:
                # Shaded red nosecone
                if x < cx:
                    g[y][x] = "h" if (x == cx - hw + 1 or (hw >= 2 and x == cx - hw)) else "R"
                elif x == cx:
                    g[y][x] = "R"
                else:
                    g[y][x] = "r" if x >= cx + hw - 1 else "R"
            else:
                # Sleek off-white fuselage with gentle cylindrical shading
                if x == cx - hw or (hw >= 4 and x == cx - hw + 1):
                    g[y][x] = "W"
                elif x == cx + hw:
                    g[y][x] = "s"
                elif x == cx + hw - 1:
                    g[y][x] = "w"
                else:
                    g[y][x] = "W"

    # Subtle red stripe collar right under nosecone (row 9)
    for x in range(cx - 4, cx + 5):
        g[9][x] = "R" if x <= cx + 1 else "r"

    # Subtle metallic panel seam & rivet ticks (row 11)
    for x in range(cx - 5, cx + 6):
        g[11][x] = "w" if x < cx + 3 else "s"
    g[11][cx - 3] = "s"
    g[11][cx + 3] = "g"

    # Classic 80s red lower fuselage racing stripe (rows 20..21)
    for x in range(cx - 5, cx + 6):
        if abs(x - cx) >= 1:
            g[20][x] = "R" if x <= cx + 1 else "r"
            g[21][x] = "r" if x >= cx + 2 else ("h" if x == cx - 4 else "R")

    # Subtle horizontal seam above engine bell (row 24)
    for x in range(cx - 4, cx + 5):
        if g[24][x] in ("W", "w"):
            g[24][x] = "s"

    # Centered circular porthole (cx=12, cy=15)
    for dy in range(-3, 4):
        for dx in range(-3, 4):
            d = math.hypot(dx, dy)
            x, y = cx + dx, 15 + dy
            if d <= 1.9:
                if dx <= -1 and dy <= -1:
                    g[y][x] = "W"
                elif dx + dy <= 0:
                    g[y][x] = "C"
                elif dx + dy <= 1:
                    g[y][x] = "c"
                else:
                    g[y][x] = "B"
            elif d <= 2.9:
                g[y][x] = "g" if dy < 1 else "m"
            elif d <= 3.55:
                g[y][x] = "K"

    # Symmetrical swept red side fins (left & right)
    fin_spans = {
        19: (6, 6),
        20: (6, 7),
        21: (6, 8),
        22: (6, 9),
        23: (6, 10),
        24: (5, 10),
        25: (5, 10),
        26: (7, 10),
        27: (8, 10),
        28: (9, 10),
    }
    for y, (inner, outer) in fin_spans.items():
        for d in range(inner, outer + 1):
            g[y][cx - d] = "h" if (d == outer or y <= 21) else "R"
            g[y][cx + d] = "r" if (d == outer or y >= 25) else "R"

    # Clean narrow center fin (rows 21..26)
    for y in range(21, 27):
        g[y][cx] = "R" if y < 25 else "r"
        if y >= 22:
            g[y][cx - 1] = "K"
            g[y][cx + 1] = "K"
    g[20][cx] = "K"

    # Engine nozzle bell (rows 26..30)
    nozzle = {26: 3, 27: 3, 28: 4, 29: 4, 30: 3}
    for y, hw in nozzle.items():
        for x in range(cx - hw, cx + hw + 1):
            if y == 28 and x in (cx - 1, cx):
                g[y][x] = "s"
            elif x >= cx + hw - 1 or y == 30:
                g[y][x] = "m"
            else:
                g[y][x] = "g"

    # Crisp 1px dark outline everywhere around non-empty pixels
    out = [row[:] for row in g]
    for y in range(h):
        for x in range(w):
            if g[y][x] != ".":
                continue
            for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
                if 0 <= nx < w and 0 <= ny < h and g[ny][nx] not in (".", "K"):
                    out[y][x] = "K"
                    break
    return ["".join(r) for r in out]


# Hand-crafted clean 45° diagonal flight rocket (exact 1:1 diagonal staircases, NO auto-rotation!)
def _build_rocket_diag45() -> List[str]:
    w, h = 25, 33
    cx, cy = 12.0, 16.0
    inv = 1.0 / math.sqrt(2.0)
    # Local coords: u = along rocket axis (+ = toward nose up-right), v = perpendicular (+ = lower-right fin)
    g = [["." for _ in range(w)] for _ in range(h)]

    for y in range(h):
        for x in range(w):
            dx = x - cx
            dy = y - cy
            u = (dx - dy) * inv
            v = (dx + dy) * inv
            av = abs(v)

            # Nosecone: u in [5.5, 13.5]
            if 5.5 <= u <= 13.5:
                t = (13.5 - u) / 8.0  # 0 at tip, 1 at base
                hw = 0.4 + 4.3 * (t ** 0.72)
                if av <= hw:
                    if v < -hw * 0.35:
                        g[y][x] = "h"
                    elif v > hw * 0.45:
                        g[y][x] = "r"
                    else:
                        g[y][x] = "R"
                    continue

            # Fuselage: u in [-8.5, 5.5)
            if -8.5 <= u < 5.5:
                t = (u + 8.5) / 14.0  # 0 at tail, 1 at nose collar
                hw = 4.0 + 1.0 * math.sin(t * math.pi * 0.85)
                if av <= hw:
                    if u > 4.3:
                        g[y][x] = "R" if v <= 1.2 else "r"
                    elif -6.0 <= u <= -4.4:
                        # Matching 80s red lower fuselage racing stripe
                        g[y][x] = "h" if v < -1.8 else ("r" if v > 1.8 else "R")
                    elif 2.4 <= u <= 3.1:
                        # Subtle metallic panel seam
                        g[y][x] = "w" if v < 1.2 else "s"
                    elif v < -hw * 0.25:
                        g[y][x] = "W"
                    elif v > hw * 0.55:
                        g[y][x] = "s"
                    else:
                        g[y][x] = "w" if v > 0.5 else "W"
                    continue

            # Swept side fins: u in [-10.8, -3.0], outside fuselage
            if -10.8 <= u <= -3.0 and av >= 3.8:
                ft = (u + 10.8) / 7.8
                fin_outer = 4.2 + 4.3 * (1.0 - ft * 0.78)
                fin_inner = 4.0 + (2.0 if u < -7.8 else 0.0)
                if fin_inner <= av <= fin_outer:
                    g[y][x] = "h" if (v < 0 and u > -6.5) else ("r" if v > 0 and u < -7.5 else "R")
                    continue

            # Nozzle bell: u in [-12.0, -8.5)
            if -12.0 <= u < -8.5 and av <= 3.1:
                g[y][x] = "s" if (-10.8 < u < -9.5 and abs(v) < 1.3) else ("m" if (v > 1.2 or u < -11.0) else "g")

    # Clean circular cyan porthole centered at u=0.5, v=0
    for y in range(h):
        for x in range(w):
            dx, dy = x - cx, y - cy
            u = (dx - dy) * inv - 0.5
            v = (dx + dy) * inv
            d = math.hypot(u, v)
            if d <= 2.0:
                if u > 0.4 and v < -0.4:
                    g[y][x] = "W"
                elif u - v > -0.2:
                    g[y][x] = "C"
                elif u - v > -1.2:
                    g[y][x] = "c"
                else:
                    g[y][x] = "B"
            elif d <= 2.9:
                g[y][x] = "g" if v < 0.8 else "m"
            elif d <= 3.55:
                g[y][x] = "K"

    # Crisp center fin stripe on tail
    for y in range(h):
        for x in range(w):
            dx, dy = x - cx, y - cy
            u = (dx - dy) * inv
            v = (dx + dy) * inv
            if -9.2 <= u <= -3.8 and abs(v) <= 0.65:
                g[y][x] = "R" if u > -6.8 else "r"

    # Crisp 1px dark outline
    out = [row[:] for row in g]
    for y in range(h):
        for x in range(w):
            if g[y][x] != ".":
                continue
            for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
                if 0 <= nx < w and 0 <= ny < h and g[ny][nx] not in (".", "K"):
                    out[y][x] = "K"
                    break
    return ["".join(r) for r in out]


ROCKET_FRAMES: List[List[str]] = [
    _build_rocket_upright(),
    _build_rocket_diag45(),
]


# =============================================================================
# 2. FLAME_GRID — 4 clean symmetric frames x 11x15 (44x15 sheet)
# =============================================================================

FLAME_FRAMES: List[List[str]] = [
    [
        "..QYWWWYQ..",
        ".QOYYWYYOQ.",
        ".OYYWWWYYO.",
        "QOYYWWWYYOQ",
        ".OYYWWWYYO.",
        ".QOYYYYYOQ.",
        "..OYYYYYO..",
        "..QOYYYOQ..",
        "...OYYYO...",
        "...QOYOQ...",
        "....OYO....",
        "....QOQ....",
        ".....Q.....",
        ".....Q.....",
        "...........",
    ],
    [
        "..OYYYYYO..",
        ".QOYYWYYOQ.",
        "QOYYWWWYYOQ",
        "QOYYWWWYYOQ",
        ".OYYWWWYYO.",
        "..OYYWYYO..",
        "..OYYYYYO..",
        "..QOYYYOQ..",
        "...QOYYO...",
        "...QOYOQ...",
        "....QOQ....",
        "....QOQ....",
        ".....Q.....",
        ".....Q.....",
        ".....Q.....",
    ],
    [
        "..QOYYYQQ..",
        ".OYYWWWYYO.",
        ".OYYWWWYYO.",
        "..OYYWYYO..",
        "..OYYYYYO..",
        "...OYYYO...",
        "...QOYOQ...",
        "....OYO....",
        "....QOQ....",
        ".....Q.....",
        "...........",
        "...........",
        "...........",
        "...........",
        "...........",
    ],
    [
        "..QYWWWYQ..",
        ".QOYYWYYOQ.",
        ".OYYWWWYYO.",
        ".OYYWWWYYO.",
        "..OYYYYYO..",
        ".QOYYYYYOQ.",
        "..OYYYYYO..",
        "...OYYYO...",
        "...QOYOQ...",
        "....QOQ....",
        "....QOQ....",
        ".....Q.....",
        "...........",
        "...........",
        "...........",
    ],
]


# =============================================================================
# 3. MARTIAN_GRID — 4 cute hand-pixelled frames x 18x24 (72x24 sheet)
#    Frame 0: Idle on Mars, friendly smile, yellow antenna bulbs
#    Frame 1: Waving right hand hello, antennae tilted slightly
#    Frame 2: Cheering launch — both arms raised high, cyan tips, 'o' mouth
#    Frame 3: Cheering hop (1 px up!) — both arms waving high, cyan tips
# =============================================================================

MARTIAN_FRAMES: List[List[str]] = [
    # Frame 0: Idle friendly standing
    [
        "..................",
        "...KK......KK.....",
        "..KYYK....KYYK....",
        "..KYYK....KYYK....",
        "...KAK....KaK.....",
        "....KKaKKaKK......",
        "...KAAaaaaadK.....",
        "..KAaaaaaaaaadK...",
        "..KaKWKaaKWKadK...",
        "..KaKKKaaKKKadK...",
        "..KaKKKaaKKKadK...",
        "..KdaaaKKaaaadK...",
        "...KddaaaadddK....",
        "....KKPPPPKK......",
        "...KPPWWWWppK.....",
        "...KAKWPPWKpK.....",
        "...KaKWWYWKaK.....",
        "...KdKwwwwKdK.....",
        "....KKppKKppK.....",
        "....KPpK..KPpK....",
        "....KPpK..KPpK....",
        "....KppK..KppK....",
        "....KKKK..KKKK....",
        "..................",
    ],
    # Frame 1: Waving right hand hello + tilted antennae
    [
        "..................",
        ".....KK......KK...",
        "....KYYK....KYYK..",
        "....KYYK....KYYK..",
        "....KAK....KaK....",
        "....KKaKKaKK......",
        "...KAAaaaaadK.....",
        "..KAaaaaaaaaadK...",
        "..KaKWKaaKWKadK...",
        "..KaKKKaaKKKadK...",
        "..KaKKKaaKKKadKKK.",
        "..KdaaaKKaaaadKAK.",
        "...KddaaaadddKKaK.",
        "....KKPPPPKK.KPdK.",
        "...KPPWWWWppKKpK..",
        "...KAKWPPWKpKKK...",
        "...KaKWWYWKpK.....",
        "...KdKwwwwKpK.....",
        "....KKppKKppK.....",
        "....KPpK..KPpK....",
        "....KPpK..KPpK....",
        "....KppK..KppK....",
        "....KKKK..KKKK....",
        "..................",
    ],
    # Frame 2: Cheering launch — both arms up, cyan antenna tips, 'o' mouth
    [
        "....KK......KK....",
        "...KCCK....KCCK...",
        "...KCCK....KCCK...",
        "....KAK....KaK....",
        "....KKaKKaKK......",
        "...KAAaaaaadK.....",
        "..KAaaaaaaaaadK...",
        "..KaKWKaaKWKadK...",
        "..KaKKKaaKKKadK...",
        ".KKaKKKaaKKKadKK..",
        "KAKdaaaKKaaaadKAK.",
        "KaKKddaKKadddKKaK.",
        "KdK.KKPPPPKK..KdK.",
        ".KKKPPWWWWppKKpK..",
        "...KpKWPPWKppKK...",
        "....KKWWYWKppK....",
        "....KKwwwwKKK.....",
        "....KKppKKppK.....",
        "....KPpK..KPpK....",
        "....KPpK..KPpK....",
        "....KppK..KppK....",
        "....KKKK..KKKK....",
        "..................",
        "..................",
    ],
    # Frame 3: Cheering hop (1 px higher, wider grin/o mouth, legs splayed slightly)
    [
        "...KK........KK...",
        "..KCCK......KCCK..",
        "..KCCK......KCCK..",
        "...KAK......KaK...",
        "....KKaKKaKK......",
        "...KAAaaaaadK.....",
        "..KAaaaaaaaaadK...",
        "..KaKWKaaKWKadK...",
        ".KKaKKKaaKKKadKK..",
        "KAKaKKKaaKKKadKAK.",
        "KaKdaaaKKaaaadKaK.",
        "KdKKddaKKadddKKdK.",
        ".KK.KKPPPPKK..KK..",
        "...KPPWWWWppKK....",
        "...KpKWPPWKppK....",
        "....KKWWYWKpK.....",
        "....KKwwwwKKK.....",
        "...KKppKKppKK.....",
        "..KPpK....KPpK....",
        "..KppK....KppK....",
        "..KKKK....KKKK....",
        "..................",
        "..................",
        "..................",
    ],
]


# =============================================================================
# 4. MOON — 36x36 crisp minimalist full moon
# =============================================================================

def _make_moon_matrix() -> List[str]:
    size = 36
    cx, cy, r_out = 17.5, 17.5, 16.4
    craters = [
        (11, 11, 3.6),
        (23, 10, 2.5),
        (24, 19, 3.9),
        (13, 22, 2.8),
        (19, 26, 2.2),
    ]
    g = [["." for _ in range(size)] for _ in range(size)]
    for y in range(size):
        for x in range(size):
            dx, dy = x - cx, y - cy
            d = math.hypot(dx, dy)
            if d > r_out + 0.55:
                continue
            if d > r_out - 0.55:
                g[y][x] = "K"
                continue
            lum = (-dx * 0.65 - dy * 0.75) / r_out
            if lum > 0.42:
                ch = "L"
            elif lum > -0.10:
                ch = "M"
            elif lum > -0.58:
                ch = "N"
            else:
                ch = "n"

            for crx, cry, crr in craters:
                cd = math.hypot(x - crx, y - cry)
                if cd <= crr:
                    clum = ((x - crx) * 0.65 + (y - cry) * 0.75) / crr
                    if cd > crr - 0.85:
                        ch = "L" if clum > 0.25 else "n"
                    else:
                        ch = "n" if clum < -0.05 else "N"
            g[y][x] = ch
    return ["".join(r) for r in g]


MOON_MATRIX: List[str] = _make_moon_matrix()


# =============================================================================
# 5. SATURN — 30x16 clean ringed planet
# =============================================================================

def _make_saturn_matrix() -> List[str]:
    w, h = 30, 16
    cx, cy, rp = 14.5, 7.5, 5.4
    ang = math.radians(-18.0)
    ca, sa = math.cos(ang), math.sin(ang)
    g = [["." for _ in range(w)] for _ in range(h)]

    def ring_val(x: float, y: float) -> float:
        dx, dy = x - cx, y - cy
        return math.hypot((dx * ca - dy * sa) / 13.2, (dx * sa + dy * ca) / 3.0)

    for y in range(h):
        for x in range(w):
            rv = ring_val(x, y)
            if 0.62 <= rv <= 1.0 and (y - cy) < (x - cx) * (-0.22):
                g[y][x] = "G" if rv > 0.80 else "T"

    for y in range(h):
        for x in range(w):
            dx, dy = x - cx, y - cy
            if math.hypot(dx, dy) <= rp:
                band = int((dy + rp) * 0.95) % 3
                shade = (dx * 0.5 + dy * 0.5) / rp
                if shade > 0.52:
                    g[y][x] = "b"
                elif band == 0:
                    g[y][x] = "G" if shade < 0.0 else "T"
                elif band == 1:
                    g[y][x] = "T" if shade < 0.12 else "t"
                else:
                    g[y][x] = "t" if shade < 0.28 else "b"

    for y in range(h):
        for x in range(w):
            rv = ring_val(x, y)
            if 0.64 <= rv <= 1.0 and (y - cy) >= (x - cx) * (-0.22):
                g[y][x] = "G" if (0.76 <= rv <= 0.92) else "T"

    out = [r[:] for r in g]
    for y in range(h):
        for x in range(w):
            if g[y][x] != ".":
                continue
            for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
                if 0 <= nx < w and 0 <= ny < h and g[ny][nx] != ".":
                    out[y][x] = "K"
                    break
    return ["".join(r) for r in out]


SATURN_MATRIX: List[str] = _make_saturn_matrix()


# =============================================================================
# 6. LAUNCHPAD — 76x30 hand-crafted steel gantry tower, umbilical arm & blast pad
#    Beacon mount tips: left tower (8..9, 1), right mast (66..67, 7)
# =============================================================================

def _build_launchpad_matrix() -> List[str]:
    w, h = 76, 30
    g = [["." for _ in range(w)] for _ in range(h)]

    def rect(x0: int, y0: int, x1: int, y1: int, ch: str) -> None:
        for y in range(max(0, y0), min(h, y1 + 1)):
            for x in range(max(0, x0), min(w, x1 + 1)):
                g[y][x] = ch

    # --- Left lattice gantry tower (x=5..12, y=2..23) ---
    rect(5, 2, 12, 3, "g")
    rect(6, 2, 11, 2, "s")
    # Vertical steel legs
    for y in range(3, 24):
        g[y][5] = "s"
        g[y][6] = "g"
        g[y][11] = "g"
        g[y][12] = "m"
    # Horizontal crossbars & crisp X-bracing
    for y_band in (4, 9, 14, 19):
        rect(6, y_band, 11, y_band, "g")
        if y_band < 19:
            for d in range(4):
                g[y_band + 1 + d][7 + d] = "s" if d < 2 else "g"
                g[y_band + 1 + d][10 - d] = "g"
    # Beacon cap housing (top at y=1)
    rect(7, 1, 10, 1, "m")

    # Umbilical service arm reaching right toward rocket (x=13..24, y=9..12)
    rect(13, 9, 24, 9, "s")
    rect(13, 10, 23, 11, "g")
    rect(13, 12, 24, 12, "m")
    # Truss diagonal under arm
    for i in range(4):
        g[13 + i][16 - i] = "g"
    # Red docking collar tip near rocket
    rect(24, 10, 25, 11, "R")

    # --- Right secondary telemetry mast (x=64..69, y=9..23) ---
    for y in range(10, 24):
        g[y][64] = "s"
        g[y][65] = "g"
        g[y][68] = "g"
        g[y][69] = "m"
    for y_band in (12, 16, 20):
        rect(65, y_band, 68, y_band, "g")
    for y in range(7, 10):
        g[y][66] = "s"
        g[y][67] = "m"
    rect(65, 9, 68, 9, "g")

    # --- Heavy concrete/steel blast pad base (x=2..73, y=24..29) ---
    # Angled side blast deflector ramps
    for r in range(5):
        rect(2 + (4 - r), 24 + r, 73 - (4 - r), 24 + r, "g" if r < 2 else "m")
    # Top deck concrete surface
    rect(6, 24, 69, 24, "w")
    rect(5, 25, 70, 25, "s")
    # Hazard stripe rim along y=26 (yellow / dark charcoal!)
    for x in range(4, 72):
        stripe = ((x - 4) // 3) & 1
        g[26][x] = "Y" if stripe == 0 else "m"
    # Reinforced lower concrete apron
    rect(3, 27, 72, 28, "g")
    rect(2, 29, 73, 29, "m")

    # Recessed exhaust flame trench directly under rocket (x=30..45)
    rect(30, 24, 45, 24, "m")
    rect(31, 25, 44, 28, "K")
    # Subtle glowing inner grate bars inside vent
    for x in range(32, 44, 3):
        for y in range(25, 28):
            g[y][x] = "m"

    # Crisp 1px dark-navy outline around non-empty silhouette
    out = [r[:] for r in g]
    for y in range(h):
        for x in range(w):
            if g[y][x] != ".":
                continue
            for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
                if 0 <= nx < w and 0 <= ny < h and g[ny][nx] not in (".", "K"):
                    out[y][x] = "K"
                    break
    return ["".join(r) for r in out]


LAUNCHPAD_MATRIX: List[str] = _build_launchpad_matrix()


# =============================================================================
# 7. LOGO_FONT_16X20 — Authentic 1980s bold arcade pixel-art bitmap letters
#    Hand-crafted chamfered 16x20 matrices for "ASTROGO" (no AI fluff!)
# =============================================================================

LOGO_FONT_16X20: Dict[str, List[str]] = {
    "A": [
        "....########....",
        "...##########...",
        "..############..",
        ".#####....#####.",
        ".####......####.",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "################",
        "################",
        "################",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
    ],
    "S": [
        "..############..",
        ".##############.",
        "################",
        "####........####",
        "####........####",
        "####............",
        "#####...........",
        ".#######........",
        "..##########....",
        "...###########..",
        ".....##########.",
        ".........#######",
        "............####",
        "............####",
        "####........####",
        "####........####",
        "################",
        ".##############.",
        "..############..",
        "...##########...",
    ],
    "T": [
        "################",
        "################",
        "################",
        "################",
        ".....######.....",
        ".....######.....",
        ".....######.....",
        ".....######.....",
        ".....######.....",
        ".....######.....",
        ".....######.....",
        ".....######.....",
        ".....######.....",
        ".....######.....",
        ".....######.....",
        ".....######.....",
        ".....######.....",
        ".....######.....",
        ".....######.....",
        ".....######.....",
    ],
    "R": [
        "#############...",
        "##############..",
        "###############.",
        "####.......#####",
        "####........####",
        "####........####",
        "####........####",
        "####.......#####",
        "###############.",
        "##############..",
        "############....",
        "####...#####....",
        "####....#####...",
        "####.....#####..",
        "####......#####.",
        "####......#####.",
        "####.......#####",
        "####.......#####",
        "####........####",
        "####........####",
    ],
    "O": [
        "..############..",
        ".##############.",
        "################",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "################",
        ".##############.",
        "..############..",
        "...##########...",
    ],
    "G": [
        "..############..",
        ".##############.",
        "################",
        "####........####",
        "####........####",
        "####............",
        "####............",
        "####............",
        "####....########",
        "####....########",
        "####....########",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "####........####",
        "################",
        ".##############.",
        "..############..",
        "...##########...",
    ],
}


def validate_all() -> None:
    specs = [
        ("rocket_grid", ROCKET_FRAMES, 25, 33),
        ("flame_grid", FLAME_FRAMES, 11, 15),
        ("martian_grid", MARTIAN_FRAMES, 18, 24),
        ("launchpad", [LAUNCHPAD_MATRIX], 76, 30),
        ("moon", [MOON_MATRIX], 36, 36),
        ("saturn", [SATURN_MATRIX], 30, 16),
    ]
    for name, frames, ew, eh in specs:
        for fi, mat in enumerate(frames):
            assert len(mat) == eh, f"{name}[{fi}] height {len(mat)} != {eh}"
            for ri, row in enumerate(mat):
                assert len(row) == ew, f"{name}[{fi}] row {ri} width {len(row)} != {ew}"
                for ci, ch in enumerate(row):
                    assert ch in PALETTE, f"{name}[{fi}][{ri},{ci}] unknown key '{ch}'"
    for ch, mat in LOGO_FONT_16X20.items():
        assert len(mat) == 20, f"logo glyph '{ch}' height {len(mat)} != 20"
        for ri, row in enumerate(mat):
            assert len(row) == 16, f"logo glyph '{ch}' row {ri} width {len(row)} != 16"
            assert set(row) <= {".", "#"}, f"logo glyph '{ch}' invalid char"


if __name__ == "__main__":
    validate_all()
    print("All clean hand-crafted matrices validated OK!")
