# Astro-Go Boot Animation — Customization Guide

On **cold boot**, the console performs a smooth **backlight fade-in** (`0% → saved brightness` over `900 ms`) and opens on a **Mars launchpad** scene featuring a waving little green alien and the borderless prompt **`Press A`** (localized to **`Appuyez sur A`** in French).

Once you press **`A`**, the 8-bit retro sequence (`160×120` scaled **2×2** to `320×240` at **30 FPS**) plays with synchronized chiptune audio (`8.8 s`) and **`DRV2605L`** haptic effects:

1. **Mars launchpad (idle)**: dithered Martian terrain, craters, mesas, launchpad sprite (`launchpad.png`), rocket, Saturn, tiny blue dot (Earth), waving alien, **firmware version top-left**, and outlined **`Appuyez sur A`** prompt.
2. **Countdown & liftoff (`0 – 2.0 s`)**: `3 / 2 / 1 / LIFT OFF!`, cheering alien, exhaust flames, smoke puffs, sky transition to deep space, and escalating rumble.
3. **Diagonal flight to the Moon (`2.0 – 4.3 s`)**: rocket rotated 45° heading toward the Moon with rising pitch and haptics.
4. **Moon explosion (`4.3 – 5.6 s`)**: white/gold flash, screen shake, layered fireball, dark smoke, debris, crater mark, explosion SFX, and strong haptic hit.
5. **1980s `ASTROGO` logo (`5.6 – 8.0 s`)**: clean dark backdrop with the **`ASTROGO / powered by retro-go`** (`136×34`) 8-bit sunset-gradient logo.
6. **Logo slide-up + loading spinner (`8.0 – 10.8 s`)**: logo slides smoothly upward (`y = 42 → 12`) while **`Démarrage`**, the 12-dot cyan spinner underneath, and the **firmware version at the bottom** fade in before opening the launcher.

- **Skip animation**: press `B` or `START` at any time.
- **Configure or replay**: `MENU` / `OPTION` → **Launcher options** → **Boot animation** (`Off`, `Cold boot`, `Always`). Press **`A`** on that row to replay immediately.

---

## Method 1 — Edit Python Pixel Matrices

All sprites and animation frames are defined as character grids in [`tools/boot_sprites.py`](../../../../../../tools/boot_sprites.py):

1. Edit any pixel or frame in `tools/boot_sprites.py` (`.` = transparent; letters map to `PALETTE`).
2. Optionally replace `assets/boot_anim/audio/boot.wav` (16-bit PCM WAV).
3. Regenerate PNGs, preview sheets, and `launcher/main/boot_anim_assets.h`:
   ```bash
   python3 tools/build_boot_assets.py              # Rebuild sprites + chiptune audio
   python3 tools/build_boot_assets.py --keep-audio # Keep custom boot.wav
   ```

---

## Method 2 — Override via SD Card (No Rebuild Required)

Create **`/sd/retro-go/boot/`** on your microSD card and drop in only the files you want to override:

| File | Grid Size | Role |
| :--- | :--- | :--- |
| `rocket_grid.png` | `50×33` (`2 × 25×33`) | Rocket (upright, 45° diagonal) |
| `flame_grid.png` | `44×15` (`4 × 11×15`) | Exhaust flames (4 frames) |
| `martian_grid.png` | `72×24` (`4 × 18×24`) | Green Martian alien (idle, wave, cheer) |
| `launchpad.png` | `76×30` (`1 frame`) | Mars launchpad tower & base |
| `moon.png` | `36×36` (`1 frame`) | Moon target |
| `saturn.png` | `30×16` (`1 frame`) | Ringed Saturn |
| `logo.png` | `136×34` (`1 frame`) | 1980s 8-bit `ASTROGO / powered by retro-go` logo |
| **`boot.wav`** | **16-bit PCM WAV** | Audio triggered on **`A`** (`8.8 s`) |

- **Transparency**: PNG alpha (`alpha < 128`) **or** solid magenta (`#FF00FF`).
- To bake edited PNGs from `assets/boot_anim/sprites/*.png` into the firmware:
  ```bash
  python3 tools/build_boot_assets.py --from-sprites --keep-audio
  ```

---

## Rebuild & Flash

```bash
python3 rg_tool.py --target=astro-go build-img
```
