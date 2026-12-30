#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""astro-go flasher — Cross-platform 3-step GUI (Windows / Linux / macOS)."""

import ast
import ctypes
import html
import json
import math
import os
import re
import shlex
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

from PySide6.QtCore import QPointF, QRectF, QSize, Qt, QThread, QTimer, Signal
from PySide6.QtGui import (
    QColor,
    QGuiApplication,
    QIcon,
    QImage,
    QPainter,
    QPainterPath,
    QPen,
    QPixmap,
    QTextCursor,
)
from PySide6.QtWidgets import (
    QApplication,
    QCheckBox,
    QComboBox,
    QDialog,
    QFileDialog,
    QFormLayout,
    QFrame,
    QGridLayout,
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QMainWindow,
    QMessageBox,
    QPlainTextEdit,
    QProgressBar,
    QPushButton,
    QScrollArea,
    QSizePolicy,
    QSplitter,
    QStyleOptionButton,
    QToolTip,
    QVBoxLayout,
    QWidget,
)

try:
    import serial
    import serial.tools.list_ports

    HAS_PYSERIAL = True
except ImportError:
    HAS_PYSERIAL = False


# ============================================================================
# Chemins & constantes
# ============================================================================

ROOT_DIR = Path(__file__).resolve().parent
VERSION_FILE = ROOT_DIR / "VERSION"
CONFIG_FILE = ROOT_DIR / "astro_studio_config.json"
LEGACY_REGISTRY_FILE = ROOT_DIR / "serial_registry.json"
TARGETS_DIR = ROOT_DIR / "components" / "retro-go" / "targets"

IS_WINDOWS = os.name == "nt"
IS_MACOS = sys.platform == "darwin"
IS_LINUX = sys.platform.startswith("linux")

UI_FONT_CSS = (
    '"Segoe UI Variable Text", "Segoe UI", sans-serif'
    if IS_WINDOWS
    else (
        '".AppleSystemUIFont", "SF Pro Text", "Helvetica Neue", sans-serif'
        if IS_MACOS
        else '"Inter", "Ubuntu", "Noto Sans", sans-serif'
    )
)
MONO_FONT_CSS = (
    '"Cascadia Mono", "Consolas", monospace'
    if IS_WINDOWS
    else (
        '"SF Mono", "Menlo", "Monaco", monospace'
        if IS_MACOS
        else '"DejaVu Sans Mono", "Liberation Mono", "Ubuntu Mono", monospace'
    )
)

APP_NAMES = ["launcher", "retro-core", "prboom-go", "gwenesis", "fmsx"]
BAUD_RATES = ["921600", "460800", "1152000", "115200"]

SERIAL_RE = re.compile(r"^[A-Za-z0-9._-]{1,31}$")
MAC_RE = re.compile(r"MAC:\s*([0-9a-fA-F]{2}(?::[0-9a-fA-F]{2}){5})")
CHIP_RE = re.compile(r"Chip is\s+(.+)", re.IGNORECASE)
FLASH_SIZE_RE = re.compile(r"(?:Detected|Auto-detected)\s+flash\s+size:\s*(\d+)\s*MB", re.IGNORECASE)
NINJA_RE = re.compile(r"\[(\d+)/(\d+)\]")
PCT_RE = re.compile(r"\((\d{1,3})\s*%\)")
NVS_SERIAL_LINE_RE = re.compile(r"astro\s*:\s*serial\s*=\s*(.+)$")
NVS_LANG_LINE_RE = re.compile(r"astro\s*:\s*lang\s*=\s*(\d+)")

ESP_APP_DESC_MAGIC = 0xABCD5432
DUMP_START_ADDR = 0x8000
DUMP_LEN_BYTES = 0x8200  # 0x8000..0x10200 (partitions + NVS + entête launcher)

# Matrice exacte du "A" du logo ASTROGO (tools/boot_sprites.py)
ASTRO_A_MATRIX = [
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
]

# Palette sunset 8-bit exacte (tools/build_boot_assets.py)
ASTRO_LOGO_BANDS = [
    (255, 244, 148),  # 0: pale cream-gold
    (252, 224, 76),   # 1: bright solar gold
    (252, 180, 48),   # 2: arcade amber
    (244, 112, 36),   # 3: 80s sunset orange
    (220, 56, 44),    # 4: coral red
    (176, 32, 56),    # 5: deep crimson
    (108, 24, 76),    # 6: retro plum-violet
]

ASTRO_LOGO_ROW_SPEC = [
    (0, 0, False), (0, 1, True),  (1, 1, False), (1, 1, False), (1, 2, True),
    (2, 2, False), (2, 2, False), (2, 3, True),  (3, 3, False), (3, 3, False),
    (3, 4, True),  (4, 4, False), (4, 4, False), (4, 5, True),  (5, 5, False),
    (5, 5, False), (5, 6, True),  (6, 6, False), (6, 6, False), (6, 6, False),
]


# ============================================================================
# Fonctions utilitaires pures
# ============================================================================

def detect_default_idf_path() -> str:
    env = os.getenv("IDF_PATH", "").strip()
    if env:
        return env
    home = Path.home()
    if IS_WINDOWS:
        candidates = [
            Path(r"C:\esp\v5.3\esp-idf"),
            Path(r"C:\Espressif\frameworks\esp-idf-v5.3"),
            home / "esp" / "esp-idf",
        ]
    else:
        candidates = [
            home / "esp" / "v5.3" / "esp-idf",
            home / "esp" / "esp-idf",
            Path("/opt/esp-idf"),
            Path("/opt/esp/idf"),
        ]
    for c in candidates:
        if c.exists():
            return str(c)
    return str(candidates[0])


def detect_default_idf_tools_path() -> str:
    env = os.getenv("IDF_TOOLS_PATH", "").strip()
    if env:
        return env
    if IS_WINDOWS:
        for c in (Path(r"C:\Espressif"), Path.home() / ".espressif"):
            if c.exists():
                return str(c)
        return r"C:\Espressif"
    return str(Path.home() / ".espressif")


def idf_export_script(idf_path: str) -> Path:
    base = Path(idf_path or detect_default_idf_path()).expanduser()
    return base / ("export.ps1" if IS_WINDOWS else "export.sh")


def default_config() -> dict:
    return {
        "idf_path": detect_default_idf_path(),
        "idf_tools_path": detect_default_idf_tools_path(),
        "last_port": "",
        "last_baud": "921600",
        "last_target": "astro-go",
        "last_lang": "",
    }


def load_config() -> dict:
    cfg = default_config()
    if CONFIG_FILE.exists():
        try:
            data = json.loads(CONFIG_FILE.read_text(encoding="utf-8"))
            if isinstance(data, dict):
                for k in cfg:
                    if k in data and isinstance(data[k], str):
                        cfg[k] = data[k]
                return cfg
        except (OSError, json.JSONDecodeError):
            pass

    # Migration douce en lecture seule depuis l'ancien fichier (sans charger les appareils)
    if LEGACY_REGISTRY_FILE.exists():
        try:
            old = json.loads(LEGACY_REGISTRY_FILE.read_text(encoding="utf-8"))
            settings = old.get("settings", {}) if isinstance(old, dict) else {}
            if isinstance(settings, dict):
                for k in cfg:
                    if k in settings and isinstance(settings[k], str):
                        cfg[k] = settings[k]
        except (OSError, json.JSONDecodeError):
            pass
    save_config(cfg)
    return cfg


def save_config(cfg: dict) -> None:
    clean = {k: str(cfg.get(k, v)) for k, v in default_config().items()}
    tmp = CONFIG_FILE.with_suffix(".json.tmp")
    try:
        tmp.write_text(json.dumps(clean, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        tmp.replace(CONFIG_FILE)
    except OSError:
        pass


def read_version_file() -> str:
    if VERSION_FILE.exists():
        try:
            ver = VERSION_FILE.read_text(encoding="utf-8").strip()
            if ver:
                return ver
        except OSError:
            pass
    return "1.0.0"


def write_version_file(version: str) -> None:
    VERSION_FILE.write_text(version.strip() + "\n", encoding="utf-8", newline="\n")


def list_targets() -> list[str]:
    targets = []
    if TARGETS_DIR.exists():
        for cfg in TARGETS_DIR.glob("*/config.h"):
            targets.append(cfg.parent.name)
    targets.sort()
    if "astro-go" in targets:
        targets.remove("astro-go")
        targets.insert(0, "astro-go")
    return targets or ["astro-go"]


def detect_firmware_languages() -> list[tuple[str, int, str]]:
    """Return [(code, lang_id, display_name), ...] parsed from rg_localization.h & translations.h."""
    fallback = [("en", 0, "English"), ("fr", 1, "Français"), ("de", 2, "Deutsch")]
    loc_h = ROOT_DIR / "components" / "retro-go" / "rg_localization.h"
    trans_h = ROOT_DIR / "components" / "retro-go" / "translations.h"
    if not loc_h.exists():
        return fallback
    try:
        loc_txt = loc_h.read_text(encoding="utf-8", errors="replace")
        enum_m = re.search(r"typedef\s+enum\s*\{([^}]*)\}\s*rg_language_t\s*;", loc_txt, re.S)
        if not enum_m:
            return fallback
        entries: list[tuple[str, int]] = []
        next_id = 0
        for raw_line in enum_m.group(1).splitlines():
            line = re.sub(r"//.*", "", raw_line).strip()
            if not line:
                continue
            m = re.match(r"RG_LANG_([A-Z0-9_]+)\s*(?:=\s*(\d+))?\s*,?", line)
            if not m:
                continue
            code = m.group(1).lower()
            if code == "max":
                break
            if m.group(2) is not None:
                next_id = int(m.group(2))
            entries.append((code, next_id))
            next_id += 1
        if not entries:
            return fallback

        names: dict[str, str] = {}
        if trans_h.exists():
            trans_txt = trans_h.read_text(encoding="utf-8", errors="replace")
            arr_m = re.search(r"language_names\s*\[[^\]]*\]\s*=\s*\{([^}]*)\}", trans_txt, re.S)
            if arr_m:
                for nm in re.finditer(r'\[RG_LANG_([A-Z0-9_]+)\]\s*=\s*"([^"]+)"', arr_m.group(1)):
                    names[nm.group(1).lower()] = nm.group(2)
        return [(code, lid, names.get(code, code.upper())) for code, lid in entries]
    except OSError:
        return fallback


def parse_nvs_serial_line(line: str) -> str:
    """Parse an NVS line `astro:serial = ...` (e.g. `b'RGC001\\x00'`) and return the clean SN."""
    m = NVS_SERIAL_LINE_RE.search(line or "")
    if not m:
        return ""
    raw = m.group(1).strip()
    try:
        val = ast.literal_eval(raw)
        if isinstance(val, bytes):
            return val.decode("utf-8", errors="replace").rstrip("\x00").strip()
        if isinstance(val, str):
            return val.rstrip("\x00").strip()
    except (ValueError, SyntaxError):
        pass
    cleaned = re.sub(r"^[bB](?=['\"])", "", raw).strip("'\"")
    return cleaned.replace("\\x00", "").rstrip("\x00").strip()


def validate_serial(value: str) -> bool:
    return bool(SERIAL_RE.match((value or "").strip()))


def format_esp_sn(mac_or_sn: str) -> str:
    cleaned = re.sub(r"[^0-9A-Fa-f]", "", mac_or_sn or "").upper()
    return cleaned if len(cleaned) == 12 else ""


def format_mac_colon(mac_or_sn: str) -> str:
    hex12 = format_esp_sn(mac_or_sn)
    if not hex12:
        return ""
    return ":".join(hex12[i:i + 2].lower() for i in range(0, 12, 2))


def make_full_serial(unit_serial: str, mac_or_sn: str) -> str:
    unit = (unit_serial or "").strip()
    esp_sn = format_esp_sn(mac_or_sn)
    if unit and esp_sn:
        if unit.upper().endswith("-" + esp_sn):
            return unit
        return f"{unit}-{esp_sn}"
    return unit or esp_sn


def app_bin_size_kb(app_name: str) -> int | None:
    bin_path = ROOT_DIR / app_name / "build" / f"{app_name}.bin"
    if bin_path.exists():
        try:
            return max(1, round(bin_path.stat().st_size / 1024))
        except OSError:
            return None
    return None


def format_size_human(num_bytes: int) -> str:
    n = max(0, int(num_bytes or 0))
    if n < 1024 * 1024:
        return f"{round(n / 1024)} KB"
    mb = n / (1024 * 1024)
    return f"{mb:.1f} MB"


def partition_color(name: str, ptype: int = 0, subtype: int = 0) -> str:
    low = (name or "").strip().lower()
    if low == "launcher":
        return "#0078D4"
    if low == "retro-core":
        return "#00B7C3"
    if low == "prboom-go":
        return "#E76F51"
    if low == "gwenesis":
        return "#8B5CF6"
    if low == "fmsx":
        return "#10B981"
    if low in ("spiffs", "vfs", "fat", "littlefs") or (ptype == 1 and subtype in (0x81, 0x82, 0x83)):
        return "#EC4899"
    if low in ("nvs", "otadata", "phy_init", "nvs_keys") or ptype == 1:
        return "#F59E0B"
    return "#6366F1"


def build_flash_segments(partitions: list[dict], flash_size_mb: int = 0) -> dict:
    """Regroupe les partitions en segments colorés pour la barre d'usage Flash."""
    sys_names = {"nvs", "otadata", "phy_init", "nvs_keys"}
    sys_bytes = 0
    sys_parts: list[str] = []
    segments: list[dict] = []
    used_bytes = 0

    for pt in partitions or []:
        name = str(pt.get("name", "")).strip()
        size = max(0, int(pt.get("size", 0) or 0))
        ptype = int(pt.get("type", 0) or 0)
        subtype = int(pt.get("subtype", 0) or 0)
        if not name or size <= 0:
            continue
        used_bytes += size
        low = name.lower()
        if low in sys_names:
            sys_bytes += size
            sys_parts.append(f"{name} ({format_size_human(size)})")
        else:
            segments.append({
                "label": name,
                "size": size,
                "color": partition_color(name, ptype, subtype),
                "tooltip": f"{name} — {format_size_human(size)}",
            })

    if sys_bytes > 0:
        segments.insert(0, {
            "label": "System / NVS",
            "size": sys_bytes,
            "color": partition_color("nvs", 1, 2),
            "tooltip": f"System / NVS — {format_size_human(sys_bytes)}\n" + ", ".join(sys_parts),
        })

    if flash_size_mb and flash_size_mb > 0:
        total_bytes = int(flash_size_mb) * 1024 * 1024
    else:
        total_bytes = 16 * 1024 * 1024
        while used_bytes > total_bytes:
            total_bytes *= 2

    if used_bytes > total_bytes:
        total_bytes = used_bytes

    free_bytes = max(0, total_bytes - used_bytes)
    used_pct = (used_bytes * 100.0 / total_bytes) if total_bytes > 0 else 0.0
    for seg in segments:
        pct = (seg["size"] * 100.0 / total_bytes) if total_bytes > 0 else 0.0
        seg["tooltip"] = f"{seg['tooltip']} ({pct:.1f}%)"

    return {
        "total_bytes": total_bytes,
        "used_bytes": used_bytes,
        "free_bytes": free_bytes,
        "used_pct": used_pct,
        "segments": segments,
    }


def detect_serial_ports() -> list[dict]:
    if not HAS_PYSERIAL:
        return []
    raw_ports = list(serial.tools.list_ports.comports())
    if IS_MACOS:
        # On macOS, /dev/tty.* blocks on DCD in esptool; prefer matching /dev/cu.* devices.
        cu_names = {p.device[len("/dev/cu."):] for p in raw_ports if p.device.startswith("/dev/cu.")}
        raw_ports = [
            p for p in raw_ports
            if not (p.device.startswith("/dev/tty.") and p.device[len("/dev/tty."):] in cu_names)
        ]

    result: list[dict] = []
    for p in raw_ports:
        vid = p.vid or 0
        pid = p.pid or 0
        desc = p.description or "Serial port"
        hwid = p.hwid or ""
        is_esp = (
            (vid == 0x303A)
            or ("ESP32" in desc.upper())
            or ("VID_303A" in hwid.upper())
            or ("303A:" in hwid.upper())
        )
        is_msc = pid == 0x4002
        raw_sn = p.serial_number or ""
        esp_sn = format_esp_sn(raw_sn)
        mac = format_mac_colon(raw_sn)
        chip_label = "ESP32-S3" if is_esp else desc
        label = f"{p.device} — {chip_label}"
        if esp_sn:
            label += f" ({esp_sn})"
        if is_msc:
            label += " (USB Drive Mode)"
        result.append({
            "device": p.device,
            "description": desc,
            "is_esp": is_esp,
            "is_msc": is_msc,
            "mac": mac,
            "esp_sn": esp_sn,
            "label": label,
        })
    result.sort(key=lambda item: (not item["is_esp"], item["device"]))
    return result


def parse_board_dump(raw: bytes, base_addr: int = DUMP_START_ADDR) -> dict:
    """Extrait table des partitions et esp_app_desc_t d'un dump flash démarrant à 0x8000."""
    info = {
        "partitions": [],
        "app_name": "",
        "app_version": "",
        "app_date": "",
        "app_time": "",
        "idf_ver": "",
    }
    if not raw or len(raw) < 32:
        return info

    # 1) Table des partitions (0x8000 -> offset 0x0000, max 0x1000)
    pt_end = min(len(raw), 0x1000)
    launcher_offset = None
    for off in range(0, pt_end - 31, 32):
        rec = raw[off:off + 32]
        if rec[:2] != b"\xAA\x50":
            break
        ptype, psub, poff, psize = struct.unpack("<BBII", rec[2:12])
        pname = rec[12:28].split(b"\x00", 1)[0].decode("utf-8", errors="replace").strip()
        if not pname:
            continue
        info["partitions"].append({
            "name": pname,
            "type": ptype,
            "subtype": psub,
            "offset": poff,
            "size": psize,
        })
        if pname == "launcher":
            launcher_offset = poff

    # 2) esp_app_desc_t (magic 0xABCD5432, généralement à partition_offset + 0x20)
    magic_bytes = struct.pack("<I", ESP_APP_DESC_MAGIC)
    desc_idx = -1
    candidates = []
    if launcher_offset is not None:
        candidates.append(launcher_offset - base_addr + 0x20)
    candidates.append(0x10000 - base_addr + 0x20)
    for cand in candidates:
        if 0 <= cand <= len(raw) - 144 and raw[cand:cand + 4] == magic_bytes:
            desc_idx = cand
            break
    if desc_idx < 0:
        found = raw.find(magic_bytes)
        if 0 <= found <= len(raw) - 144:
            desc_idx = found

    if desc_idx >= 0:
        def _cstr(start: int, length: int) -> str:
            return raw[start:start + length].split(b"\x00", 1)[0].decode("utf-8", errors="replace").strip()

        info["app_version"] = _cstr(desc_idx + 16, 32)
        info["app_name"] = _cstr(desc_idx + 48, 32)
        info["app_time"] = _cstr(desc_idx + 80, 16)
        info["app_date"] = _cstr(desc_idx + 96, 16)
        info["idf_ver"] = _cstr(desc_idx + 112, 32)

    return info


def is_board_blank(dump: dict) -> bool:
    """Retourne True si la carte ne contient aucun programme/partition applicative."""
    if not isinstance(dump, dict):
        return True
    parts = dump.get("partitions") or []
    if not parts:
        return True
    has_app_part = any(int(pt.get("type", -1)) == 0 for pt in parts)
    has_app_ver = bool((dump.get("app_version") or "").strip())
    return (not has_app_part) and (not has_app_ver)


def ps_quote(value: str) -> str:
    return "'" + str(value).replace("'", "''") + "'"


def set_windows_titlebar_theme(hwnd: int, is_dark: bool) -> None:
    if os.name != "nt":
        return
    try:
        dwm = ctypes.windll.dwmapi
        val = ctypes.c_int(1 if is_dark else 0)
        for attr in (20, 19):  # DWMWA_USE_IMMERSIVE_DARK_MODE
            if dwm.DwmSetWindowAttribute(ctypes.c_void_p(hwnd), attr, ctypes.byref(val), ctypes.sizeof(val)) == 0:
                break
    except Exception:
        pass


def reset_esp32_rts(port: str, baudrate: int = 115200) -> None:
    if not HAS_PYSERIAL:
        raise RuntimeError("Missing 'pyserial' module.")
    with serial.Serial(port, baudrate, timeout=0.2) as ser:
        ser.dtr = False
        ser.rts = True
        time.sleep(0.12)
        ser.rts = False


# ============================================================================
# Logo "A" d'AstroGO (pixel-art exact fidèle à tools/boot_sprites.py)
# ============================================================================

def _snap_rgb565(r: int, g: int, b: int) -> tuple[int, int, int]:
    return (r & 0xF8, g & 0xFC, b & 0xF8)


def create_astro_a_image() -> QImage:
    """Construit l'image 18x22 RGBA du 'A' du logo ASTROGO."""
    w, h = 18, 22
    img = QImage(w, h, QImage.Format.Format_RGBA8888)
    img.fill(Qt.GlobalColor.transparent)

    mask = set()
    for y, row in enumerate(ASTRO_A_MATRIX):
        for x, ch in enumerate(row):
            if ch == "#":
                mask.add((x, y))

    # Ombre portée 8-bit exacte (+1,+2) et (+2,+2)
    shadow = QColor(*_snap_rgb565(10, 10, 26), 255)
    for x, y in mask:
        for dx, dy in ((1, 2), (2, 2)):
            nx, ny = x + dx, y + dy
            if (nx, ny) not in mask and 0 <= nx < w and 0 <= ny < h:
                img.setPixelColor(nx, ny, shadow)

    # Dégradé 7 bandes avec tramage damier + reflet spéculaire supérieur
    specular = _snap_rgb565(255, 252, 224)
    for x, y in mask:
        if (x, y - 1) not in mask and y <= 1:
            r, g, b = specular
        else:
            i0, i1, dither = ASTRO_LOGO_ROW_SPEC[max(0, min(19, y))]
            rgb = ASTRO_LOGO_BANDS[i1] if (dither and ((x + y) & 1)) else ASTRO_LOGO_BANDS[i0]
            r, g, b = _snap_rgb565(*rgb)
        img.setPixelColor(x, y, QColor(r, g, b, 255))

    return img


def create_astro_a_icon() -> QIcon:
    """Crée une icône Windows multi-tailles nette (nearest-neighbor) à partir du 'A' AstroGO."""
    src = create_astro_a_image()
    icon = QIcon()
    for size in (16, 24, 32, 48, 64):
        canvas = QPixmap(size, size)
        canvas.fill(Qt.GlobalColor.transparent)
        # Garder les proportions 18:22 dans le carré
        target_h = size
        target_w = max(1, round(size * src.width() / src.height()))
        scaled = QPixmap.fromImage(
            src.scaled(
                QSize(target_w, target_h),
                Qt.AspectRatioMode.KeepAspectRatio,
                Qt.TransformationMode.FastTransformation,
            )
        )
        p = QPainter(canvas)
        p.drawPixmap((size - scaled.width()) // 2, (size - scaled.height()) // 2, scaled)
        p.end()
        icon.addPixmap(canvas)
    return icon


def draw_ui_pixmap(name: str, color: str, size: int = 16) -> QPixmap:
    """Rend une icône vectorielle Fluent HiDPI (2x DPR) sur une grille 16x16."""
    dpr = 2
    pm = QPixmap(size * dpr, size * dpr)
    pm.fill(Qt.GlobalColor.transparent)
    pm.setDevicePixelRatio(float(dpr))

    p = QPainter(pm)
    p.setRenderHint(QPainter.RenderHint.Antialiasing)
    s = size / 16.0
    p.scale(s, s)

    c = QColor(color)
    pen = QPen(c, 1.45, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin)
    p.setPen(pen)
    p.setBrush(Qt.BrushStyle.NoBrush)

    if name == "settings":
        # Engrenage fin Windows 11
        p.drawEllipse(QPointF(8.0, 8.0), 2.3, 2.3)
        gear = QPainterPath()
        r_out, r_in = 6.4, 4.7
        teeth = 8
        for i in range(teeth * 2):
            ang = math.radians(i * (360.0 / (teeth * 2)) - 90.0)
            r = r_out if (i % 2 == 0) else r_in
            a1 = ang - math.radians(7.0 if i % 2 == 0 else 10.0)
            a2 = ang + math.radians(7.0 if i % 2 == 0 else 10.0)
            pt1 = QPointF(8.0 + r * math.cos(a1), 8.0 + r * math.sin(a1))
            pt2 = QPointF(8.0 + r * math.cos(a2), 8.0 + r * math.sin(a2))
            if i == 0:
                gear.moveTo(pt1)
            else:
                gear.lineTo(pt1)
            gear.lineTo(pt2)
        gear.closeSubpath()
        p.drawPath(gear)
    elif name == "chip":
        p.drawRoundedRect(QRectF(4.2, 4.2, 7.6, 7.6), 1.4, 1.4)
        p.drawRect(QRectF(6.5, 6.5, 3.0, 3.0))
        for pos in (6.0, 8.0, 10.0):
            p.drawLine(QPointF(pos, 2.0), QPointF(pos, 4.0))
            p.drawLine(QPointF(pos, 12.0), QPointF(pos, 14.0))
            p.drawLine(QPointF(2.0, pos), QPointF(4.0, pos))
            p.drawLine(QPointF(12.0, pos), QPointF(14.0, pos))
    elif name == "terminal":
        p.drawRoundedRect(QRectF(1.8, 2.8, 12.4, 10.4), 1.8, 1.8)
        p.drawLine(QPointF(4.6, 6.2), QPointF(6.9, 8.0))
        p.drawLine(QPointF(6.9, 8.0), QPointF(4.6, 9.8))
        p.drawLine(QPointF(8.6, 9.8), QPointF(11.4, 9.8))
    elif name == "refresh":
        arc_rect = QRectF(2.6, 2.6, 10.8, 10.8)
        p.drawArc(arc_rect, 45 * 16, 290 * 16)
        p.drawLine(QPointF(11.8, 2.3), QPointF(12.0, 5.2))
        p.drawLine(QPointF(12.0, 5.2), QPointF(9.1, 5.0))
    elif name == "read":
        # Téléchargement / lecture vers bac
        p.drawLine(QPointF(8.0, 2.4), QPointF(8.0, 9.8))
        p.drawLine(QPointF(5.2, 7.2), QPointF(8.0, 10.0))
        p.drawLine(QPointF(10.8, 7.2), QPointF(8.0, 10.0))
        p.drawLine(QPointF(2.6, 10.8), QPointF(2.6, 12.8))
        p.drawLine(QPointF(2.6, 12.8), QPointF(13.4, 12.8))
        p.drawLine(QPointF(13.4, 12.8), QPointF(13.4, 10.8))
    elif name == "upload":
        # Envoi vers la carte
        p.drawLine(QPointF(8.0, 10.0), QPointF(8.0, 2.6))
        p.drawLine(QPointF(5.2, 5.2), QPointF(8.0, 2.4))
        p.drawLine(QPointF(10.8, 5.2), QPointF(8.0, 2.4))
        p.drawLine(QPointF(2.6, 10.8), QPointF(2.6, 12.8))
        p.drawLine(QPointF(2.6, 12.8), QPointF(13.4, 12.8))
        p.drawLine(QPointF(13.4, 12.8), QPointF(13.4, 10.8))
    elif name == "stop":
        p.setBrush(c)
        p.setPen(Qt.PenStyle.NoPen)
        p.drawRoundedRect(QRectF(4.0, 4.0, 8.0, 8.0), 1.6, 1.6)
    elif name == "restart":
        # Symbole power / reset
        arc_rect = QRectF(2.8, 3.0, 10.4, 10.4)
        p.drawArc(arc_rect, 128 * 16, 284 * 16)
        p.drawLine(QPointF(8.0, 1.9), QPointF(8.0, 7.6))
    elif name == "trash":
        p.drawLine(QPointF(2.6, 4.2), QPointF(13.4, 4.2))
        p.drawRoundedRect(QRectF(5.8, 2.0, 4.4, 2.1), 0.7, 0.7)
        p.drawRoundedRect(QRectF(4.0, 4.4, 8.0, 9.2), 1.3, 1.3)
        p.drawLine(QPointF(6.5, 7.0), QPointF(6.5, 11.2))
        p.drawLine(QPointF(9.5, 7.0), QPointF(9.5, 11.2))
    elif name == "copy":
        p.drawRoundedRect(QRectF(5.2, 4.8, 7.8, 8.8), 1.2, 1.2)
        path = QPainterPath()
        path.moveTo(4.6, 10.8)
        path.lineTo(3.4, 10.8)
        path.quadTo(2.4, 10.8, 2.4, 9.8)
        path.lineTo(2.4, 3.2)
        path.quadTo(2.4, 2.2, 3.4, 2.2)
        path.lineTo(9.4, 2.2)
        path.quadTo(10.4, 2.2, 10.4, 3.2)
        path.lineTo(10.4, 4.4)
        p.drawPath(path)
    elif name == "clear":
        p.drawEllipse(QRectF(2.2, 2.2, 11.6, 11.6))
        p.drawLine(QPointF(5.5, 5.5), QPointF(10.5, 10.5))
        p.drawLine(QPointF(10.5, 5.5), QPointF(5.5, 10.5))
    elif name == "check":
        p.drawEllipse(QRectF(2.0, 2.0, 12.0, 12.0))
        p.drawLine(QPointF(5.0, 8.2), QPointF(7.1, 10.3))
        p.drawLine(QPointF(7.1, 10.3), QPointF(11.1, 5.8))
    elif name == "error":
        p.drawEllipse(QRectF(2.0, 2.0, 12.0, 12.0))
        p.drawLine(QPointF(5.5, 5.5), QPointF(10.5, 10.5))
        p.drawLine(QPointF(10.5, 5.5), QPointF(5.5, 10.5))
    elif name == "warning":
        tri = QPainterPath()
        tri.moveTo(8.0, 2.2)
        tri.lineTo(14.0, 13.0)
        tri.lineTo(2.0, 13.0)
        tri.closeSubpath()
        p.drawPath(tri)
        p.drawLine(QPointF(8.0, 6.2), QPointF(8.0, 9.6))
        p.setBrush(c)
        p.setPen(Qt.PenStyle.NoPen)
        p.drawEllipse(QPointF(8.0, 11.4), 0.9, 0.9)

    p.end()
    return pm


def make_ui_icon(name: str, color: str, disabled_color: str | None = None, size: int = 16) -> QIcon:
    """Crée une QIcon vectorielle Net/HiDPI avec états normal et désactivé."""
    icon = QIcon()
    icon.addPixmap(draw_ui_pixmap(name, color, size), QIcon.Mode.Normal)
    if disabled_color:
        icon.addPixmap(draw_ui_pixmap(name, disabled_color, size), QIcon.Mode.Disabled)
    return icon


class WinCheckBox(QCheckBox):
    """QCheckBox avec indicateur vectoriel net dans les thèmes clair et sombre."""

    def __init__(self, text: str = "", parent=None):
        super().__init__(text, parent)
        self._is_dark = False
        self._hovered = False

    def set_theme(self, is_dark: bool) -> None:
        self._is_dark = bool(is_dark)
        self.update()

    def enterEvent(self, event) -> None:
        self._hovered = True
        self.update()
        super().enterEvent(event)

    def leaveEvent(self, event) -> None:
        self._hovered = False
        self.update()
        super().leaveEvent(event)

    def sizeHint(self) -> QSize:
        sh = super().sizeHint()
        if self.objectName() == "appChip":
            return QSize(max(sh.width(), 100), 34)
        return QSize(sh.width() + 2, max(sh.height(), 22))

    def paintEvent(self, _event) -> None:
        pal = get_palette(self._is_dark)
        opt = QStyleOptionButton()
        self.initStyleOption(opt)
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)

        is_chip = self.objectName() == "appChip"
        if is_chip:
            rect = self.rect().adjusted(1, 1, -1, -1)
            bg = QColor(pal["chip_checked_bg"] if self.isChecked() else pal["sub"])
            if self.isChecked():
                bd = QColor(pal["accent"])
            elif self._hovered:
                bd = QColor(pal["border_strong"])
            else:
                bd = QColor(pal["border"])
            p.setBrush(bg)
            p.setPen(QPen(bd, 1.0))
            p.drawRoundedRect(rect, 6, 6)
            pad_left = 10
        else:
            pad_left = 0

        # Boîte de coche 16x16
        box_size = 16
        bx = pad_left
        by = (self.height() - box_size) // 2
        box_rect = self.rect().adjusted(bx, by, 0, 0)
        box_rect.setWidth(box_size)
        box_rect.setHeight(box_size)

        if self.isChecked():
            fill = QColor(pal["accent_hover"] if self._hovered else pal["accent"])
            p.setBrush(fill)
            p.setPen(QPen(fill, 1.0))
            p.drawRoundedRect(box_rect, 4, 4)
            # Coche vectorielle blanche
            check = QPainterPath()
            check.moveTo(bx + 3.8, by + 8.3)
            check.lineTo(bx + 6.8, by + 11.4)
            check.lineTo(bx + 12.2, by + 4.9)
            p.setPen(QPen(QColor("#FFFFFF"), 1.8, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin))
            p.setBrush(Qt.BrushStyle.NoBrush)
            p.drawPath(check)
        else:
            p.setBrush(QColor(pal["input"]))
            bd = QColor(pal["accent"] if self._hovered else pal["border_strong"])
            p.setPen(QPen(bd, 1.3))
            p.drawRoundedRect(box_rect, 4, 4)

        # Texte
        text_x = bx + box_size + 8
        text_rect = self.rect().adjusted(text_x, 0, -8 if is_chip else 0, 0)
        p.setPen(QColor(pal["text"] if self.isEnabled() else pal["btn_dis_txt"]))
        p.drawText(text_rect, Qt.AlignmentFlag.AlignVCenter | Qt.AlignmentFlag.AlignLeft, self.text())
        p.end()


class FlashUsageBar(QWidget):
    """Barre segmentée multicolore indiquant l'usage de la mémoire Flash."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFixedHeight(18)
        self.setMouseTracking(True)
        self._data: dict = {"total_bytes": 16 * 1024 * 1024, "used_bytes": 0, "free_bytes": 16 * 1024 * 1024, "segments": []}
        self._is_dark = True
        self._hit_rects: list[tuple[float, float, str]] = []

    def set_data(self, data: dict, is_dark: bool) -> None:
        self._data = data or {"total_bytes": 16 * 1024 * 1024, "used_bytes": 0, "free_bytes": 16 * 1024 * 1024, "segments": []}
        self._is_dark = bool(is_dark)
        self.update()

    def paintEvent(self, _event) -> None:
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        pal = get_palette(self._is_dark)

        w = float(self.width())
        h = float(self.height())
        self._hit_rects = []

        clip = QPainterPath()
        clip.addRoundedRect(0.0, 0.0, w, h, 5.0, 5.0)
        p.setClipPath(clip)

        # Piste libre
        track_col = QColor("#383838" if self._is_dark else "#E5E5E5")
        p.fillRect(self.rect(), track_col)

        segments = self._data.get("segments") or []
        total = max(1, int(self._data.get("total_bytes") or 1))
        gap = 1.0
        sep_col = QColor(pal["card"])

        if segments:
            # Largeurs brutes + plancher 3 px pour garder les petites partitions visibles
            raw_widths = [max(3.0, (seg["size"] / total) * w) for seg in segments]
            used_sum = sum(raw_widths)
            if used_sum > w:
                scale = w / used_sum
                raw_widths = [rw * scale for rw in raw_widths]

            x = 0.0
            for idx, (seg, seg_w) in enumerate(zip(segments, raw_widths)):
                draw_w = max(1.0, seg_w - (gap if idx < len(segments) - 1 else 0.0))
                p.fillRect(int(round(x)), 0, max(1, int(round(draw_w))), int(h), QColor(seg["color"]))
                if idx < len(segments) - 1:
                    p.fillRect(int(round(x + draw_w)), 0, 1, int(h), sep_col)
                self._hit_rects.append((x, x + seg_w, seg["tooltip"]))
                x += seg_w

            free_bytes = max(0, int(self._data.get("free_bytes") or 0))
            if x < w and free_bytes > 0:
                free_pct = free_bytes * 100.0 / total
                tip = f"Free space — {format_size_human(free_bytes)} ({free_pct:.1f}%)"
                self._hit_rects.append((x, w, tip))
        else:
            self._hit_rects.append((0.0, w, "Flash usage not read — click Refresh"))

        p.setClipping(False)
        p.setPen(QPen(QColor(pal["border"]), 1.0))
        p.setBrush(Qt.BrushStyle.NoBrush)
        p.drawRoundedRect(self.rect().adjusted(0, 0, -1, -1), 5, 5)
        p.end()

    def mouseMoveEvent(self, event) -> None:
        x = event.position().x()
        for x0, x1, tip in self._hit_rects:
            if x0 <= x <= x1:
                QToolTip.showText(event.globalPosition().toPoint(), tip, self)
                return
        QToolTip.hideText()

    def leaveEvent(self, event) -> None:
        QToolTip.hideText()
        super().leaveEvent(event)


class AstroALogoWidget(QWidget):
    def __init__(self, size: int = 36, parent=None):
        super().__init__(parent)
        self.setFixedSize(size, size)
        self._src = create_astro_a_image()

    def paintEvent(self, _event):
        p = QPainter(self)
        s = min(self.width(), self.height())
        th = s
        tw = max(1, round(s * self._src.width() / self._src.height()))
        scaled = self._src.scaled(
            QSize(tw, th),
            Qt.AspectRatioMode.KeepAspectRatio,
            Qt.TransformationMode.FastTransformation,
        )
        p.drawImage((self.width() - scaled.width()) // 2, (self.height() - scaled.height()) // 2, scaled)
        p.end()


# ============================================================================
# Thème Windows 11 (Clair / Sombre automatique)
# ============================================================================

def get_palette(is_dark: bool) -> dict:
    if is_dark:
        return {
            "bg": "#202020",
            "card": "#2B2B2B",
            "sub": "#242424",
            "input": "#1F1F1F",
            "border": "#3A3A3A",
            "border_strong": "#4F4F4F",
            "text": "#FFFFFF",
            "muted": "#A8A8A8",
            "accent": "#0067C0",
            "accent_hover": "#1975C5",
            "accent_pressed": "#005A9E",
            "accent_text": "#60CDFF",
            "ok": "#6CCB5F",
            "ok_bg": "#1F3521",
            "warn": "#FCE100",
            "warn_bg": "#3A3418",
            "err": "#FF99A4",
            "err_bg": "#442726",
            "btn": "#363636",
            "btn_hover": "#424242",
            "btn_border": "#484848",
            "btn_dis_bg": "#2A2A2A",
            "btn_dis_txt": "#6E6E6E",
            "pill_bg": "#323232",
            "chip_checked_bg": "#1B334D",
            "log_text": "#E6E6E6",
        }
    return {
        "bg": "#F3F3F3",
        "card": "#FFFFFF",
        "sub": "#F9F9F9",
        "input": "#FFFFFF",
        "border": "#E2E2E2",
        "border_strong": "#CCCCCC",
        "text": "#1B1B1B",
        "muted": "#606060",
        "accent": "#0067C0",
        "accent_hover": "#1975C5",
        "accent_pressed": "#005A9E",
        "accent_text": "#005FB8",
        "ok": "#0F7B0F",
        "ok_bg": "#DFF6DD",
        "warn": "#9D5D00",
        "warn_bg": "#FFF4CE",
        "err": "#C42B1C",
        "err_bg": "#FDE7E9",
        "btn": "#FBFBFB",
        "btn_hover": "#F0F0F0",
        "btn_border": "#D6D6D6",
        "btn_dis_bg": "#EDEDED",
        "btn_dis_txt": "#9A9A9A",
        "pill_bg": "#EAEAEA",
        "chip_checked_bg": "#EBF3FC",
        "log_text": "#1F1F1F",
    }


def build_windows_qss(is_dark: bool) -> str:
    p = get_palette(is_dark)
    return f"""
* {{
    font-family: {UI_FONT_CSS};
    font-size: 9.5pt;
    color: {p['text']};
}}
QMainWindow, QDialog, QWidget#central {{
    background-color: {p['bg']};
}}
QFrame#card {{
    background-color: {p['card']};
    border: 1px solid {p['border']};
    border-radius: 8px;
}}
QFrame#infoBox {{
    background-color: {p['sub']};
    border: 1px solid {p['border']};
    border-radius: 6px;
}}
QFrame#alertBanner {{
    background-color: {p['warn_bg']};
    border: 1px solid {p['warn']};
    border-radius: 6px;
}}
QLabel {{
    background: transparent;
}}
QLabel#appTitle {{
    font-size: 14pt;
    font-weight: 600;
    color: {p['text']};
}}
QLabel#stepTitle {{
    font-size: 10.5pt;
    font-weight: 600;
    color: {p['text']};
}}
QLabel#stepNum {{
    background-color: {p['accent']};
    color: #FFFFFF;
    font-size: 9.5pt;
    font-weight: 700;
    border-radius: 12px;
    min-width: 24px;
    max-width: 24px;
    min-height: 24px;
    max-height: 24px;
}}
QLabel#verBadge {{
    background-color: {p['pill_bg']};
    border: 1px solid {p['border']};
    border-radius: 10px;
    padding: 2px 9px;
    font-size: 8.2pt;
    font-weight: 600;
    color: {p['muted']};
}}
QLabel#muted {{
    color: {p['muted']};
    font-size: 8.7pt;
}}
QLabel#monoVal {{
    font-family: {MONO_FONT_CSS};
    font-size: 9.3pt;
    font-weight: 600;
    color: {p['text']};
}}
QLabel#monoAccent {{
    font-family: {MONO_FONT_CSS};
    font-size: 9pt;
    font-weight: 600;
    color: {p['accent_text']};
}}
QPushButton {{
    background-color: {p['btn']};
    border: 1px solid {p['btn_border']};
    border-radius: 5px;
    min-height: 30px;
    padding: 0px 12px;
    color: {p['text']};
}}
QPushButton:hover {{
    background-color: {p['btn_hover']};
    border-color: {p['border_strong']};
}}
QPushButton:checked {{
    background-color: {p['chip_checked_bg']};
    border-color: {p['accent']};
    color: {p['accent_text']};
}}
QPushButton:disabled {{
    background-color: {p['btn_dis_bg']};
    border-color: {p['border']};
    color: {p['btn_dis_txt']};
}}
QPushButton#btnPrimary {{
    background-color: {p['accent']};
    border: 1px solid {p['accent']};
    border-radius: 5px;
    min-height: 30px;
    padding: 0px 14px;
    font-size: 9.5pt;
    font-weight: 600;
    color: #FFFFFF;
}}
QPushButton#btnPrimary:hover {{
    background-color: {p['accent_hover']};
    border-color: {p['accent_hover']};
}}
QPushButton#btnPrimary:pressed {{
    background-color: {p['accent_pressed']};
}}
QPushButton#btnPrimary:disabled {{
    background-color: {p['btn_dis_bg']};
    border-color: {p['border']};
    color: {p['btn_dis_txt']};
}}
QPushButton#btnDanger {{
    background-color: {p['err_bg']};
    border: 1px solid {p['err']};
    border-radius: 5px;
    min-height: 30px;
    padding: 0px 12px;
    font-weight: 600;
    color: {p['err']};
}}
QPushButton#btnDanger:disabled {{
    background-color: {p['btn_dis_bg']};
    border-color: {p['border']};
    color: {p['btn_dis_txt']};
}}
QPushButton#btnLink {{
    background-color: transparent;
    border: none;
    min-height: 24px;
    padding: 0px 4px;
    color: {p['accent_text']};
    font-size: 8.8pt;
    font-weight: 600;
    text-align: left;
}}
QPushButton#btnLink:hover {{
    text-decoration: underline;
}}
QPushButton#btnSubtle {{
    background-color: transparent;
    border: 1px solid transparent;
    border-radius: 4px;
    min-height: 24px;
    max-height: 24px;
    padding: 0px 8px;
    font-size: 8.5pt;
    color: {p['accent_text']};
}}
QPushButton#btnSubtle:hover {{
    background-color: {p['btn_hover']};
    border-color: {p['border']};
}}
QLineEdit, QComboBox {{
    background-color: {p['input']};
    border: 1px solid {p['border_strong']};
    border-radius: 5px;
    min-height: 30px;
    padding: 0px 9px;
    color: {p['text']};
    selection-background-color: {p['accent']};
    selection-color: #FFFFFF;
}}
QLineEdit:focus, QComboBox:focus {{
    border: 1px solid {p['accent']};
}}
QLineEdit#serialEdit {{
    font-family: {MONO_FONT_CSS};
    font-size: 10.5pt;
    font-weight: 600;
    min-height: 32px;
    padding: 0px 10px;
}}
QComboBox QAbstractItemView {{
    background-color: {p['card']};
    border: 1px solid {p['border_strong']};
    selection-background-color: {p['accent']};
    selection-color: #FFFFFF;
    outline: 0;
}}
QCheckBox {{
    spacing: 8px;
    background: transparent;
}}
QCheckBox#appChip {{
    background-color: {p['sub']};
    border: 1px solid {p['border']};
    border-radius: 6px;
    padding: 6px 10px;
}}
QCheckBox#appChip:hover {{
    border-color: {p['border_strong']};
}}
QCheckBox#appChip:checked {{
    background-color: {p['chip_checked_bg']};
    border-color: {p['accent']};
    color: {p['text']};
}}
QProgressBar {{
    background-color: {p['sub']};
    border: 1px solid {p['border']};
    border-radius: 4px;
    height: 8px;
    text-align: center;
}}
QProgressBar::chunk {{
    background-color: {p['accent']};
    border-radius: 3px;
}}
QPlainTextEdit {{
    background-color: {p['input']};
    border: 1px solid {p['border']};
    border-radius: 5px;
    font-family: {MONO_FONT_CSS};
    font-size: 8.5pt;
    color: {p['log_text']};
    padding: 6px;
}}
QScrollArea, QWidget#stepsContainer {{
    background: transparent;
    border: none;
}}
QSplitter::handle {{
    background: transparent;
    width: 10px;
}}
QSplitter::handle:hover {{
    background-color: {p['border_strong']};
    border-radius: 2px;
}}
QScrollBar:vertical {{
    background: transparent;
    width: 8px;
    margin: 2px;
}}
QScrollBar::handle:vertical {{
    background: {p['border_strong']};
    min-height: 28px;
    border-radius: 4px;
}}
QScrollBar::handle:vertical:hover {{
    background: {p['accent']};
}}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {{
    height: 0;
}}
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {{
    background: transparent;
}}
QScrollBar:horizontal {{
    background: transparent;
    height: 8px;
    margin: 2px;
}}
QScrollBar::handle:horizontal {{
    background: {p['border_strong']};
    min-width: 28px;
    border-radius: 4px;
}}
QScrollBar::handle:horizontal:hover {{
    background: {p['accent']};
}}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {{
    width: 0;
}}
QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {{
    background: transparent;
}}
"""


# ============================================================================
# Worker QThread (exécution cross-platform ESP-IDF : PowerShell / Bash)
# ============================================================================

class CommandWorker(QThread):
    log_line = Signal(str, str)
    progress = Signal(int)
    finished_run = Signal(bool, dict)

    def __init__(
        self,
        steps: list[tuple[str, list[list[str]]]],
        idf_path: str,
        idf_tools: str,
        cwd: Path,
        dump_path: Path | None = None,
        cleanup_paths: list[Path] | None = None,
    ):
        super().__init__()
        self.steps = steps
        self.idf_path = idf_path
        self.idf_tools = idf_tools
        self.cwd = cwd
        self.dump_path = dump_path
        self.cleanup_paths = list(cleanup_paths or [])
        self._lock = threading.Lock()
        self._proc: subprocess.Popen | None = None
        self._cancelled = False

    @staticmethod
    def _terminate_proc(proc: subprocess.Popen) -> None:
        if proc.poll() is None:
            try:
                if IS_WINDOWS:
                    subprocess.run(
                        ["taskkill", "/F", "/T", "/PID", str(proc.pid)],
                        stdout=subprocess.DEVNULL,
                        stderr=subprocess.DEVNULL,
                        creationflags=subprocess.CREATE_NO_WINDOW,
                        timeout=4,
                    )
                else:
                    os.killpg(os.getpgid(proc.pid), signal.SIGTERM)
                    try:
                        proc.wait(timeout=2)
                    except subprocess.TimeoutExpired:
                        os.killpg(os.getpgid(proc.pid), signal.SIGKILL)
            except Exception:
                pass
            if proc.poll() is None:
                try:
                    proc.kill()
                except Exception:
                    pass
        try:
            if proc.stdout is not None:
                proc.stdout.close()
        except Exception:
            pass

    def cancel(self) -> None:
        with self._lock:
            self._cancelled = True
            proc = self._proc
        if proc is not None and proc.poll() is None:
            threading.Thread(target=self._terminate_proc, args=(proc,), daemon=True).start()

    @property
    def cancelled(self) -> bool:
        with self._lock:
            return self._cancelled

    @staticmethod
    def _expand_token(tok: str, windows: bool) -> str:
        if windows:
            if tok == "$PYTHON":
                return "python"
            if tok == "$ESPTOOL":
                return '"$env:IDF_PATH\\components\\esptool_py\\esptool\\esptool.py"'
            if tok == "$NVS_TOOL":
                return '"$env:IDF_PATH\\components\\nvs_flash\\nvs_partition_tool\\nvs_tool.py"'
            return ps_quote(tok)
        if tok == "$PYTHON":
            return "python3"
        if tok == "$ESPTOOL":
            return '"$IDF_PATH/components/esptool_py/esptool/esptool.py"'
        if tok == "$NVS_TOOL":
            return '"$IDF_PATH/components/nvs_flash/nvs_partition_tool/nvs_tool.py"'
        return shlex.quote(tok)

    @classmethod
    def build_shell_command(
        cls,
        commands: list[list[str]],
        idf_path: str,
        idf_tools: str,
        cwd: Path,
        windows: bool = IS_WINDOWS,
    ) -> list[str]:
        base_idf = Path(idf_path or detect_default_idf_path()).expanduser()
        tools = str(Path(idf_tools or detect_default_idf_tools_path()).expanduser())
        if windows:
            export_ps1 = str(base_idf / "export.ps1")
            rendered = []
            for argv in commands:
                parts = [cls._expand_token(t, True) for t in argv]
                if parts:
                    rendered.append("& " + " ".join(parts))
            chain = rendered[0] if rendered else ""
            for nxt in rendered[1:]:
                chain = f"{chain}; if ($LASTEXITCODE -eq 0) {{ {nxt} }}"
            ps_script = (
                "[Console]::OutputEncoding = [System.Text.Encoding]::UTF8; "
                "$env:PYTHONUNBUFFERED = '1'; "
                f"$env:IDF_TOOLS_PATH = {ps_quote(tools)}; "
                f". {ps_quote(export_ps1)} | Out-Null; "
                f"Set-Location {ps_quote(str(cwd))}; "
                f"{chain}"
            )
            return ["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", ps_script]

        export_sh = str(base_idf / "export.sh")
        rendered = [
            " ".join(cls._expand_token(t, False) for t in argv)
            for argv in commands if argv
        ]
        chain = " && ".join(rendered)
        sh_script = (
            "export PYTHONUNBUFFERED=1; "
            f"export IDF_TOOLS_PATH={shlex.quote(tools)}; "
            f". {shlex.quote(export_sh)} >/dev/null 2>&1 || . {shlex.quote(export_sh)} >/dev/null; "
            f"cd {shlex.quote(str(cwd))} && "
            f"{chain}"
        )
        shell_bin = shutil.which("bash") or "/bin/sh"
        return [shell_bin, "-c", sh_script]

    def run(self) -> None:
        result = {
            "mac": "",
            "chip": "",
            "flash_size_mb": 0,
            "nvs_serial": "",
            "nvs_lang": None,
            "dump": {},
            "cancelled": False,
        }
        ok = True
        popen_kwargs: dict = {}
        if IS_WINDOWS:
            popen_kwargs["creationflags"] = subprocess.CREATE_NO_WINDOW
        else:
            popen_kwargs["start_new_session"] = True

        try:
            for label, commands in self.steps:
                if self._cancelled:
                    ok = False
                    break
                self.log_line.emit(f"=== {label} ===", "cmd")
                cmd_argv = self.build_shell_command(commands, self.idf_path, self.idf_tools, self.cwd)
                try:
                    proc = subprocess.Popen(
                        cmd_argv,
                        stdin=subprocess.DEVNULL,
                        stdout=subprocess.PIPE,
                        stderr=subprocess.STDOUT,
                        text=True,
                        encoding="utf-8",
                        errors="replace",
                        cwd=str(self.cwd),
                        **popen_kwargs,
                    )
                    with self._lock:
                        self._proc = proc
                        already_cancelled = self._cancelled
                    if already_cancelled:
                        self._terminate_proc(proc)
                        ok = False
                        break
                    assert proc.stdout is not None
                    perm_hint_shown = False
                    for raw in proc.stdout:
                        if self.cancelled:
                            break
                        s = raw.rstrip("\r\n")
                        if not s:
                            continue
                        m_mac = MAC_RE.search(s)
                        if m_mac:
                            result["mac"] = m_mac.group(1).lower()
                        m_chip = CHIP_RE.search(s)
                        if m_chip:
                            result["chip"] = m_chip.group(1).strip()
                        m_fs = FLASH_SIZE_RE.search(s)
                        if m_fs:
                            result["flash_size_mb"] = int(m_fs.group(1))
                        parsed_sn = parse_nvs_serial_line(s)
                        if parsed_sn:
                            result["nvs_serial"] = parsed_sn
                        m_lang = NVS_LANG_LINE_RE.search(s)
                        if m_lang:
                            result["nvs_lang"] = int(m_lang.group(1))

                        m_ninja = NINJA_RE.search(s)
                        if m_ninja:
                            cur, tot = int(m_ninja.group(1)), int(m_ninja.group(2))
                            if tot > 0:
                                self.progress.emit(int((cur * 100) / tot))
                        else:
                            m_pct = PCT_RE.search(s)
                            if m_pct and ("Writing at" in s or "Reading" in s):
                                self.progress.emit(int(m_pct.group(1)))

                        low = s.lower()
                        if "error:" in low or "fatal error" in low or "task failed" in low or "traceback" in low:
                            level = "err"
                        elif "warning:" in low or low.startswith("w ("):
                            level = "warn"
                        elif "hash of data verified" in low or "all done!" in low or "binary size" in low:
                            level = "ok"
                        else:
                            level = "plain"
                        self.log_line.emit(s, level)
                        if IS_LINUX and not perm_hint_shown and ("permission denied" in low or "permissionerror" in low):
                            perm_hint_shown = True
                            self.log_line.emit(
                                "Linux tip: add your user to dialout/uucp (e.g. sudo usermod -aG dialout $USER), then log out and back in.",
                                "warn",
                            )

                    rc = proc.wait()
                    with self._lock:
                        self._proc = None
                    if self.cancelled:
                        ok = False
                        break
                    if rc != 0:
                        self.log_line.emit(f"Failed (exit code {rc}): {label}", "err")
                        ok = False
                        break
                except Exception as exc:
                    with self._lock:
                        self._proc = None
                    if not self.cancelled:
                        self.log_line.emit(f"Execution error: {exc}", "err")
                    ok = False
                    break

            if ok and self.dump_path and self.dump_path.exists():
                try:
                    raw_dump = self.dump_path.read_bytes()
                    result["dump"] = parse_board_dump(raw_dump, DUMP_START_ADDR)
                except OSError as exc:
                    self.log_line.emit(f"Unable to read flash dump: {exc}", "warn")
        finally:
            result["cancelled"] = self._cancelled
            for path in self.cleanup_paths:
                try:
                    path.unlink(missing_ok=True)
                except OSError:
                    pass

        self.finished_run.emit(ok, result)


# ============================================================================
# Dialogues : Config carte (si connecté) & Paramètres locaux
# ============================================================================

class BoardConfigDialog(QDialog):
    def __init__(self, win: "AstroFlasherWindow"):
        super().__init__(win)
        self.win = win
        self.setWindowTitle("Board Configuration")
        self.setMinimumWidth(480)
        self.setModal(False)
        screen = win.screen() or QGuiApplication.primaryScreen()
        if screen is not None:
            avail = screen.availableGeometry()
            self.setMaximumSize(int(avail.width() * 0.90), int(avail.height() * 0.90))

        lay = QVBoxLayout(self)
        lay.setContentsMargins(16, 16, 16, 16)
        lay.setSpacing(11)

        # Board info block
        card_info = QFrame()
        card_info.setObjectName("card")
        fl = QFormLayout(card_info)
        fl.setContentsMargins(14, 12, 14, 12)
        fl.setHorizontalSpacing(14)
        fl.setVerticalSpacing(5)

        self.lbl_port = self._make_val(mono=True)
        self.lbl_chip = self._make_val()
        self.lbl_mac = self._make_val(mono=True)
        self.lbl_esp_sn = self._make_val(mono=True)
        self.lbl_nvs_lang = self._make_val()
        self.lbl_fw = self._make_val()
        self.lbl_idf = self._make_val()

        fl.addRow("Port:", self.lbl_port)
        fl.addRow("Chip:", self.lbl_chip)
        fl.addRow("MAC Address:", self.lbl_mac)
        fl.addRow("Board SN (ESP):", self.lbl_esp_sn)
        fl.addRow("NVS Language:", self.lbl_nvs_lang)
        fl.addRow("Firmware:", self.lbl_fw)
        fl.addRow("Build / IDF:", self.lbl_idf)
        lay.addWidget(card_info)

        # Flash usage block (segmented color bar + legend)
        card_flash = QFrame()
        card_flash.setObjectName("card")
        fll = QVBoxLayout(card_flash)
        fll.setContentsMargins(14, 11, 14, 11)
        fll.setSpacing(8)

        fh = QHBoxLayout()
        t_fl = QLabel("Flash Usage")
        t_fl.setObjectName("stepTitle")
        self.lbl_flash_summary = QLabel("—")
        self.lbl_flash_summary.setObjectName("muted")
        fh.addWidget(t_fl)
        fh.addStretch()
        fh.addWidget(self.lbl_flash_summary)
        fll.addLayout(fh)

        self.flash_bar = FlashUsageBar()
        fll.addWidget(self.flash_bar)

        self.legend_grid = QGridLayout()
        self.legend_grid.setHorizontalSpacing(12)
        self.legend_grid.setVerticalSpacing(4)
        fll.addLayout(self.legend_grid)
        lay.addWidget(card_flash)

        # PCB SN (NVS) editor block
        card_sn = QFrame()
        card_sn.setObjectName("card")
        sl = QVBoxLayout(card_sn)
        sl.setContentsMargins(14, 11, 14, 11)
        sl.setSpacing(8)
        t_sn = QLabel("Edit PCB SN (NVS)")
        t_sn.setObjectName("stepTitle")
        sl.addWidget(t_sn)

        row_sn = QHBoxLayout()
        row_sn.setSpacing(8)
        self.edit_sn = QLineEdit()
        self.edit_sn.setObjectName("serialEdit")
        self.edit_sn.setFixedHeight(34)
        self.edit_sn.setPlaceholderText("e.g. RGC001")
        self.edit_sn.textChanged.connect(self._update_preview)
        self.btn_write_sn = QPushButton("Write SN only")
        self.btn_write_sn.setObjectName("btnPrimary")
        self.btn_write_sn.setFixedHeight(34)
        self.btn_write_sn.clicked.connect(self._on_write_sn)
        row_sn.addWidget(self.edit_sn, 1)
        row_sn.addWidget(self.btn_write_sn)
        sl.addLayout(row_sn)

        self.lbl_sn_preview = QLabel("")
        self.lbl_sn_preview.setObjectName("muted")
        self.lbl_sn_preview.setWordWrap(True)
        sl.addWidget(self.lbl_sn_preview)
        lay.addWidget(card_sn)

        # Actions (row 1: maintenance + isolated erase; row 2: cancel / close)
        act1 = QHBoxLayout()
        act1.setSpacing(8)
        self.btn_refresh = QPushButton("Refresh (Read)")
        self.btn_refresh.setFixedHeight(32)
        self.btn_refresh.clicked.connect(self.win._action_read_board)
        self.btn_reset = QPushButton("Restart")
        self.btn_reset.setFixedHeight(32)
        self.btn_reset.clicked.connect(self.win._action_reset_board)
        self.btn_erase = QPushButton("Erase Flash && SPIFFS")
        self.btn_erase.setObjectName("btnDanger")
        self.btn_erase.setFixedHeight(32)
        self.btn_erase.setToolTip("Completely erases the flash chip: firmware, partitions, NVS, and SPIFFS")
        self.btn_erase.clicked.connect(self.win._action_erase_flash)
        act1.addWidget(self.btn_refresh)
        act1.addWidget(self.btn_reset)
        act1.addStretch()
        act1.addWidget(self.btn_erase)
        lay.addLayout(act1)

        act2 = QHBoxLayout()
        act2.setSpacing(8)
        self.btn_cancel_task = QPushButton("Cancel task")
        self.btn_cancel_task.setObjectName("btnDanger")
        self.btn_cancel_task.setFixedHeight(32)
        self.btn_cancel_task.setVisible(False)
        self.btn_cancel_task.clicked.connect(self.win._stop_worker)
        act2.addWidget(self.btn_cancel_task)
        act2.addStretch()
        btn_close = QPushButton("Close")
        btn_close.setFixedHeight(32)
        btn_close.clicked.connect(self.close)
        act2.addWidget(btn_close)
        lay.addLayout(act2)

        self.refresh_from_state()

    def _make_val(self, mono: bool = False, wrap: bool = False) -> QLabel:
        lbl = QLabel("—")
        if mono:
            lbl.setObjectName("monoVal")
        lbl.setWordWrap(wrap)
        lbl.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        return lbl

    def _clear_legend(self) -> None:
        while self.legend_grid.count():
            item = self.legend_grid.takeAt(0)
            w = item.widget()
            if w is not None:
                w.deleteLater()

    def _populate_legend(self, usage: dict) -> None:
        self._clear_legend()
        pal = get_palette(self.win.is_dark)
        items: list[tuple[str, str]] = [
            (seg["color"], f"{seg['label']} ({format_size_human(seg['size'])})")
            for seg in (usage.get("segments") or [])
        ]
        if not items:
            txt = (
                "Flash memory is empty — run \"First initialization\"."
                if self.win.board_state.get("is_blank")
                else "Read the board to display the partition layout."
            )
            lbl = QLabel(txt)
            lbl.setStyleSheet(f"color: {pal['muted']}; font-size: 8.3pt;")
            self.legend_grid.addWidget(lbl, 0, 0, 1, 3)
            return

        free_bytes = max(0, int(usage.get("free_bytes") or 0))
        free_col = "#525252" if self.win.is_dark else "#D4D4D4"
        items.append((free_col, f"Free ({format_size_human(free_bytes)})"))

        cols = 3
        for idx, (color, text) in enumerate(items):
            cell = QWidget()
            cl = QHBoxLayout(cell)
            cl.setContentsMargins(0, 0, 0, 0)
            cl.setSpacing(5)
            dot = QLabel()
            dot.setFixedSize(9, 9)
            dot.setStyleSheet(f"background-color: {color}; border-radius: 4px;")
            lbl = QLabel(text)
            lbl.setStyleSheet(f"color: {pal['muted']}; font-size: 8.2pt;")
            cl.addWidget(dot)
            cl.addWidget(lbl)
            cl.addStretch()
            self.legend_grid.addWidget(cell, idx // cols, idx % cols)

    def refresh_from_state(self) -> None:
        port = self.win._selected_port_info()
        state = self.win.board_state
        busy = self.win._is_busy()
        connected = port is not None

        self.lbl_port.setText(port["device"] if port else "—")
        self.lbl_chip.setText(state.get("chip") or ("ESP32-S3" if (port and port["is_esp"]) else "—"))
        mac = state.get("mac") or (port["mac"] if port else "")
        esp_sn = format_esp_sn(mac) or (port["esp_sn"] if port else "")
        self.lbl_mac.setText(mac or "—")
        self.lbl_esp_sn.setText(esp_sn or "—")
        nvs_lang_id = state.get("nvs_lang")
        if nvs_lang_id is not None:
            self.lbl_nvs_lang.setText(self.win.lang_display_for_id(int(nvs_lang_id)))
        else:
            self.lbl_nvs_lang.setText("Default / Not set")

        dump = state.get("dump") or {}
        is_blank = bool(state.get("is_blank"))
        if is_blank:
            self.lbl_fw.setText("Blank board (first initialization)")
            self.lbl_idf.setText("—")
        elif dump.get("app_version") or dump.get("app_name"):
            fw_name = dump.get("app_name") or "firmware"
            fw_ver = dump.get("app_version") or "?"
            self.lbl_fw.setText(f"{fw_name} — {fw_ver}")
            parts_meta = []
            if dump.get("app_date"):
                parts_meta.append(f"{dump['app_date']} {dump.get('app_time', '')}".strip())
            if dump.get("idf_ver"):
                parts_meta.append(f"IDF {dump['idf_ver']}")
            self.lbl_idf.setText(" • ".join(parts_meta) if parts_meta else "—")
        else:
            self.lbl_fw.setText("Not read — click Refresh")
            self.lbl_idf.setText("—")

        parts = dump.get("partitions") or []
        usage = build_flash_segments(parts, int(state.get("flash_size_mb") or 0))
        self.flash_bar.set_data(usage, self.win.is_dark)
        if is_blank:
            self.lbl_flash_summary.setText("Blank board (0% used)")
        elif parts:
            self.lbl_flash_summary.setText(
                f"{format_size_human(usage['used_bytes'])} / {format_size_human(usage['total_bytes'])} ({round(usage['used_pct'])}%)"
            )
        else:
            self.lbl_flash_summary.setText("Not read — click Refresh")
        self._populate_legend(usage)

        if not self.edit_sn.hasFocus():
            current_sn = state.get("nvs_serial") or self.win.edit_serial.text().strip()
            self.edit_sn.blockSignals(True)
            self.edit_sn.setText(current_sn)
            self.edit_sn.blockSignals(False)

        self.btn_refresh.setEnabled(connected and not busy)
        self.btn_reset.setEnabled(connected and not busy)
        self.btn_erase.setEnabled(connected and not busy)
        self.btn_cancel_task.setVisible(busy)
        self.btn_cancel_task.setEnabled(busy and not self.win._is_cancelling())
        self._update_preview()

    def _update_preview(self) -> None:
        sn = self.edit_sn.text().strip()
        port = self.win._selected_port_info()
        esp_sn = format_esp_sn(self.win.board_state.get("mac", "")) or (port["esp_sn"] if port else "")
        pal = get_palette(self.win.is_dark)
        connected = port is not None
        busy = self.win._is_busy()

        if not sn:
            self.lbl_sn_preview.setText("Enter a PCB SN (e.g. RGC001) to write it to the NVS partition.")
            self.lbl_sn_preview.setStyleSheet(f"color: {pal['muted']};")
            self.edit_sn.setStyleSheet("")
            self.btn_write_sn.setEnabled(False)
        elif not validate_serial(sn):
            self.lbl_sn_preview.setText("Invalid format (1–31 chars: A-Z, a-z, 0-9, '.', '_', '-').")
            self.lbl_sn_preview.setStyleSheet(f"color: {pal['err']}; font-weight: 600;")
            self.edit_sn.setStyleSheet(f"border: 1px solid {pal['err']};")
            self.btn_write_sn.setEnabled(False)
        else:
            full = make_full_serial(sn, esp_sn) if esp_sn else f"{sn}-<ESP_SN>"
            self.lbl_sn_preview.setText(f"Full SN: {full}")
            self.lbl_sn_preview.setStyleSheet(f"color: {pal['accent_text']}; font-family: {MONO_FONT_CSS};")
            self.edit_sn.setStyleSheet("")
            self.btn_write_sn.setEnabled(connected and not busy)
        self._refresh_icons()

    def _refresh_icons(self) -> None:
        pal = get_palette(self.win.is_dark)
        self.btn_refresh.setIcon(make_ui_icon("refresh", pal["text"], pal["btn_dis_txt"], 15))
        self.btn_refresh.setIconSize(QSize(15, 15))
        self.btn_reset.setIcon(make_ui_icon("restart", pal["text"], pal["btn_dis_txt"], 15))
        self.btn_reset.setIconSize(QSize(15, 15))
        self.btn_erase.setIcon(make_ui_icon("trash", pal["err"], pal["btn_dis_txt"], 15))
        self.btn_erase.setIconSize(QSize(15, 15))
        self.btn_write_sn.setIcon(make_ui_icon("check", "#FFFFFF", pal["btn_dis_txt"], 15))
        self.btn_write_sn.setIconSize(QSize(15, 15))
        self.btn_cancel_task.setIcon(make_ui_icon("stop", pal["err"], pal["btn_dis_txt"], 14))
        self.btn_cancel_task.setIconSize(QSize(14, 14))

    def _on_write_sn(self) -> None:
        sn = self.edit_sn.text().strip()
        if not validate_serial(sn):
            return
        self.win.edit_serial.setText(sn)
        self.win._action_set_serial(sn)


class SettingsDialog(QDialog):
    def __init__(self, win: "AstroFlasherWindow"):
        super().__init__(win)
        self.win = win
        self.setWindowTitle("Settings")
        self.setMinimumWidth(510)
        self.setModal(True)
        screen = win.screen() or QGuiApplication.primaryScreen()
        if screen is not None:
            avail = screen.availableGeometry()
            self.setMaximumSize(int(avail.width() * 0.90), int(avail.height() * 0.90))

        lay = QVBoxLayout(self)
        lay.setContentsMargins(16, 16, 16, 16)
        lay.setSpacing(12)

        card = QFrame()
        card.setObjectName("card")
        grid = QGridLayout(card)
        grid.setContentsMargins(14, 14, 14, 14)
        grid.setHorizontalSpacing(10)
        grid.setVerticalSpacing(10)

        grid.addWidget(QLabel("Firmware version (VERSION):"), 0, 0)
        self.edit_version = QLineEdit(read_version_file())
        self.edit_version.setFixedHeight(32)
        grid.addWidget(self.edit_version, 0, 1, 1, 2)

        grid.addWidget(QLabel("Target:"), 1, 0)
        self.cb_target = QComboBox()
        self.cb_target.setFixedHeight(32)
        self.cb_target.addItems(list_targets())
        self.cb_target.setCurrentText(win.cfg.get("last_target", "astro-go"))
        grid.addWidget(self.cb_target, 1, 1, 1, 2)

        grid.addWidget(QLabel("Baud rate:"), 2, 0)
        self.cb_baud = QComboBox()
        self.cb_baud.setFixedHeight(32)
        self.cb_baud.addItems(BAUD_RATES)
        self.cb_baud.setCurrentText(win.cfg.get("last_baud", "921600"))
        grid.addWidget(self.cb_baud, 2, 1, 1, 2)

        grid.addWidget(QLabel("IDF_PATH:"), 3, 0)
        self.edit_idf_path = QLineEdit(win.cfg.get("idf_path", detect_default_idf_path()))
        self.edit_idf_path.setFixedHeight(32)
        self.edit_idf_path.setCursorPosition(0)
        self.edit_idf_path.textChanged.connect(self._update_idf_check)
        b_p1 = QPushButton("Browse…")
        b_p1.setFixedHeight(32)
        b_p1.clicked.connect(lambda: self._browse(self.edit_idf_path))
        grid.addWidget(self.edit_idf_path, 3, 1)
        grid.addWidget(b_p1, 3, 2)

        grid.addWidget(QLabel("IDF_TOOLS_PATH:"), 4, 0)
        self.edit_idf_tools = QLineEdit(win.cfg.get("idf_tools_path", detect_default_idf_tools_path()))
        self.edit_idf_tools.setFixedHeight(32)
        self.edit_idf_tools.setCursorPosition(0)
        b_p2 = QPushButton("Browse…")
        b_p2.setFixedHeight(32)
        b_p2.clicked.connect(lambda: self._browse(self.edit_idf_tools))
        grid.addWidget(self.edit_idf_tools, 4, 1)
        grid.addWidget(b_p2, 4, 2)

        idf_row = QHBoxLayout()
        idf_row.setSpacing(6)
        self.lbl_idf_icon = QLabel()
        self.lbl_idf_icon.setFixedSize(16, 16)
        self.lbl_idf_status = QLabel("")
        self.lbl_idf_status.setWordWrap(True)
        idf_row.addWidget(self.lbl_idf_icon)
        idf_row.addWidget(self.lbl_idf_status, 1)
        grid.addLayout(idf_row, 5, 0, 1, 3)

        grid.setColumnStretch(1, 1)
        lay.addWidget(card)

        btns = QHBoxLayout()
        btns.setSpacing(8)
        btns.addStretch()
        b_cancel = QPushButton("Cancel")
        b_cancel.setFixedHeight(32)
        b_cancel.clicked.connect(self.reject)
        b_save = QPushButton("Save")
        b_save.setObjectName("btnPrimary")
        b_save.setFixedHeight(32)
        b_save.clicked.connect(self._save)
        btns.addWidget(b_cancel)
        btns.addWidget(b_save)
        lay.addLayout(btns)

        self._update_idf_check()

    def _browse(self, edit: QLineEdit) -> None:
        d = QFileDialog.getExistingDirectory(self, "Choose a folder", edit.text() or str(ROOT_DIR))
        if d:
            edit.setText(d)

    def _update_idf_check(self) -> None:
        pal = get_palette(self.win.is_dark)
        exp = idf_export_script(self.edit_idf_path.text().strip())
        if exp.exists():
            self.lbl_idf_icon.setPixmap(draw_ui_pixmap("check", pal["ok"], 15))
            self.lbl_idf_status.setText(f"{exp.name} found ({exp})")
            self.lbl_idf_status.setStyleSheet(f"color: {pal['ok']}; font-weight: 600;")
        else:
            self.lbl_idf_icon.setPixmap(draw_ui_pixmap("error", pal["err"], 15))
            self.lbl_idf_status.setText(f"{exp.name} not found ({exp})")
            self.lbl_idf_status.setStyleSheet(f"color: {pal['err']}; font-weight: 600;")

    def _save(self) -> None:
        ver = self.edit_version.text().strip()
        if not ver or any(ch in ver for ch in " \t\r\n/\\"):
            QMessageBox.warning(self, "Invalid version", "Enter a version without spaces or slashes (e.g. 1.1.0).")
            return
        try:
            write_version_file(ver)
        except OSError as exc:
            QMessageBox.warning(self, "Error", f"Unable to write VERSION: {exc}")
            return
        self.win.cfg["last_target"] = self.cb_target.currentText()
        self.win.cfg["last_baud"] = self.cb_baud.currentText()
        self.win.cfg["idf_path"] = self.edit_idf_path.text().strip()
        self.win.cfg["idf_tools_path"] = self.edit_idf_tools.text().strip()
        save_config(self.win.cfg)
        self.accept()


# ============================================================================
# Fenêtre principale AstroFlasherWindow
# ============================================================================

class AstroFlasherWindow(QMainWindow):
    def __init__(self):
        super().__init__()
        self.setWindowTitle("astro-go flasher")
        self.setWindowIcon(create_astro_a_icon())
        self.setMinimumSize(760, 480)

        self.cfg = load_config()
        self.fw_languages: list[tuple[str, int, str]] = detect_firmware_languages()
        self.ports: list[dict] = []
        self._last_ports_sig: list[tuple[str, str, bool]] = []
        self.board_state: dict = {
            "port": "",
            "mac": "",
            "chip": "",
            "flash_size_mb": 0,
            "nvs_serial": "",
            "nvs_lang": None,
            "dump": {},
            "read_done": False,
            "is_blank": False,
        }
        self._last_virgin_primary: bool | None = None
        self.cmd_worker: CommandWorker | None = None
        self._current_on_done = None
        self._cfg_dialog: BoardConfigDialog | None = None
        self.app_checks: dict[str, WinCheckBox] = {}
        self.themed_checks: list[WinCheckBox] = []
        self._log_entries: list[tuple[str, str]] = []
        self.is_dark = self._detect_system_dark()

        self._build_ui()
        self._apply_theme(self.is_dark)
        self._fit_to_screen()

        QGuiApplication.styleHints().colorSchemeChanged.connect(self._on_system_theme_changed)

        self._refresh_ports(force=True)
        self._refresh_env_banner()
        self._refresh_version_badge()
        self._update_all_states()

        self._port_timer = QTimer(self)
        self._port_timer.setInterval(2500)
        self._port_timer.timeout.connect(self._poll_ports)
        self._port_timer.start()

    # ------------------------------------------------------------------
    # Thème
    # ------------------------------------------------------------------

    @staticmethod
    def _detect_system_dark() -> bool:
        try:
            return QGuiApplication.styleHints().colorScheme() == Qt.ColorScheme.Dark
        except Exception:
            return False

    def _on_system_theme_changed(self, scheme) -> None:
        self._apply_theme(scheme == Qt.ColorScheme.Dark)

    def _apply_theme(self, is_dark: bool) -> None:
        self.is_dark = bool(is_dark)
        self.setStyleSheet(build_windows_qss(self.is_dark))
        for cb in self.themed_checks:
            cb.set_theme(self.is_dark)
        if hasattr(self, "txt_log") and self._log_entries:
            self._rerender_logs()
        self._refresh_icons()
        self._refresh_env_banner()
        set_windows_titlebar_theme(int(self.winId()), self.is_dark)
        if self._cfg_dialog is not None:
            set_windows_titlebar_theme(int(self._cfg_dialog.winId()), self.is_dark)
            self._cfg_dialog.refresh_from_state()
        self._update_all_states()

    # ------------------------------------------------------------------
    # Construction de l'UI (3 étapes ultra-simples)
    # ------------------------------------------------------------------

    def _fit_to_screen(self) -> None:
        screen = self.screen() or QGuiApplication.primaryScreen()
        if screen is not None:
            avail = screen.availableGeometry()
        else:
            from PySide6.QtCore import QRect
            avail = QRect(0, 0, 1280, 720)

        max_w = max(320, avail.width() - 20)
        max_h = max(320, avail.height() - 20)
        min_w = min(760, max_w)
        min_h = min(480, max_h)
        self.setMinimumSize(min_w, min_h)

        w = max(min_w, min(1020, int(avail.width() * 0.90), max_w))
        h = max(min_h, min(680, int(avail.height() * 0.88), max_h))
        self.resize(w, h)
        self.move(
            avail.x() + (avail.width() - w) // 2,
            avail.y() + (avail.height() - h) // 2,
        )
        left_w = max(480, int(w * 0.58))
        self.splitter.setSizes([left_w, max(240, w - left_w - 42)])

    def _build_ui(self) -> None:
        central = QWidget()
        central.setObjectName("central")
        self.setCentralWidget(central)
        root = QVBoxLayout(central)
        root.setContentsMargins(16, 12, 16, 14)
        root.setSpacing(10)

        root.addLayout(self._build_header())
        root.addWidget(self._build_alert_banner())

        self.splitter = QSplitter(Qt.Orientation.Horizontal)
        self.splitter.setChildrenCollapsible(False)
        self.splitter.setHandleWidth(10)

        # Côté gauche : 3 étapes dans une QScrollArea sans bordure
        steps_container = QWidget()
        steps_container.setObjectName("stepsContainer")
        steps_lay = QVBoxLayout(steps_container)
        steps_lay.setContentsMargins(0, 0, 2, 0)
        steps_lay.setSpacing(8)
        steps_lay.addWidget(self._build_step1_card())
        steps_lay.addWidget(self._build_step2_card())
        steps_lay.addWidget(self._build_step3_card())
        steps_lay.addStretch(1)

        self.steps_scroll = QScrollArea()
        self.steps_scroll.setFrameShape(QFrame.Shape.NoFrame)
        self.steps_scroll.setWidgetResizable(True)
        self.steps_scroll.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAsNeeded)
        self.steps_scroll.setVerticalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAsNeeded)
        self.steps_scroll.setMinimumWidth(470)
        self.steps_scroll.setWidget(steps_container)

        # Côté droit : panneau Logs dédié
        self.logs_card = self._build_logs_card()

        self.splitter.addWidget(self.steps_scroll)
        self.splitter.addWidget(self.logs_card)
        self.splitter.setStretchFactor(0, 3)
        self.splitter.setStretchFactor(1, 2)

        root.addWidget(self.splitter, 1)

    def lang_display_for_id(self, lang_id: int) -> str:
        for code, lid, name in self.fw_languages:
            if lid == lang_id:
                return f"{name} ({code})"
        return f"ID {lang_id}"

    def _selected_lang_code(self) -> str:
        if not hasattr(self, "cb_lang"):
            return ""
        data = self.cb_lang.currentData()
        return str(data or "").strip()

    def _selected_lang_name(self) -> str:
        code = self._selected_lang_code()
        for c, _lid, name in self.fw_languages:
            if c == code:
                return name
        return ""

    def _on_lang_changed(self, _idx: int) -> None:
        code = self._selected_lang_code()
        if code != self.cfg.get("last_lang", ""):
            self.cfg["last_lang"] = code
            save_config(self.cfg)
        self._update_all_states()

    def _build_header(self) -> QHBoxLayout:
        hdr = QHBoxLayout()
        hdr.setSpacing(10)

        hdr.addWidget(AstroALogoWidget(34))

        title_col = QVBoxLayout()
        title_col.setSpacing(1)
        title_row = QHBoxLayout()
        title_row.setSpacing(8)
        lbl_title = QLabel("astro-go flasher")
        lbl_title.setObjectName("appTitle")
        self.lbl_ver_badge = QLabel("")
        self.lbl_ver_badge.setObjectName("verBadge")
        title_row.addWidget(lbl_title)
        title_row.addWidget(self.lbl_ver_badge)
        title_row.addStretch()
        title_col.addLayout(title_row)
        hdr.addLayout(title_col, 1)

        self.btn_hdr_cancel = QPushButton("Cancel")
        self.btn_hdr_cancel.setObjectName("btnDanger")
        self.btn_hdr_cancel.setFixedHeight(32)
        self.btn_hdr_cancel.setVisible(False)
        self.btn_hdr_cancel.setToolTip("Cancel the running task")
        self.btn_hdr_cancel.clicked.connect(self._stop_worker)
        hdr.addWidget(self.btn_hdr_cancel)

        self.btn_toggle_logs = QPushButton("Logs")
        self.btn_toggle_logs.setCheckable(True)
        self.btn_toggle_logs.setChecked(True)
        self.btn_toggle_logs.setFixedHeight(32)
        self.btn_toggle_logs.setToolTip("Show or hide the Logs panel")
        self.btn_toggle_logs.toggled.connect(self._set_logs_visible)
        hdr.addWidget(self.btn_toggle_logs)

        self.btn_board_cfg = QPushButton("Board Config")
        self.btn_board_cfg.setFixedHeight(32)
        self.btn_board_cfg.setToolTip("Connect a board to access its configuration")
        self.btn_board_cfg.setEnabled(False)
        self.btn_board_cfg.clicked.connect(self._open_board_config)
        hdr.addWidget(self.btn_board_cfg)

        self.btn_settings = QPushButton("Settings")
        self.btn_settings.setFixedHeight(32)
        self.btn_settings.clicked.connect(self._open_settings)
        hdr.addWidget(self.btn_settings)

        return hdr

    def _build_alert_banner(self) -> QFrame:
        self.banner_env = QFrame()
        self.banner_env.setObjectName("alertBanner")
        bl = QHBoxLayout(self.banner_env)
        bl.setContentsMargins(12, 8, 12, 8)
        bl.setSpacing(8)
        self.lbl_env_icon = QLabel()
        self.lbl_env_icon.setFixedSize(16, 16)
        self.lbl_env_warn = QLabel("")
        self.lbl_env_warn.setWordWrap(True)
        bl.addWidget(self.lbl_env_icon)
        bl.addWidget(self.lbl_env_warn, 1)
        btn_fix = QPushButton("Settings")
        btn_fix.clicked.connect(self._open_settings)
        bl.addWidget(btn_fix)
        self.banner_env.setVisible(False)
        return self.banner_env

    def _make_step_header(self, num: str, title: str, right_widgets: list[QWidget] | None = None) -> QHBoxLayout:
        row = QHBoxLayout()
        row.setSpacing(10)
        badge = QLabel(num)
        badge.setObjectName("stepNum")
        badge.setAlignment(Qt.AlignmentFlag.AlignCenter)
        lbl = QLabel(title)
        lbl.setObjectName("stepTitle")
        row.addWidget(badge)
        row.addWidget(lbl)
        row.addStretch()
        for w in (right_widgets or []):
            row.addWidget(w)
        return row

    def _build_step1_card(self) -> QFrame:
        card = QFrame()
        card.setObjectName("card")
        card.setSizePolicy(QSizePolicy.Policy.Preferred, QSizePolicy.Policy.Minimum)
        lay = QVBoxLayout(card)
        lay.setContentsMargins(14, 11, 14, 11)
        lay.setSpacing(8)

        lay.addLayout(self._make_step_header("1", "Select the Board"))

        # Port selector + refresh + read
        row_port = QHBoxLayout()
        row_port.setSpacing(8)
        self.cb_port = QComboBox()
        self.cb_port.setFixedHeight(32)
        self.cb_port.setSizeAdjustPolicy(QComboBox.SizeAdjustPolicy.AdjustToMinimumContentsLengthWithIcon)
        self.cb_port.setMinimumContentsLength(12)
        self.cb_port.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        self.cb_port.currentIndexChanged.connect(self._on_port_changed)
        self.btn_refresh_ports = QPushButton()
        self.btn_refresh_ports.setFixedSize(32, 32)
        self.btn_refresh_ports.setToolTip("Refresh serial port list")
        self.btn_refresh_ports.clicked.connect(lambda: self._refresh_ports(force=True))
        self.btn_read_board = QPushButton("Read")
        self.btn_read_board.setFixedHeight(32)
        self.btn_read_board.setToolTip("Read PCB SN (NVS), language, firmware version, and partitions")
        self.btn_read_board.clicked.connect(self._action_read_board)
        row_port.addWidget(self.cb_port, 1)
        row_port.addWidget(self.btn_refresh_ports)
        row_port.addWidget(self.btn_read_board)
        lay.addLayout(row_port)

        # Board info summary box
        info = QFrame()
        info.setObjectName("infoBox")
        info.setMinimumHeight(50)
        info.setSizePolicy(QSizePolicy.Policy.Preferred, QSizePolicy.Policy.Minimum)
        grid = QGridLayout(info)
        grid.setContentsMargins(10, 6, 10, 6)
        grid.setHorizontalSpacing(10)
        grid.setVerticalSpacing(4)

        conn_wrap = QWidget()
        conn_lay = QHBoxLayout(conn_wrap)
        conn_lay.setContentsMargins(0, 0, 0, 0)
        conn_lay.setSpacing(6)
        self.lbl_conn_dot = QLabel()
        self.lbl_conn_dot.setFixedSize(9, 9)
        self.lbl_conn_state = QLabel("No board")
        conn_lay.addWidget(self.lbl_conn_dot)
        conn_lay.addWidget(self.lbl_conn_state)
        conn_lay.addStretch()

        self.lbl_esp_sn = QLabel("—")
        self.lbl_esp_sn.setObjectName("monoVal")
        self.lbl_esp_sn.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        self.lbl_pcb_sn_read = QLabel("—")
        self.lbl_pcb_sn_read.setObjectName("monoVal")
        self.lbl_pcb_sn_read.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        self.lbl_fw_board = QLabel("—")
        self.lbl_fw_board.setObjectName("muted")
        self.lbl_fw_board.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)

        l_st = QLabel("Status")
        l_st.setObjectName("muted")
        l_sn = QLabel("Board SN (ESP)")
        l_sn.setObjectName("muted")
        l_nvs = QLabel("PCB SN (read)")
        l_nvs.setObjectName("muted")
        l_fw = QLabel("Firmware")
        l_fw.setObjectName("muted")

        grid.addWidget(l_st, 0, 0)
        grid.addWidget(conn_wrap, 0, 1)
        grid.addWidget(l_sn, 0, 2)
        grid.addWidget(self.lbl_esp_sn, 0, 3)
        grid.addWidget(l_nvs, 1, 0)
        grid.addWidget(self.lbl_pcb_sn_read, 1, 1)
        grid.addWidget(l_fw, 1, 2)
        grid.addWidget(self.lbl_fw_board, 1, 3)
        grid.setColumnStretch(1, 1)
        grid.setColumnStretch(3, 1)
        lay.addWidget(info)

        # PCB SN input
        sn_row = QHBoxLayout()
        sn_row.setSpacing(10)
        lbl_sn_pcb = QLabel("PCB SN:")
        self.edit_serial = QLineEdit()
        self.edit_serial.setObjectName("serialEdit")
        self.edit_serial.setFixedHeight(34)
        self.edit_serial.setPlaceholderText("RGC001")
        self.edit_serial.textChanged.connect(self._update_all_states)
        sn_row.addWidget(lbl_sn_pcb)
        sn_row.addWidget(self.edit_serial, 1)
        lay.addLayout(sn_row)

        self.lbl_serial_hint = QLabel("")
        self.lbl_serial_hint.setWordWrap(True)
        lay.addWidget(self.lbl_serial_hint)

        return card

    def _build_step2_card(self) -> QFrame:
        card = QFrame()
        card.setObjectName("card")
        card.setSizePolicy(QSizePolicy.Policy.Preferred, QSizePolicy.Policy.Minimum)
        lay = QVBoxLayout(card)
        lay.setContentsMargins(14, 11, 14, 11)
        lay.setSpacing(8)

        b_only = QPushButton("Launcher only")
        b_only.setObjectName("btnSubtle")
        b_only.clicked.connect(lambda: self._select_apps(["launcher"]))
        b_all = QPushButton("All")
        b_all.setObjectName("btnSubtle")
        b_all.clicked.connect(lambda: self._select_apps(APP_NAMES))

        lay.addLayout(self._make_step_header("2", "Firmware Partitions", [b_only, b_all]))

        grid = QGridLayout()
        grid.setHorizontalSpacing(8)
        grid.setVerticalSpacing(6)
        grid.setColumnStretch(0, 1)
        grid.setColumnStretch(1, 1)
        for i, name in enumerate(APP_NAMES):
            cb = WinCheckBox(name)
            cb.setObjectName("appChip")
            cb.setChecked(name == "launcher")
            cb.setCursor(Qt.CursorShape.PointingHandCursor)
            cb.stateChanged.connect(self._update_all_states)
            self.app_checks[name] = cb
            self.themed_checks.append(cb)
            grid.addWidget(cb, i // 2, i % 2)
        lay.addLayout(grid)
        self._refresh_app_labels()

        # Firmware default language selector (provisioned via NVS; changeable later on console)
        lang_row = QHBoxLayout()
        lang_row.setSpacing(10)
        lbl_lang = QLabel("Firmware language:")
        self.cb_lang = QComboBox()
        self.cb_lang.setFixedHeight(30)
        self.cb_lang.setToolTip(
            "Default language applied on next boot. "
            "Can be changed anytime inside Astro-Go (Settings -> System & Advanced -> Language)."
        )
        self.cb_lang.addItem("Keep current", "")
        saved_lang = self.cfg.get("last_lang", "")
        pick_lang_idx = 0
        for idx, (code, _lid, name) in enumerate(self.fw_languages, start=1):
            self.cb_lang.addItem(f"{name} ({code})", code)
            if saved_lang and code == saved_lang:
                pick_lang_idx = idx
        self.cb_lang.setCurrentIndex(pick_lang_idx)
        self.cb_lang.currentIndexChanged.connect(self._on_lang_changed)
        lang_row.addWidget(lbl_lang)
        lang_row.addWidget(self.cb_lang, 1)
        lay.addLayout(lang_row)

        opts = QVBoxLayout()
        opts.setSpacing(3)
        self.chk_build = WinCheckBox("Rebuild before upload")
        self.themed_checks.append(self.chk_build)
        opts.addWidget(self.chk_build)
        lay.addLayout(opts)

        return card

    def _build_step3_card(self) -> QFrame:
        card = QFrame()
        card.setObjectName("card")
        card.setSizePolicy(QSizePolicy.Policy.Preferred, QSizePolicy.Policy.Minimum)
        lay = QVBoxLayout(card)
        lay.setContentsMargins(14, 11, 14, 11)
        lay.setSpacing(8)

        lay.addLayout(self._make_step_header("3", "Upload"))

        # Banner shown automatically if the board flash is empty
        self.banner_init = QFrame()
        self.banner_init.setObjectName("infoBox")
        bi_lay = QHBoxLayout(self.banner_init)
        bi_lay.setContentsMargins(10, 5, 10, 5)
        bi_lay.setSpacing(8)
        self.lbl_init_icon = QLabel()
        self.lbl_init_icon.setFixedSize(16, 16)
        self.lbl_init_text = QLabel("First initialization — blank board detected (full install of all 5 partitions)")
        self.lbl_init_text.setWordWrap(True)
        bi_lay.addWidget(self.lbl_init_icon)
        bi_lay.addWidget(self.lbl_init_text, 1)
        self.banner_init.setVisible(False)
        lay.addWidget(self.banner_init)

        self.lbl_summary = QLabel("")
        self.lbl_summary.setObjectName("muted")
        self.lbl_summary.setWordWrap(True)
        lay.addWidget(self.lbl_summary)

        row_btn = QHBoxLayout()
        row_btn.setSpacing(8)
        self.btn_upload = QPushButton("Upload")
        self.btn_upload.setObjectName("btnPrimary")
        self.btn_upload.setFixedHeight(36)
        self.btn_upload.clicked.connect(self._action_upload)
        self.btn_virgin_install = QPushButton("Virgin install")
        self.btn_virgin_install.setFixedHeight(36)
        self.btn_virgin_install.setToolTip("Installs bootloader, partition table, and all 5 firmware partitions")
        self.btn_virgin_install.clicked.connect(self._action_virgin_install)
        self.btn_stop = QPushButton("Cancel")
        self.btn_stop.setObjectName("btnDanger")
        self.btn_stop.setFixedHeight(36)
        self.btn_stop.setVisible(False)
        self.btn_stop.setToolTip("Cancel the running task")
        self.btn_stop.clicked.connect(self._stop_worker)
        row_btn.addWidget(self.btn_upload, 2)
        row_btn.addWidget(self.btn_virgin_install, 1)
        row_btn.addWidget(self.btn_stop)
        lay.addLayout(row_btn)

        prog_row = QHBoxLayout()
        prog_row.setSpacing(10)
        self.progress = QProgressBar()
        self.progress.setRange(0, 100)
        self.progress.setValue(0)
        self.progress.setTextVisible(False)
        self.lbl_status = QLabel("Ready")
        self.lbl_status.setObjectName("muted")
        self.lbl_status.setMinimumWidth(145)
        self.lbl_status.setAlignment(Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter)
        prog_row.addWidget(self.progress, 1)
        prog_row.addWidget(self.lbl_status)
        lay.addLayout(prog_row)

        return card

    def _build_logs_card(self) -> QFrame:
        card = QFrame()
        card.setObjectName("card")
        card.setMinimumWidth(240)
        lay = QVBoxLayout(card)
        lay.setContentsMargins(14, 12, 14, 12)
        lay.setSpacing(8)

        log_bar = QHBoxLayout()
        log_bar.setSpacing(6)
        lbl_logs = QLabel("Logs")
        lbl_logs.setObjectName("stepTitle")
        log_bar.addWidget(lbl_logs)
        log_bar.addStretch()
        self.btn_log_copy = QPushButton("Copy")
        self.btn_log_copy.setObjectName("btnSubtle")
        self.btn_log_copy.clicked.connect(lambda: QGuiApplication.clipboard().setText(self.txt_log.toPlainText()))
        self.btn_log_clear = QPushButton("Clear")
        self.btn_log_clear.setObjectName("btnSubtle")
        self.btn_log_clear.clicked.connect(self._clear_logs)
        log_bar.addWidget(self.btn_log_copy)
        log_bar.addWidget(self.btn_log_clear)
        lay.addLayout(log_bar)

        self.txt_log = QPlainTextEdit()
        self.txt_log.setReadOnly(True)
        self.txt_log.setMaximumBlockCount(4000)
        self.txt_log.setPlaceholderText("Read, build, and upload logs will appear here…")
        lay.addWidget(self.txt_log, 1)

        return card

    # ------------------------------------------------------------------
    # Gestion des ports & état
    # ------------------------------------------------------------------

    def _is_busy(self) -> bool:
        return bool(self.cmd_worker and self.cmd_worker.isRunning())

    def _is_cancelling(self) -> bool:
        return bool(self.cmd_worker and self.cmd_worker.isRunning() and self.cmd_worker.cancelled)

    def _selected_port_info(self) -> dict | None:
        idx = self.cb_port.currentIndex()
        if 0 <= idx < len(self.ports):
            return self.ports[idx]
        return None

    def _selected_apps(self) -> list[str]:
        return [name for name, cb in self.app_checks.items() if cb.isChecked()]

    def _select_apps(self, names: list[str]) -> None:
        wanted = set(names)
        for name, cb in self.app_checks.items():
            cb.blockSignals(True)
            cb.setChecked(name in wanted)
            cb.blockSignals(False)
        self._update_all_states()

    def _refresh_app_labels(self) -> None:
        for name, cb in self.app_checks.items():
            kb = app_bin_size_kb(name)
            cb.setText(f"{name}  ({kb} KB)" if kb is not None else f"{name}  (not built)")

    def _refresh_version_badge(self) -> None:
        self.lbl_ver_badge.setText(f"v{read_version_file()}")

    def _refresh_icons(self) -> None:
        pal = get_palette(self.is_dark)
        logs_on = self.btn_toggle_logs.isChecked()
        self.btn_toggle_logs.setIcon(make_ui_icon("terminal", pal["accent_text"] if logs_on else pal["text"], pal["btn_dis_txt"], 15))
        self.btn_toggle_logs.setIconSize(QSize(15, 15))
        self.btn_board_cfg.setIcon(make_ui_icon("chip", pal["text"], pal["btn_dis_txt"], 15))
        self.btn_board_cfg.setIconSize(QSize(15, 15))
        self.btn_settings.setIcon(make_ui_icon("settings", pal["text"], pal["btn_dis_txt"], 15))
        self.btn_settings.setIconSize(QSize(15, 15))
        self.btn_refresh_ports.setIcon(make_ui_icon("refresh", pal["text"], pal["btn_dis_txt"], 15))
        self.btn_refresh_ports.setIconSize(QSize(15, 15))
        self.btn_read_board.setIcon(make_ui_icon("read", pal["text"], pal["btn_dis_txt"], 15))
        self.btn_read_board.setIconSize(QSize(15, 15))
        self.btn_upload.setIcon(make_ui_icon("upload", "#FFFFFF", pal["btn_dis_txt"], 16))
        self.btn_upload.setIconSize(QSize(16, 16))
        virgin_primary = bool(self._selected_port_info() and self.board_state.get("is_blank"))
        self.btn_virgin_install.setIcon(
            make_ui_icon("upload" if virgin_primary else "chip", "#FFFFFF" if virgin_primary else pal["text"], pal["btn_dis_txt"], 15)
        )
        self.btn_virgin_install.setIconSize(QSize(15, 15))
        self.lbl_init_icon.setPixmap(draw_ui_pixmap("chip", pal["accent_text"], 16))
        self.btn_hdr_cancel.setIcon(make_ui_icon("stop", pal["err"], pal["btn_dis_txt"], 13))
        self.btn_hdr_cancel.setIconSize(QSize(13, 13))
        self.btn_stop.setIcon(make_ui_icon("stop", pal["err"], pal["btn_dis_txt"], 14))
        self.btn_stop.setIconSize(QSize(14, 14))
        self.btn_log_copy.setIcon(make_ui_icon("copy", pal["accent_text"], pal["btn_dis_txt"], 14))
        self.btn_log_copy.setIconSize(QSize(14, 14))
        self.btn_log_clear.setIcon(make_ui_icon("clear", pal["accent_text"], pal["btn_dis_txt"], 14))
        self.btn_log_clear.setIconSize(QSize(14, 14))

    def _refresh_env_banner(self) -> None:
        pal = get_palette(self.is_dark)
        warnings = []
        if not HAS_PYSERIAL:
            warnings.append("Missing 'pyserial' module.")
        exp = idf_export_script(self.cfg.get("idf_path", ""))
        if not exp.exists():
            warnings.append(f"ESP-IDF not found ({exp}).")
        if warnings:
            self.lbl_env_icon.setPixmap(draw_ui_pixmap("warning", pal["warn"], 16))
            self.lbl_env_warn.setText("  ".join(warnings))
            self.banner_env.setVisible(True)
        else:
            self.banner_env.setVisible(False)

    def _poll_ports(self) -> None:
        if self._is_busy():
            return
        self._refresh_ports(force=False)

    def _refresh_ports(self, force: bool = True) -> None:
        detected = detect_serial_ports()
        sig = [(p["device"], p["esp_sn"], p["is_msc"]) for p in detected]
        if not force and sig == self._last_ports_sig:
            return
        self._last_ports_sig = sig

        prev_info = self._selected_port_info()
        prev_dev = prev_info["device"] if prev_info else self.cfg.get("last_port", "")

        self.ports = detected
        self.cb_port.blockSignals(True)
        self.cb_port.clear()
        if not detected:
            self.cb_port.addItem("No board detected")
            self.cb_port.setEnabled(False)
        else:
            self.cb_port.setEnabled(True)
            pick_idx = 0
            for i, p in enumerate(detected):
                self.cb_port.addItem(p["label"])
                if prev_dev and p["device"] == prev_dev:
                    pick_idx = i
            self.cb_port.setCurrentIndex(pick_idx)
        self.cb_port.blockSignals(False)
        self._on_port_changed(self.cb_port.currentIndex())

    def _on_port_changed(self, _idx: int) -> None:
        info = self._selected_port_info()
        dev = info["device"] if info else ""
        if dev != self.board_state.get("port"):
            self.board_state = {
                "port": dev,
                "mac": info["mac"] if info else "",
                "chip": "ESP32-S3" if (info and info["is_esp"]) else "",
                "flash_size_mb": 0,
                "nvs_serial": "",
                "nvs_lang": None,
                "dump": {},
                "read_done": False,
                "is_blank": False,
            }
        if dev and dev != self.cfg.get("last_port"):
            self.cfg["last_port"] = dev
            save_config(self.cfg)
        self._update_all_states()

    def _update_all_states(self) -> None:
        pal = get_palette(self.is_dark)
        port = self._selected_port_info()
        connected = port is not None
        busy = self._is_busy()
        apps = self._selected_apps()
        sn = self.edit_serial.text().strip()

        # Header: Board Config active only when connected
        self.btn_board_cfg.setEnabled(connected)
        self.btn_board_cfg.setToolTip(
            "View board info and edit NVS configuration"
            if connected
            else "Connect a board to access its configuration"
        )
        self.btn_read_board.setEnabled(connected and not busy)
        self.btn_refresh_ports.setEnabled(not busy)
        self.cb_port.setEnabled(connected and not busy)
        self.btn_settings.setEnabled(not busy)
        if hasattr(self, "cb_lang"):
            self.cb_lang.setEnabled(not busy)

        # Board info summary
        if connected:
            self.lbl_conn_dot.setStyleSheet(f"background-color: {pal['ok']}; border-radius: 4px; border: none;")
            self.lbl_conn_state.setText(f"Connected ({port['device']})")
            self.lbl_conn_state.setStyleSheet(f"color: {pal['ok']}; font-weight: 600;")
            esp_sn = format_esp_sn(self.board_state.get("mac", "")) or port["esp_sn"] or "—"
            mac = self.board_state.get("mac") or port["mac"]
            self.lbl_esp_sn.setText(esp_sn)
            self.lbl_esp_sn.setToolTip(f"MAC: {mac}" if mac else "")
        else:
            self.lbl_conn_dot.setStyleSheet(
                f"background-color: transparent; border-radius: 4px; border: 1.5px solid {pal['muted']};"
            )
            self.lbl_conn_state.setText("No board")
            self.lbl_conn_state.setStyleSheet(f"color: {pal['muted']};")
            self.lbl_esp_sn.setText("—")
            self.lbl_esp_sn.setToolTip("")

        nvs_sn = self.board_state.get("nvs_serial") or ""
        self.lbl_pcb_sn_read.setText(nvs_sn if (connected and nvs_sn) else "—")

        dump = self.board_state.get("dump") or {}
        is_blank = bool(connected and self.board_state.get("is_blank"))
        if is_blank:
            self.lbl_fw_board.setText("Blank board (first initialization)")
            self.lbl_fw_board.setStyleSheet(f"color: {pal['warn']}; font-size: 8.6pt; font-weight: 600;")
        elif connected and dump.get("app_version"):
            fw_lbl = f"{dump.get('app_name') or 'app'} {dump['app_version']}"
            self.lbl_fw_board.setText(fw_lbl)
            self.lbl_fw_board.setStyleSheet(f"color: {pal['text']}; font-size: 8.8pt; font-weight: 600;")
        else:
            self.lbl_fw_board.setText("Not read" if connected else "—")
            self.lbl_fw_board.setStyleSheet(f"color: {pal['muted']}; font-size: 8.7pt;")

        # PCB SN validation
        sn_valid = True
        esp_sn_for_preview = format_esp_sn(self.board_state.get("mac", "")) or (port["esp_sn"] if port else "")
        if not sn:
            self.edit_serial.setStyleSheet("")
            self.lbl_serial_hint.setText("Empty: keeps the current serial number on the board.")
            self.lbl_serial_hint.setStyleSheet(f"color: {pal['muted']}; font-size: 8.5pt;")
        elif not validate_serial(sn):
            sn_valid = False
            self.edit_serial.setStyleSheet(f"border: 1px solid {pal['err']};")
            self.lbl_serial_hint.setText("Invalid format (1–31 chars: A-Z, a-z, 0-9, '.', '_', '-').")
            self.lbl_serial_hint.setStyleSheet(f"color: {pal['err']}; font-size: 8.5pt; font-weight: 600;")
        else:
            self.edit_serial.setStyleSheet("")
            full = make_full_serial(sn, esp_sn_for_preview) if esp_sn_for_preview else f"{sn}-<ESP_SN>"
            self.lbl_serial_hint.setText(f"Full SN: {full}")
            self.lbl_serial_hint.setStyleSheet(
                f"color: {pal['accent_text']}; font-family: {MONO_FONT_CSS}; font-size: 8.7pt;"
            )

        # Step 3 summary & buttons
        ver = read_version_file()
        port_txt = port["device"] if port else "no board"
        if sn and sn_valid:
            sn_txt = make_full_serial(sn, esp_sn_for_preview) if esp_sn_for_preview else sn
        else:
            sn_txt = "SN kept"
        lang_name = self._selected_lang_name()
        lang_part = f" • Language: {lang_name}" if lang_name else ""

        self.banner_init.setVisible(is_blank)
        self.lbl_init_text.setStyleSheet(f"color: {pal['accent_text']}; font-size: 8.7pt; font-weight: 600;")

        if is_blank:
            self.btn_upload.setVisible(False)
            self.btn_virgin_install.setText("First initialization")
            self.btn_virgin_install.setObjectName("btnPrimary")
            summary = f"First initialization • {port_txt} • all partitions ({len(APP_NAMES)}) • {sn_txt}{lang_part} • v{ver}"
        else:
            self.btn_upload.setVisible(True)
            self.btn_virgin_install.setText("Virgin install")
            self.btn_virgin_install.setObjectName("")
            mode_txt = "Build + Flash" if self.chk_build.isChecked() else "Flash"
            parts_txt = ", ".join(apps) if apps else "no partitions"
            summary = f"{mode_txt} • {port_txt} • {parts_txt} • {sn_txt}{lang_part} • v{ver}"

        if self._last_virgin_primary != is_blank:
            self._last_virgin_primary = is_blank
            self.btn_virgin_install.style().unpolish(self.btn_virgin_install)
            self.btn_virgin_install.style().polish(self.btn_virgin_install)
            self.btn_virgin_install.update()
            self._refresh_icons()

        self.lbl_summary.setStyleSheet(f"color: {pal['muted']}; font-size: 8.7pt;")
        self.lbl_summary.setText(summary)

        cancelling = self._is_cancelling()
        self.btn_hdr_cancel.setVisible(busy)
        self.btn_hdr_cancel.setEnabled(busy and not cancelling)
        self.btn_upload.setEnabled(connected and bool(apps) and sn_valid and not busy and not is_blank)
        self.btn_virgin_install.setEnabled(connected and sn_valid and not busy)
        self.btn_stop.setVisible(busy)
        self.btn_stop.setEnabled(busy and not cancelling)

        if self._cfg_dialog is not None:
            self._cfg_dialog.refresh_from_state()

    def _set_logs_visible(self, visible: bool) -> None:
        show = bool(visible)
        self.logs_card.setVisible(show)
        if self.btn_toggle_logs.isChecked() != show:
            self.btn_toggle_logs.blockSignals(True)
            self.btn_toggle_logs.setChecked(show)
            self.btn_toggle_logs.blockSignals(False)
        self._refresh_icons()

    def _log_color(self, level: str) -> str:
        pal = get_palette(self.is_dark)
        return {
            "cmd": pal["accent_text"],
            "ok": pal["ok"],
            "warn": pal["warn"],
            "err": pal["err"],
            "plain": pal["log_text"],
        }.get(level, pal["log_text"])

    def _clear_logs(self) -> None:
        self._log_entries.clear()
        self.txt_log.clear()

    def _rerender_logs(self) -> None:
        self.txt_log.clear()
        lines = [
            f'<span style="color:{self._log_color(level)};">{html.escape(text)}</span>'
            for text, level in self._log_entries
        ]
        if lines:
            self.txt_log.appendHtml("<br>".join(lines))
            self.txt_log.moveCursor(QTextCursor.MoveOperation.End)

    def _log(self, text: str, level: str = "plain") -> None:
        clean = text.rstrip("\r\n")
        self._log_entries.append((clean, level))
        if len(self._log_entries) > 4000:
            self._log_entries = self._log_entries[-4000:]
        color = self._log_color(level)
        escaped = html.escape(clean)
        self.txt_log.appendHtml(f'<span style="color:{color};">{escaped}</span>')
        self.txt_log.moveCursor(QTextCursor.MoveOperation.End)

    def _set_status(self, text: str, tone: str = "muted") -> None:
        pal = get_palette(self.is_dark)
        col = pal.get(tone, pal["muted"])
        self.lbl_status.setText(text)
        weight = "600" if tone in ("ok", "err", "warn", "accent_text") else "400"
        self.lbl_status.setStyleSheet(f"color: {col}; font-size: 8.8pt; font-weight: {weight};")

    # ------------------------------------------------------------------
    # Exécution de commandes ESP-IDF
    # ------------------------------------------------------------------

    def _run_steps(
        self,
        steps: list[tuple[str, list[list[str]]]],
        on_done=None,
        dump_path: Path | None = None,
        cleanup_paths: list[Path] | None = None,
    ) -> None:
        if self._is_busy():
            return
        self._current_on_done = on_done
        self.progress.setRange(0, 0)
        self._set_status(f"{steps[0][0]}…", "accent_text")

        self.cmd_worker = CommandWorker(
            steps=steps,
            idf_path=self.cfg.get("idf_path", detect_default_idf_path()),
            idf_tools=self.cfg.get("idf_tools_path", detect_default_idf_tools_path()),
            cwd=ROOT_DIR,
            dump_path=dump_path,
            cleanup_paths=cleanup_paths,
        )
        self.cmd_worker.log_line.connect(self._log)
        self.cmd_worker.progress.connect(self._on_worker_progress)
        self.cmd_worker.finished_run.connect(self._on_worker_finished)
        self._update_all_states()
        self.cmd_worker.start()

    def _on_worker_progress(self, pct: int) -> None:
        if self.progress.maximum() == 0:
            self.progress.setRange(0, 100)
        self.progress.setValue(max(0, min(100, pct)))

    def _on_worker_finished(self, ok: bool, result: dict) -> None:
        cancelled = bool(result.get("cancelled"))
        self.progress.setRange(0, 100)

        if result.get("mac"):
            self.board_state["mac"] = result["mac"]
        if result.get("chip"):
            self.board_state["chip"] = result["chip"]
        if result.get("flash_size_mb"):
            self.board_state["flash_size_mb"] = result["flash_size_mb"]

        on_done = self._current_on_done
        self._current_on_done = None

        if cancelled:
            self.progress.setValue(0)
            self._set_status("Cancelled", "warn")
            self._log("Operation cancelled.", "warn")
        elif ok:
            self.progress.setValue(100)
            self._set_status("Completed successfully", "ok")
            self._log("Completed successfully.", "ok")
            if on_done:
                on_done(result)
        else:
            self.progress.setValue(0)
            self._set_status("Error — see logs", "err")
            self._set_logs_visible(True)

        self._refresh_app_labels()
        self._update_all_states()

    def _stop_worker(self) -> None:
        if self.cmd_worker and self.cmd_worker.isRunning() and not self.cmd_worker.cancelled:
            self._log("Cancelling…", "warn")
            self._set_status("Cancelling…", "warn")
            self.cmd_worker.cancel()
            self._update_all_states()

    # ------------------------------------------------------------------
    # Actions utilisateur
    # ------------------------------------------------------------------

    def _action_read_board(self) -> None:
        port = self._selected_port_info()
        if not port:
            return
        dev = port["device"]
        baud = self.cfg.get("last_baud", "921600")
        tmp_dir = Path(tempfile.gettempdir())
        tmp_dump = tmp_dir / "astrogo_board_dump.bin"
        tmp_nvs = tmp_dir / "astrogo_read_nvs.bin"

        commands: list[list[str]] = [
            ["$PYTHON", "$ESPTOOL", "--chip", "esp32s3", "--port", dev, "--baud", baud, "flash_id"],
            [
                "$PYTHON", "$ESPTOOL", "--chip", "esp32s3", "--port", dev, "--baud", baud,
                "read_flash", hex(DUMP_START_ADDR), hex(DUMP_LEN_BYTES), str(tmp_dump),
            ],
            [
                "$PYTHON", "-c",
                "import pathlib,sys; b=pathlib.Path(sys.argv[1]).read_bytes(); "
                "pathlib.Path(sys.argv[2]).write_bytes(b[0x1000:0x5000]) if len(b)>=0x5000 else sys.exit(0)",
                str(tmp_dump), str(tmp_nvs),
            ],
            [
                "$PYTHON", "-c",
                "import pathlib,subprocess,sys; p=pathlib.Path(sys.argv[1]); "
                "sys.exit(subprocess.call([sys.executable, sys.argv[2], '-d', 'minimal', '--color', 'never', '-f', 'text', str(p)])) "
                "if p.exists() else sys.exit(0)",
                str(tmp_nvs), "$NVS_TOOL",
            ],
        ]

        def on_done(res: dict) -> None:
            self.board_state["port"] = dev
            self.board_state["read_done"] = True
            if res.get("mac"):
                self.board_state["mac"] = res["mac"]
            if res.get("chip"):
                self.board_state["chip"] = res["chip"]
            if res.get("flash_size_mb"):
                self.board_state["flash_size_mb"] = res["flash_size_mb"]
            if res.get("nvs_serial"):
                self.board_state["nvs_serial"] = res["nvs_serial"]
                if not self.edit_serial.text().strip():
                    self.edit_serial.setText(res["nvs_serial"])
            if res.get("nvs_lang") is not None:
                self.board_state["nvs_lang"] = res["nvs_lang"]
            dump = res.get("dump") or {}
            self.board_state["dump"] = dump
            blank = is_board_blank(dump)
            self.board_state["is_blank"] = blank
            if blank:
                self._select_apps(APP_NAMES)
                self._log("Blank board detected — \"First initialization\" mode enabled.", "warn")

        self._run_steps(
            [("Reading board", commands)],
            on_done=on_done,
            dump_path=tmp_dump,
            cleanup_paths=[tmp_dump, tmp_nvs],
        )

    def _action_erase_flash(self) -> None:
        port = self._selected_port_info()
        if not port or self._is_busy():
            return
        dev = port["device"]
        baud = self.cfg.get("last_baud", "921600")
        msg = (
            f"Completely erase Flash memory on {dev}?\n\n"
            "This deletes the firmware, partitions, PCB SN (NVS), language setting, "
            "and SPIFFS data.\n"
            "A \"First initialization\" will be required afterwards."
        )
        reply = QMessageBox.warning(
            self,
            "Erase Flash & SPIFFS",
            msg,
            QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.Cancel,
            QMessageBox.StandardButton.Cancel,
        )
        if reply != QMessageBox.StandardButton.Yes:
            return

        commands = [["$PYTHON", "$ESPTOOL", "--chip", "esp32s3", "--port", dev, "--baud", baud, "erase_flash"]]

        def on_done(_res: dict) -> None:
            self.board_state["nvs_serial"] = ""
            self.board_state["nvs_lang"] = None
            self.board_state["dump"] = {}
            self.board_state["read_done"] = True
            self.board_state["is_blank"] = True
            self._select_apps(APP_NAMES)
            self._log("Flash & SPIFFS erased — \"First initialization\" mode enabled.", "ok")

        self._run_steps([(f"Erasing Flash & SPIFFS ({dev})", commands)], on_done=on_done)

    def _action_virgin_install(self) -> None:
        port = self._selected_port_info()
        if not port or self._is_busy():
            return
        sn = self.edit_serial.text().strip()
        if sn and not validate_serial(sn):
            QMessageBox.warning(self, "Invalid SN", "Invalid format (1–31 chars: A-Z, a-z, 0-9, '.', '_', '-').")
            return

        dev = port["device"]
        self._select_apps(APP_NAMES)
        was_blank = bool(self.board_state.get("is_blank"))
        if not was_blank:
            reply = QMessageBox.question(
                self,
                "Virgin install",
                f"Run a virgin install on {dev}?\n\n"
                "The bootloader, partition table, and all 5 firmware partitions will be installed.",
                QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.Cancel,
                QMessageBox.StandardButton.Cancel,
            )
            if reply != QMessageBox.StandardButton.Yes:
                return

        tgt = self.cfg.get("last_target", "astro-go")
        baud = self.cfg.get("last_baud", "921600")
        lang_code = self._selected_lang_code()
        argv = ["$PYTHON", "rg_tool.py", f"--target={tgt}", "install", *APP_NAMES, f"--port={dev}", f"--baud={baud}"]
        if sn:
            argv.append(f"--serial={sn}")
        if lang_code:
            argv.append(f"--lang={lang_code}")
        label = f"First initialization ({dev})" if was_blank else f"Virgin install ({dev})"

        def on_done(_res: dict) -> None:
            self.board_state["is_blank"] = False
            if sn:
                self.board_state["nvs_serial"] = sn
            if lang_code:
                for c, lid, _nm in self.fw_languages:
                    if c == lang_code:
                        self.board_state["nvs_lang"] = lid
                        break

        self._run_steps([(label, [argv])], on_done=on_done)

    def _action_upload(self) -> None:
        port = self._selected_port_info()
        apps = self._selected_apps()
        if not port or not apps:
            return
        sn = self.edit_serial.text().strip()
        if sn and not validate_serial(sn):
            QMessageBox.warning(self, "Invalid SN", "Invalid format (1–31 chars: A-Z, a-z, 0-9, '.', '_', '-').")
            return

        dev = port["device"]
        tgt = self.cfg.get("last_target", "astro-go")
        baud = self.cfg.get("last_baud", "921600")
        lang_code = self._selected_lang_code()

        steps: list[tuple[str, list[list[str]]]] = []
        if self.chk_build.isChecked():
            steps.append((
                f"Building ({', '.join(apps)})",
                [["$PYTHON", "rg_tool.py", f"--target={tgt}", "build", *apps]],
            ))
        flash_argv = ["$PYTHON", "rg_tool.py", f"--target={tgt}", "flash", *apps, f"--port={dev}", f"--baud={baud}"]
        if sn:
            flash_argv.append(f"--serial={sn}")
        if lang_code:
            flash_argv.append(f"--lang={lang_code}")
        steps.append((
            f"Uploading ({', '.join(apps)})",
            [flash_argv],
        ))

        def on_done(_res: dict) -> None:
            if sn:
                self.board_state["nvs_serial"] = sn
            if lang_code:
                for c, lid, _nm in self.fw_languages:
                    if c == lang_code:
                        self.board_state["nvs_lang"] = lid
                        break

        self._run_steps(steps, on_done=on_done)

    def _action_set_serial(self, sn: str) -> None:
        port = self._selected_port_info()
        if not port or not validate_serial(sn):
            return
        dev = port["device"]
        tgt = self.cfg.get("last_target", "astro-go")
        baud = self.cfg.get("last_baud", "921600")

        def on_done(_res: dict) -> None:
            self.board_state["nvs_serial"] = sn

        argv = ["$PYTHON", "rg_tool.py", f"--target={tgt}", "set-serial", f"--port={dev}", f"--baud={baud}", f"--serial={sn}"]
        self._run_steps([(f"Writing SN {sn}", [argv])], on_done=on_done)

    def _action_reset_board(self) -> None:
        port = self._selected_port_info()
        if not port:
            return
        try:
            reset_esp32_rts(port["device"], 115200)
            self._set_status("Board restarted", "ok")
            self._log(f"RTS reset sent on {port['device']}.", "ok")
        except Exception as exc:
            self._set_status("Reset failed", "err")
            self._log(f"RTS reset failed: {exc}", "err")
            self._set_logs_visible(True)

    def _open_board_config(self) -> None:
        if not self._selected_port_info():
            return
        if self._cfg_dialog is None:
            self._cfg_dialog = BoardConfigDialog(self)
            self._cfg_dialog.finished.connect(self._on_board_config_closed)
        else:
            self._cfg_dialog.refresh_from_state()
        self._cfg_dialog.show()
        self._cfg_dialog.raise_()
        self._cfg_dialog.activateWindow()
        set_windows_titlebar_theme(int(self._cfg_dialog.winId()), self.is_dark)

    def _on_board_config_closed(self) -> None:
        self._cfg_dialog = None

    def _open_settings(self) -> None:
        dlg = SettingsDialog(self)
        set_windows_titlebar_theme(int(dlg.winId()), self.is_dark)
        if dlg.exec() == QDialog.DialogCode.Accepted:
            self._refresh_version_badge()
            self._refresh_env_banner()
            self._update_all_states()

    def closeEvent(self, event) -> None:
        self._port_timer.stop()
        if self._cfg_dialog is not None:
            self._cfg_dialog.close()
        if self.cmd_worker and self.cmd_worker.isRunning():
            self.cmd_worker.cancel()
            self.cmd_worker.wait(800)
        event.accept()


def main() -> None:
    if os.name == "nt":
        try:
            ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID("AstroGo.Flasher.1")
        except Exception:
            pass

    app = QApplication(sys.argv)
    app.setApplicationName("astro-go flasher")
    if IS_WINDOWS:
        try:
            app.setStyle("windows11")
        except Exception:
            app.setStyle("Fusion")
    else:
        app.setStyle("Fusion")
    app.setWindowIcon(create_astro_a_icon())

    win = AstroFlasherWindow()
    win.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
