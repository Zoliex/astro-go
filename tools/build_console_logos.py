#!/usr/bin/env python3
"""
Extracts official console brand wordmarks from launcher/main/images.c,
strips magenta backgrounds and horizontal flanking rules, generates matching
wordmarks for utility tabs, emits launcher/main/console_logos.h (packed 1-bit),
and renders assets/ui/preview_console_logos.png with a 320x240 wheel mockup.
"""

from __future__ import annotations

import io
import re
from pathlib import Path
from typing import Dict, List, Tuple

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
IMAGES_C = ROOT / "launcher" / "main" / "images.c"
OUT_HEADER = ROOT / "launcher" / "main" / "console_logos.h"
PREVIEW_PNG = ROOT / "assets" / "ui" / "preview_console_logos.png"

BANNER_MAP: List[Tuple[str, str]] = [
    ("nes", "banner_nes.png"),
    ("snes", "banner_snes.png"),
    ("gb", "banner_gb.png"),
    ("gbc", "banner_gbc.png"),
    ("gw", "banner_gw.png"),
    ("sms", "banner_sms.png"),
    ("gg", "banner_gg.png"),
    ("md", "banner_md.png"),
    ("col", "banner_col.png"),
    ("pce", "banner_pce.png"),
    ("lnx", "banner_lnx.png"),
    ("doom", "banner_doom.png"),
]

UTILITY_LABELS: List[Tuple[str, str]] = [
    ("all", "TOUS LES JEUX"),
    ("favorite", "FAVORIS"),
    ("recent", "RÉCENTS"),
    ("settings", "PARAMÈTRES"),
]


def load_embedded_pngs(images_c: Path) -> Dict[str, Image.Image]:
    txt = images_c.read_text(encoding="utf-8", errors="ignore")
    pat = re.compile(r'"((?:banner_[^"]+|logo_msx)\.png)",\s*\d+,\s*\{([^}]+)\}', re.S)
    out: Dict[str, Image.Image] = {}
    for name, body in pat.findall(txt):
        raw = bytes(int(h, 16) for h in re.findall(r"\\x([0-9A-Fa-f]{2})", body))
        out[name] = Image.open(io.BytesIO(raw)).convert("RGBA")
    return out


def crop_mask(mask: List[List[bool]]) -> List[List[bool]]:
    h = len(mask)
    w = len(mask[0]) if h else 0
    x0, y0, x1, y1 = w, h, -1, -1
    for y in range(h):
        for x in range(w):
            if mask[y][x]:
                if x < x0: x0 = x
                if x > x1: x1 = x
                if y < y0: y0 = y
                if y > y1: y1 = y
    if x1 < x0 or y1 < y0:
        return [[True]]
    return [row[x0:x1 + 1] for row in mask[y0:y1 + 1]]


def banner_to_mask(img: Image.Image) -> List[List[bool]]:
    w, h = img.size
    px = img.load()
    # Non-magenta bright foreground pixels -> True
    mask: List[List[bool]] = [[False] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if a < 128:
                continue
            # Filter out #FF00FF chroma key background
            if r > 180 and g < 80 and b > 180:
                continue
            if (r + g + b) > 300:
                mask[y][x] = True

    # Strip horizontal hairline flanking rules from left and right edges.
    # Rule rows sit near midline and contain <= 2 lit pixels per column.
    def is_rule_col(x: int) -> bool:
        ys = [y for y in range(h) if mask[y][x]]
        if not ys:
            return True
        if len(ys) <= 2 and all(9 <= y <= 14 for y in ys):
            return True
        return False

    lx = 0
    while lx < w and is_rule_col(lx):
        lx += 1
    rx = w - 1
    while rx >= lx and is_rule_col(rx):
        rx -= 1

    # Also drop stray 1-2px gap + rule artifacts if right/left edge is purely 1-row bar
    for x in range(0, lx):
        for y in range(h):
            mask[y][x] = False
    for x in range(rx + 1, w):
        for y in range(h):
            mask[y][x] = False

    return crop_mask(mask)


def msx_logo_to_mask(img: Image.Image) -> List[List[bool]]:
    w, h = img.size
    px = img.load()
    # logo_msx.png has a black band (rows with >=6 dark pixels) containing bold white "MSX"
    mask: List[List[bool]] = [[False] * w for _ in range(h)]
    for y in range(h):
        dark_cnt = sum(1 for x in range(2, w - 2) if (px[x, y][0] + px[x, y][1] + px[x, y][2]) < 240)
        if dark_cnt < 6:
            continue
        for x in range(2, w - 2):
            r, g, b, a = px[x, y]
            if a >= 128 and (r + g + b) > 380:
                mask[y][x] = True
    return crop_mask(mask)


def text_to_mask(text: str) -> List[List[bool]]:
    font_candidates = [
        "C:/Windows/Fonts/seguisb.ttf",
        "C:/Windows/Fonts/arialbd.ttf",
        "C:/Windows/Fonts/calibrib.ttf",
        "arialbd.ttf",
        "arial.ttf",
    ]
    font = None
    for fc in font_candidates:
        try:
            font = ImageFont.truetype(fc, 17)
            break
        except Exception:
            continue
    if font is None:
        font = ImageFont.load_default()

    tmp = Image.new("L", (320, 44), 0)
    draw = ImageDraw.Draw(tmp)
    draw.text((8, 10), text, fill=255, font=font)
    w, h = tmp.size
    px = tmp.load()
    mask = [[px[x, y] >= 120 for x in range(w)] for y in range(h)]
    return crop_mask(mask)


def pack_mask_1bit(mask: List[List[bool]]) -> Tuple[int, int, List[int]]:
    h = len(mask)
    w = len(mask[0])
    stride = (w + 7) // 8
    out: List[int] = []
    for y in range(h):
        row = mask[y]
        for bx in range(stride):
            byte = 0
            for bit in range(8):
                x = bx * 8 + bit
                if x < w and row[x]:
                    byte |= (0x80 >> bit)
            out.append(byte)
    return w, h, out


def emit_c_header(logos: List[Tuple[str, List[List[bool]]]], out_path: Path) -> None:
    lines = [
        "#pragma once",
        "// Auto-generated by tools/build_console_logos.py.",
        "// Tightly cropped 1-bit official console brand wordmarks for the frameless Astro-Go wheel.",
        "",
        "#include <stdint.h>",
        "",
        "typedef struct {",
        "    const char *name;",
        "    uint16_t w;",
        "    uint8_t h;",
        "    const uint8_t *bits;",
        "} console_logo_t;",
        "",
    ]
    total_bytes = 0
    for name, mask in logos:
        w, h, data = pack_mask_1bit(mask)
        total_bytes += len(data)
        lines.append(f"static const uint8_t logo_bits_{name}[{len(data)}] = {{")
        for i in range(0, len(data), 16):
            lines.append("    " + ", ".join(f"0x{b:02X}" for b in data[i:i + 16]) + ",")
        lines.append("};")
    lines.append("")
    lines.append(f"static const console_logo_t console_logos[{len(logos)}] = {{")
    for name, mask in logos:
        h = len(mask)
        w = len(mask[0])
        lines.append(f'    {{"{name}", {w}, {h}, logo_bits_{name}}},')
    lines.append("};")
    lines.append(f"#define CONSOLE_LOGOS_COUNT ({len(logos)})")
    lines.append("")
    out_path.write_text("\n".join(lines), encoding="utf-8")
    print(f"Wrote {out_path} ({len(logos)} logos, {total_bytes} bytes packed)")


def mask_to_rgba(mask: List[List[bool]], color: Tuple[int, int, int], alpha: int = 255) -> Image.Image:
    h = len(mask)
    w = len(mask[0])
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    px = im.load()
    col = (color[0], color[1], color[2], alpha)
    for y in range(h):
        for x in range(w):
            if mask[y][x]:
                px[x, y] = col
    return im


def fit_scale_nearest(im: Image.Image, max_w: int, max_h: int, max_scale: float = 2.2) -> Image.Image:
    s = min(max_w / im.width, max_h / im.height, max_scale)
    nw = max(1, int(round(im.width * s)))
    nh = max(1, int(round(im.height * s)))
    return im.resize((nw, nh), Image.Resampling.NEAREST)


def render_preview(logos: List[Tuple[str, List[List[bool]]]], out_path: Path) -> None:
    out_path.parent.mkdir(parents=True, exist_ok=True)
    by_name = {n: m for n, m in logos}

    sheet = Image.new("RGBA", (680, 620), (8, 12, 28, 255))
    draw = ImageDraw.Draw(sheet)
    try:
        font = ImageFont.truetype("arial.ttf", 12)
    except Exception:
        font = ImageFont.load_default()

    draw.text((16, 10), "Extracted Brand Logos (1-bit tightly cropped, zero borders / rules):", fill=(164, 184, 220), font=font)

    cols = 3
    cw, ch = 212, 42
    for idx, (name, mask) in enumerate(logos):
        r, c = divmod(idx, cols)
        x = 16 + c * (cw + 8)
        y = 32 + r * (ch + 6)
        draw.rectangle([x, y, x + cw, y + ch], fill=(12, 18, 40, 255), outline=(42, 62, 102, 255), width=1)
        im = fit_scale_nearest(mask_to_rgba(mask, (248, 244, 236)), cw - 56, ch - 10, max_scale=2.0)
        sheet.alpha_composite(im, (x + 50, y + (ch - im.height) // 2))
        draw.text((x + 6, y + 14), name.upper(), fill=(120, 168, 236), font=font)

    # Full 320x240 frameless wheel mockup (shown at 1x left, subtle border only around mockup frame)
    mx, my = 180, 340
    mock = Image.new("RGBA", (320, 240), (8, 12, 28, 255))
    md = ImageDraw.Draw(mock)
    # Soft stars
    for sx, sy, c in ((22, 18, 200), (64, 48, 120), (288, 22, 180), (260, 88, 140), (42, 160, 150), (294, 188, 120), (140, 210, 110)):
        md.point((sx, sy), fill=(c, c + 10, min(255, c + 40), 255))
    # Soft single-tone divider
    for x in range(14, 306):
        dist = abs(x - 160) / 146.0
        v = int(76 - dist * 54)
        g = int(132 - dist * 98)
        b = int(208 - dist * 140)
        md.point((x, 32), fill=(v, g, b, 255))
    md.text((126, 10), "ASTROGO", fill=(252, 224, 76, 255), font=font)

    slots = [
        (-2, "recent", 112, 16, 36, 48),
        (-1, "all", 152, 22, 86, 82),
        (0, "nes", 264, 42, 255, 126),
        (1, "snes", 152, 22, 86, 170),
        (2, "gb", 112, 16, 36, 204),
    ]
    for s, name, max_w, max_h, alpha, cy in slots:
        m = by_name[name]
        lim = mask_to_rgba(m, (248, 244, 236), alpha)
        scaled = fit_scale_nearest(lim, max_w, max_h, max_scale=2.2)
        mock.alpha_composite(scaled, ((320 - scaled.width) // 2, cy - scaled.height // 2))

    md.line([(0, 222), (319, 222)], fill=(43, 62, 106, 255))
    md.rectangle([0, 223, 319, 239], fill=(10, 16, 36, 255))
    md.text((88, 225), "D-Pad Choisir   A Ouvrir   START Options", fill=(200, 212, 236, 255), font=font)

    draw.text((180, 320), "320x240 Frameless Home Wheel Mockup (no box, opacity fade):", fill=(248, 244, 236), font=font)
    draw.rectangle([mx - 1, my - 1, mx + 320, my + 240], outline=(76, 126, 204, 255), width=1)
    sheet.alpha_composite(mock, (mx, my))
    sheet.save(out_path)
    print(f"Wrote {out_path}")


def main() -> None:
    pngs = load_embedded_pngs(IMAGES_C)
    logos: List[Tuple[str, List[List[bool]]]] = []
    for short_name, png_name in BANNER_MAP:
        if png_name not in pngs:
            raise RuntimeError(f"Missing {png_name} in {IMAGES_C}")
        logos.append((short_name, banner_to_mask(pngs[png_name])))
    if "logo_msx.png" in pngs:
        logos.append(("msx", msx_logo_to_mask(pngs["logo_msx.png"])))
    for short_name, label in UTILITY_LABELS:
        logos.append((short_name, text_to_mask(label)))

    emit_c_header(logos, OUT_HEADER)
    render_preview(logos, PREVIEW_PNG)


if __name__ == "__main__":
    main()
