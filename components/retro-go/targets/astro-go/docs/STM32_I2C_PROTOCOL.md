# Protocole I2C STM32F103C8T6 ↔ ESP32-S3 (Astro-Go V2.1.0)

Ce document définit la trame I2C attendue par le firmware **Astro-Go** (`RG_BATTERY_DRIVER = 3`) pour lire le statut batterie depuis le co-microcontrôleur **STM32F103C8T6**, qui interroge lui-même la jauge **MAX17048**.

---

## 1. Bus matériel

| Paramètre | Valeur |
|---|---|
| **Maître** | ESP32-S3 (`I2C_NUM_0`) — `SDA = GPIO8`, `SCL = GPIO9` |
| **Esclave STM32** | STM32F103C8T6 (`I2C2`) — `SDA = PB11`, `SCL = PB10` |
| **Fréquence** | **100 kHz** (`RG_I2C_FREQ_HZ = 100000`, recommandé avec clock-stretching STM32F103) |
| **Pull-ups** | 2,2 kΩ externes sur `+3.3V_LOGIC` (`R1`, `R2`) |
| **Adresse 7-bit STM32** | **`0x42`** (`RG_STM32_I2C_ADDR`) |
| **Autre périphérique sur le bus** | `DRV2605L` (moteur haptique) à l'adresse **`0x5A`** (auto-détection `{0x5A, 0x5B}` côté ESP32) |
| **Bus batterie séparé (STM32)** | STM32 `I2C1` (`PB6/PB7`) ↔ `MAX17048` à l'adresse **`0x36`** |
| **Période de polling (ESP32-S3)** | Toutes les **2 secondes** (`input_task`) |
| **Timeout I2C (ESP32-S3)** | 50 ms (échecs silencieux tant que le STM32 ne répond pas) |

---

## 2. Carte des registres (esclave `0x42`)

| Registre | Accès | Taille | Description |
|---|---|---|---|
| **`0x00`** | **R** | **4 octets** | **Info firmware STM32 (`RG_STM32_REG_INFO`)** : `[0xA5, proto_ver, fw_ver, crc8]` |
| **`0x01`** | **R** | **8 octets** | **Statut batterie (`RG_STM32_REG_BATTERY`)** |
| **`0x02`** | **R/W** | **1 octet** | **Contrôle / événements (`RG_STM32_REG_CONTROL`)** |
| **`0x03`** | **R/W** | **1 octet** | **Seuil d'alerte SOC (`RG_STM32_REG_ALERT_THRESH`)**, `1..32 %` (défaut : `10`) |

### Registre `0x00` — Info firmware STM32 (4 octets, lecture)

| Offset | Champ | Valeur / Type | Description |
|---|---|---|---|
| `0` | `magic` | `0xA5` | Identifiant fixe de trame |
| `1` | `proto_ver` | `0x01` | Version du protocole I2C |
| `2` | `fw_ver` | `0x10` | Version du firmware STM32 (`v1.0`) |
| `3` | `crc8` | `uint8_t` | CRC-8/SMBus calculé sur les octets `0..2` |

### Registre `0x02` — Contrôle et événements (1 octet, lecture/écriture)

**Lecture** — champ de bits d'événements actifs :

| Bit | Masque | Nom | Description |
|---|---|---|---|
| `0` | `0x01` | `EVT_LOW_BATT` | Alerte batterie faible active (avec hystérésis) |
| `1` | `0x02` | `EVT_CRIT_BATT` | Alerte batterie critique active (≤ 5 % ou ≤ 3,30 V) |
| `2` | `0x04` | `EVT_SHUTDOWN_PENDING` | Décharge profonde persistante : demande d'arrêt propre |
| `3` | `0x08` | `EVT_MAX17048_VL` | Bit matériel `VL` (Voltage Low) du MAX17048 |
| `4` | `0x10` | `EVT_MAX17048_HD` | Bit matériel `HD` (SOC Low / `ATHD`) du MAX17048 |
| `5` | `0x20` | `EVT_BTN_PWR_PRESSED` | Appui bouton power détecté (arrêt en cours) |
| `6..7` | `0xC0` | `RESERVED` | `0` |

**Écriture** — commandes exécutées par la boucle principale du STM32 :

| Valeur | Nom | Action |
|---|---|---|
| `0x01` | `RG_STM32_CMD_ACK_ALERT` | Acquitte l'alerte matérielle du MAX17048 (`STATUS` + `CONFIG.ALRT`) |
| `0xA5` | `RG_STM32_CMD_POWER_OFF` | Extinction propre : temporisation de 150 ms puis `KEEP_ON = LOW` |

### Registre `0x03` — Seuil d'alerte SOC (1 octet, lecture/écriture)

- Plage valide : **`1` à `32 %`** (valeurs hors plage ignorées en écriture).
- Valeur par défaut au démarrage : **`10 %`**.
- Met à jour le registre matériel `CONFIG.ATHD = 32 - seuil` du MAX17048.

### Séquence de transaction I2C (lecture batterie)
1. **START**
2. Write `0x42 << 1 | 0` (`0x84`) → ACK
3. Write `0x01` (sélection du registre batterie) → ACK
4. **REPEATED START**
5. Write `0x42 << 1 | 1` (`0x85`) → ACK
6. Read **8 octets** (`data[0] .. data[7]`), **NACK** sur le dernier octet
7. **STOP**

---

## 3. Comment fonctionne et comment créer un registre I2C à la main

### Principe d'un registre I2C
Il n'existe pas de « registre matériel magique » dans un esclave I2C. Un registre est simplement un **numéro sur 1 octet** (`0x00`, `0x01`, `0x02`, etc.) qui correspond à une **variable ou un tableau en RAM** dans ton STM32, exactement comme des boîtes aux lettres numérotées :
- L'ESP32 envoie d'abord le numéro de la boîte qu'il veut consulter (ici `0x01`).
- Puis il demande les octets contenus dans cette boîte (ici **8 octets**).

### Schéma de dialogue simple

```text
ESP32-S3 (Maître)                         STM32F103 (Esclave 0x42)
-----------------                         ------------------------
1. Envoie 1 octet : [0x01]       ----->   Mémorise reg_courant = 0x01

2. Demande 8 octets              ----->   Regarde reg_courant (c'est 0x01)
   Reçoit [b0 b1 b2 b3 b4 b5 b6 b7] <---  Envoie les 8 octets de trame_batterie
```

### Les 4 éléments à écrire toi-même
Que tu utilises **STM32 HAL** ou **Arduino (`Wire`)**, le mécanisme reste exactement le même :

1. **Une variable pour le registre sélectionné**  
   Déclare une variable globale `volatile uint8_t reg_courant`. Elle sert uniquement à retenir le dernier numéro de registre envoyé par l'ESP32.
2. **Un tableau tampon par registre**  
   Par exemple `uint8_t trame_batterie[8]` pour le registre `0x01`. Tu remplis ce tableau **dans ta boucle principale** (`loop()` / `while (1)`) à chaque nouvelle lecture du MAX17048 — **jamais** dans l'interruption I2C.
3. **La fonction de réception (RX / `onReceive`)**  
   - Le **1er octet** reçu par l'I2C est le numéro de registre → stocke-le dans `reg_courant`.
   - S'il y a **d'autres octets** à la suite dans la même transaction (pour un futur registre en écriture, comme `0x02`), ils correspondent à la valeur à écrire dans ce registre.
4. **La fonction d'envoi (TX / `onRequest`)**  
   Fais simplement un `switch (reg_courant)` :
   - `case 0x01` : renvoie les **8 octets** de `trame_batterie`.
   - `default` : renvoie `0x00` (pour éviter de bloquer le bus si un registre inconnu est demandé).

### Comment ajouter un nouveau registre plus tard
1. Choisis un numéro libre dans la table (ex. `0x03`).
2. Crée la variable ou le tableau de données correspondant en RAM (mis à jour dans la boucle principale).
3. Ajoute un nouveau `case 0x03:` dans le `switch (reg_courant)` de ta fonction d'envoi (et de réception si le registre est accessible en écriture).

### Les 3 règles d'or / pièges à éviter
1. **Rien de lent dans les interruptions I2C** : pas de `delay()`, pas de `printf()`/`Serial`, et surtout **pas de lecture I2C du MAX17048** dans les callbacks. L'ESP32 a un timeout de **50 ms** ; les callbacks doivent se limiter à lire `reg_courant` ou copier un tableau déjà prêt.
2. **Copie atomique du tableau** : construis d'abord la nouvelle trame et son CRC dans un tableau local `tmp[8]`, puis désactive brièvement les interruptions le temps de copier les 8 octets dans `trame_batterie`. Sans ça, l'ESP32 pourrait lire 4 anciens octets + 4 nouveaux octets et rejeter le CRC.
3. **Ne pas toucher à `TRIG_HAPTIC` (`PA2`)** : l'ESP32-S3 pilote déjà le `DRV2605L` directement en I2C (`0x5A` avec repli auto sur `0x5B`). Configure `PA2` en **`INPUT_PULLDOWN`** (ou `OUTPUT` à `LOW`) pour éviter tout état flottant.

---

## 4. Format de la trame Batterie — Registre `0x01` (8 octets)

| Offset | Champ | Type | Description |
|---|---|---|---|
| `0` | `magic` | `uint8_t` | Identifiant fixe de trame : **`0xA5`** |
| `1` | `version` | `uint8_t` | Version du protocole : **`0x01`** |
| `2` | `flags` | `uint8_t` | Champ de bits d'état (voir ci-dessous) |
| `3` | `soc_int` | `uint8_t` | Pourcentage entier de charge (`0` à `100`, borné) |
| `4` | `vbat_mv_lo` | `uint8_t` | Tension batterie en **mV**, octet faible (**little-endian**) |
| `5` | `vbat_mv_hi` | `uint8_t` | Tension batterie en **mV**, octet fort (**little-endian**) |
| `6` | `soc_frac` | `uint8_t` | Partie fractionnaire du pourcentage (`1/256 %`, ex. `0x80` = `0,5 %`) |
| `7` | `crc8` | `uint8_t` | **CRC-8/SMBus** calculé sur les octets `0..6` |

### Détail du champ `flags` (offset `2`)

| Bit | Masque | Nom | Description |
|---|---|---|---|
| `0` | `0x01` | `PRESENT` | `1` = batterie présente / MAX17048 valide, `0` = absente/erreur |
| `1` | `0x02` | `CHARGING` | `1` = charge détectée via `CRATE` (hystérésis `+1,5 / -1,5 %/h`), `0` = décharge |
| `2` | `0x04` | `LOW_ALERT` | `1` = alerte batterie faible (SOC ≤ seuil, `Vbat ≤ 3,45 V` ou `BATT_ALRT` actif) |
| `3` | `0x08` | `CRITICAL_ALERT` | `1` = alerte batterie critique (SOC ≤ 5 % ou `Vbat ≤ 3,30 V`) |
| `4` | `0x10` | `SHUTDOWN_PENDING` | `1` = décharge profonde persistante, arrêt propre ESP32 demandé |
| `5` | `0x20` | `HW_ALRT_PIN` | `1` = broche matérielle `BATT_ALRT` (`PB12`, active LOW) tirée à la masse |
| `6..7` | `0xC0` | `RESERVED` | Doit être à `0` |

### Conditions de validation côté ESP32-S3
La trame est **rejetée** si :
- `data[0] != 0xA5`
- `data[1] != 0x01`
- `data[3] > 100`
- `crc8_smbus(data, 7) != data[7]`

Décodage appliqué par Astro-Go :
```c
present          = (data[2] & 0x01) != 0;
charging         = (data[2] & 0x02) != 0;
low_alert        = (data[2] & 0x04) != 0;
critical_alert   = (data[2] & 0x08) != 0;
shutdown_pending = (data[2] & 0x10) != 0;
level            = fminf(100.f, (float)data[3] + (float)data[6] / 256.f); // %
volts            = (float)((uint16_t)data[4] | ((uint16_t)data[5] << 8)) * 0.001f; // V
```

> L'indicateur batterie faible (`RG_INDICATOR_POWER_LOW`) et l'OSD en jeu s'activent si `present && !charging && (level <= 10.0% || low_alert || critical_alert || hw_alrt_pin)`.
> **Note firmware Astro-Go v1.0.0-nightly** : côté ESP32-S3, `charging` suit exclusivement la détection instantanée du câble USB (`rg_system_usb_data_connected()`, timeout `250 ms` au débranchement) afin d'éviter l'inertie de `CRATE` (`FLAG_CHARGING` `0x02`) au retrait du câble.
> Dans la barre de statut d'Astro-Go, la jauge s'affiche avec une bordure **cyan**, un remplissage **vert émeraude** et un **éclair doré** lorsque `charging == true`, et en **rouge** si `!charging && (low_alert || critical_alert || level <= 20%)`.
> Lorsque `present && !charging && shutdown_pending`, l'ESP32 déclenche `rg_system_shutdown()` (sauvegarde, démontage SD, puis envoi de `RG_STM32_CMD_POWER_OFF` dans `REG_CONTROL`).

### Politique d'alertes, détection de charge et coupure de sécurité (STM32)

- **Détection de charge (`CRATE`, registre `0x16` du MAX17048)** : les broches `D1/D2` de l'IP2312 étant non connectées sur le PCB V2.1.0, le STM32 utilise le taux de variation de charge (`0,208 %/h` par LSB) avec hystérésis :
  - Passage en **charge** : `CRATE >= +1,5 %/h`
  - Passage en **décharge** : `CRATE <= -1,5 %/h`
- **Alerte matérielle `BATT_ALRT` (`PB12`, `INPUT_PULLUP`, open-drain actif LOW)** :
  - Seuil SOC matériel `CONFIG.ATHD` = **`10 %`** (modifiable via le registre `0x03`, `1..32 %`)
  - Seuil tension basse matériel `VALRT.MIN` = **`3,40 V`** (`VALRT.MAX` = `5,10 V`)
  - Le drapeau `RI` (reset du MAX17048) est acquitté automatiquement au démarrage et après reset.
  - En charge, lorsque `SOC >= seuil + 2 %` et `Vbat >= 3,55 V`, l'alerte matérielle est relâchée automatiquement.
- **Hystérésis logicielle (hors charge)** :
  - `LOW_ALERT` : activation si `BATT_ALRT` actif, `STATUS.HD/VL`, `SOC <= seuil` ou `Vbat <= 3,45 V` ; désactivation si `!BATT_ALRT`, `SOC >= seuil + 2 %` et `Vbat >= 3,55 V`.
  - `CRITICAL_ALERT` : activation si `SOC <= 5 %` ou `Vbat <= 3,30 V` ; désactivation si `SOC >= 7 %` et `Vbat >= 3,40 V`.
- **Protection décharge profonde** :
  - Condition critique : hors charge et (`Vbat <= 3,15 V` ou [`SOC <= 1 %` et `Vbat <= 3,25 V`]).
  - **2 cycles consécutifs (~4 s)** : `SHUTDOWN_PENDING = 1` → l'ESP32 sauvegarde, démonte la carte SD et écrit `0xA5` dans `0x02` (`KEEP_ON = LOW` après 150 ms).
  - **5 cycles consécutifs (~10 s)** : coupure matérielle autonome de sécurité par le STM32 (`KEEP_ON = LOW`) même sans réponse de l'ESP32.
  - Réarmement immédiat du compteur en charge ou si `Vbat >= 3,35 V`.

---

## 5. Spécification du CRC-8/SMBus et vecteur de test

Le CRC sert à vérifier que les 7 premiers octets n'ont pas été corrompus sur le bus I2C.

### Paramètres
- **Polynôme** : `0x07` ($x^8 + x^2 + x + 1$)
- **Valeur initiale** : `0x00`
- **Réflexion entrée/sortie** : `false` / `false` (MSB-first)
- **XOR final** : `0x00`

### Principe en 4 étapes
1. Pars avec `crc = 0x00`.
2. Pour chaque octet `data[i]` (de `i = 0` à `6`), fais `crc = crc ^ data[i]`.
3. Répète **8 fois** (un décalage par bit) :
   - Si le bit de poids fort (`crc & 0x80`) vaut `1`, décale d'un bit à gauche puis fais un XOR avec `0x07` : `(crc << 1) ^ 0x07`.
   - Sinon, décale simplement d'un bit à gauche : `crc << 1`.
4. La valeur finale de `crc` (sur 8 bits) est l'octet `data[7]`.

Formule de référence côté ESP32-S3 :
```c
static uint8_t crc8_smbus(const uint8_t *data, size_t len)
{
    uint8_t crc = 0x00;
    for (size_t i = 0; i < len; ++i)
    {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b)
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
    }
    return crc;
}
```

### Exemple de référence (trame de test vérifiée)
Pour **`3,850 V`**, **`74,5 %`**, en charge (`PRESENT | CHARGING`) :

| Offset | Champ | Valeur | Signification |
|---|---|---|---|
| `0` | `magic` | `0xA5` | Magic byte |
| `1` | `version` | `0x01` | Version 1 |
| `2` | `flags` | `0x03` | `PRESENT (0x01) \| CHARGING (0x02)` |
| `3` | `soc_int` | `0x4A` | `74` % |
| `4` | `vbat_mv_lo` | `0x0A` | `3850 = 0x0F0A` (octet faible) |
| `5` | `vbat_mv_hi` | `0x0F` | `3850 = 0x0F0A` (octet fort) |
| `6` | `soc_frac` | `0x80` | `128 / 256 = 0,5` % |
| `7` | `crc8` | **`0xC4`** | CRC-8/SMBus exact sur les octets `0..6` |

Trame complète prête à tester :
```text
A5 01 03 4A 0A 0F 80 C4
```

> **Astuce** : tu peux d'abord mettre ces 8 octets en dur dans `trame_batterie` pour tester ta communication I2C avant même de brancher le MAX17048. Si tout est bon, Astro-Go affichera une batterie **bleu clair à 74 % / 3,85 V**.

---

## 6. Checklist de test étape par étape

1. **Valider l'esclave I2C et le registre `0x01`** : réponds avec la trame fixe `A5 01 03 4A 0A 0F 80 C4` quand `reg_courant == 0x01`, puis vérifie qu'Astro-Go affiche l'icône batterie **bleu clair** à ~74 %.
2. **Valider ton calcul de CRC-8** : fais calculer le CRC par ta propre fonction sur `{0xA5, 0x01, 0x03, 0x4A, 0x0A, 0x0F, 0x80}` et vérifie qu'elle retourne bien **`0xC4`**.
3. **Brancher les vraies mesures du MAX17048** : dans ta boucle principale, lis la tension et le pourcentage sur `I2C1`, remplis un tableau local `tmp[8]`, calcule `tmp[7]` avec ton CRC-8, puis copie `tmp` dans `trame_batterie` de manière atomique.
