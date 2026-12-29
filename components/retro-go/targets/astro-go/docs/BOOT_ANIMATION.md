# Animation de démarrage Astro-Go — Personnalisation

Au démarrage à froid (**Cold boot**), la console effectue un **fondu progressif du rétroéclairage** (`0 % → luminosité enregistrée` en `900 ms`) et affiche directement la **fusée sur Mars**, accompagnée d'un **petit martien vert** qui fait coucou, avec le texte flottant sans bandeau **`Appuyez sur A`** (aucun mot `Démarrage` au début).

Une fois que tu appuies sur **`A`**, l'animation spatiale rétro **8-bits** (`160×120` → **2×2** `320×240` à **30 FPS**) démarre avec musique chiptune (`8,8 s`) et retour haptique (`DRV2605L`) synchronisés :

1. **Pas de tir sur Mars (attente)** : sol rouge dégradé avec dithering 8-bits, cratères à rebord, rochers multi-tons, crêtes montagneuses martiennes, pas de tir dédié **`launchpad.png`** (tour treillis, bras ombilical, balises, bandes jaune/noir), fusée enrichie, Saturne, petit point bleu (la Terre), petit martien qui salue, **version en haut à gauche** et texte détouré **`Appuyez sur A`**.
2. **Compte à rebours & décollage (`0 – 2,0 s`)** : `3 / 2 / 1 / LIFT OFF!`, le martien saute de joie en levant les bras, flammes, fumée, fondu du ciel martien vers l'espace et vibrations progressives.
3. **Vol diagonal vers la Lune (`2,0 – 4,3 s`)** : fusée à 45° fonçant droit sur la Lune avec montée en tension sonore et haptique.
4. **Explosion sur la Lune (`4,3 – 5,6 s`)** : flash blanc/doré, fort tremblement d'écran, boule de feu multi-couches, fumée sombre, débris volants, cratère noirci, SFX d'explosion et vibration forte.
5. **Logo `ASTROGO` années 80 (`5,6 – 8,0 s`)** : fond noirci (sans feux d'artifice) et maintien prolongé du logo **`ASTROGO / powered by retro-go`** (`136×34`) style arcade 8-bits pur (`retro-go` en dégradé cyan cosmique).
6. **Montée du logo + fondu `Démarrage` (`8,0 – 10,8 s`)** : le logo **`ASTROGO`** glisse doucement vers le haut (`y = 42 → 12`) pendant que **`Démarrage`**, le spinner cyan à 12 points **en dessous** et la **version tout en bas** apparaissent en fondu, avant d'ouvrir le Launcher Retro-Go (thème **Astro-Go Cosmic** unifié).

- **Passer l'animation** : appuie sur `B` ou `START` à tout moment.
- **Régler ou rejouer l'animation** : `MENU` / `OPTION` → **Launcher options** → **Boot animation** (`Off`, `Cold boot`, `Always`). Appuie sur **`A`** sur cette ligne pour rejouer immédiatement (avec le fondu de luminosité).

---

## Méthode 1 — Modifier directement les matrices de pixels Python

Tous les sprites et grilles d'animation sont définis comme des **matrices de caractères** dans [`tools/boot_sprites.py`](../../../../../../tools/boot_sprites.py) :

1. Édite n'importe quel pixel ou frame dans `tools/boot_sprites.py` (chaque lettre correspond à une couleur de `PALETTE`, `.` = transparent).
2. Remplace éventuellement le son `assets/boot_anim/audio/boot.wav` (WAV PCM 16-bit).
3. Régénère les PNG, l'aperçu `assets/boot_anim/preview_spritesheet.png` et `launcher/main/boot_anim_assets.h` :
   ```powershell
   py tools/build_boot_assets.py              # Régénère sprites + son chiptune
   py tools/build_boot_assets.py --keep-audio # Garde ton boot.wav personnalisé
   ```

---

## Méthode 2 — Modifier les grilles PNG sur la carte SD (sans recompiler)

Crée le dossier **`/sd/retro-go/boot/`** sur la carte SD et déposes-y uniquement les fichiers à remplacer :

| Fichier | Format de grille | Rôle |
|---|---|---|
| `rocket_grid.png` | `50×33` (`2 × 25×33`) | Fusée (droite symétrique, vol diagonal 45°) |
| `flame_grid.png` | `44×15` (`4 × 11×15`) | Flammes d'échappement (4 frames) |
| `martian_grid.png` | `72×24` (`4 × 18×24`) | Petit martien vert (repos, salut, joie au décollage) |
| `launchpad.png` | `76×30` (`1 frame`) | Pas de tir (tour treillis, bras ombilical, dalle hachurée) |
| `moon.png` | `36×36` (`1 frame`) | Lune en arrière-plan |
| `saturn.png` | `30×16` (`1 frame`) | Planète Saturne à anneaux |
| `logo.png` | `136×34` (`1 frame`) | Logo 8-bits années 80 (`ASTROGO / powered by retro-go`) |
| **`boot.wav`** | **WAV PCM 16-bit** | Son synchronisé lancé dès l'appui sur **`A`** (`8,8 s`) |

- **Transparence** : canal alpha PNG (`alpha < 128`) **ou** fond magenta pur (`#FF00FF`).
- Pour intégrer tes PNG édités (`assets/boot_anim/sprites/*.png`) dans le firmware :
  ```powershell
  py tools/build_boot_assets.py --from-sprites --keep-audio
  ```

---

## Recompiler & flasher

```powershell
. "C:\Espressif\tools\Microsoft.v5.3.PowerShell_profile.ps1" | Out-Null
python rg_tool.py --target=astro-go build-img
```
