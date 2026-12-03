# Mewgenics - Dr. Beanies' Live Lab / Живая Лаборатория доктора Бини v1.0

Hand-drawn in-game live laboratory overlay (`version.dll`, zero `.exe`) for **Mewgenics** (Steam build `25143593`). Available in two builds under **Releases**:
- **English (`Mewgenics-GeneticsLab-v1.0.zip`)**: pure EN-only build (`-DMEW_EN_ONLY=1`), zero Cyrillic strings.
- **Russian + English (`Mewgenics-GeneticsLab-RU-v1.0.zip`)**: bilingual `RU | EN` build with instant language toggle.

![Dr. Beanies' Live Lab v1.0 for Mewgenics](docs/screenshots/mod_01_live_house_en.png)

## Features (v1.0)

- **Live House (instant, no restart)**: Secret Special Stray Vat (spawn `Isaac`, `Edmund`, `Mothman`, `Bigfoot`, `Nessie`, `Bunny`, `Dog`, `Pig`, `Slenderman`, `Tyler` outside your house), live `+500 Coins` and `+200 Food` straight into the House HUD, Random Loot Drop, Upgrade All Rooms, Max NPC Favor, Trigger House Boss Rush, Cycle Chapter Weather, and Unlock All Adventure Content.
- **Battle Chaos (instant in combat)**: live `mutate` on the arena, `swagout` top gear, `takeover` enemies and bosses, `999` God Mode, Chaos WTF, All Enemies 1 HP, Kill All, Instant Win, and Clean Photo / No-HUD mode.
- **3 Vat Breeding Lab & Graveyard Reanimator**: real Wright inbreeding % computed straight from your campaign `files.pedigree` tree (`0.0% CLEAN` green vat vs `INBREEDING RISK` red vat), 7-stat offspring forecast, move breeding pair to Attic, Elite 7+ pair boost, Cure All House illnesses, and Reanimator to return fallen or archived cats onto Floor 1.
- **Safety & Steam Deck**: 3 offline SQLite save backup slots, automatic `Alt+0` rollback to pre-edit snapshot, and `80% / 100%` scale for Steam Deck (`1280x800`).

## Screenshots

| Live House (+500 Coins, Isaac Spawn) | Battle Chaos over Act I Alley |
| :---: | :---: |
| ![Live House overlay](docs/screenshots/mod_01_live_house_en.png) | ![Battle Chaos overlay](docs/screenshots/mod_02_battle_chaos_en.png) |

| Live Mutate & Swag Out in Combat | 3 Vat Lab (25.0% Inbreeding Risk) |
| :---: | :---: |
| ![Live Mutate and Swag Out](docs/screenshots/mod_03_battle_mutated_en.png) | ![3 Vat Lab real pedigree](docs/screenshots/mod_04_3vat_risk_en.png) |

| Steam Deck 80% Scale (0.0% Clean) | Русская версия (Живой дом) |
| :---: | :---: |
| ![Steam Deck 80% clean bloodline](docs/screenshots/mod_05_deck80_en.png) | ![Живой дом на русском](docs/screenshots/mod_01_live_house_ru.png) |

## Install / Установка

### Windows
1. Close `Mewgenics`.
2. Download `Mewgenics-GeneticsLab-v1.0.zip` (EN) or `Mewgenics-GeneticsLab-RU-v1.0.zip` (`RU | EN`) from [Releases](https://github.com/neoru-droid/mewgenics-mod-ru/releases/latest).
3. Copy `version.dll` next to `Mewgenics.exe`.
4. Launch the game and press `F1` or `F2` (`ESC` closes, `Alt+0` rolls back save edits).

### Steam Deck / Linux (Proton)
1. Run `sh install-steamdeck.sh` from the unpacked archive.
2. Add to Steam Launch Options:
   ```text
   WINEDLLOVERRIDES="version=n,b" %command%
   ```

### Uninstall / Удаление
Delete `version.dll` from the Mewgenics game folder. Game files are never modified.

## Cheat Engine Table (+44)

Available under **Releases** as `Mewgenics_v1.0.CT` (EN) and `Mewgenics_RU_v1.0.CT` (RU) for Cheat Engine 7.5+ (Steam build `25143593`, AOB-only, clean disable):
- **Combat Cheats (5):** Unlimited HP / God Mode, One-Hit Kill, Unlimited Mana, Unlimited Moves, Unlimited Attacks & Actions.
- **Active Cat Stats (7):** Live editable HP, Max HP, Shield, Mana, Max Mana, Move Points, Action Points.
- **House & Progression (10):** Live Coins & Food pointers, +500 Coins, +200 Food, Random Loot, Upgrade All Rooms, Max NPC Favor, 4 House Bosses, 4 Chapter Weathers, Unlock All Content.
- **Secret Special Strays (10):** 1-click spawn Isaac, Edmund, Mothman, Bigfoot, Nessie, Bunny, Dog, Pig, Slenderman, Tyler.
- **Battle Chaos & Console (12):** Mutate Cat (6 parts), Top Gear, Takeover toggle, 999 Stats, Chaos, Enemies 1 HP, Kill All, Instant Win, No-HUD toggle, Zoom Out, Complete Adventure, Custom Command Runner.

| Cheat Engine Table (EN, +44) | Таблица Cheat Engine (RU, +44) |
| :---: | :---: |
| ![Cheat Engine Table EN](docs/screenshots/ct_01_table_en.jpg) | ![Таблица Cheat Engine RU](docs/screenshots/ct_01_table_ru.jpg) |

## Building from Source

Requires `x86_64-w64-mingw32-gcc` (MinGW-w64), `curl`, and `unzip` (macOS, Linux, or MSYS2 on Windows). `build.sh` fetches the official SQLite `3.49.1` amalgamation (`sqlite-amalgamation-3490100.zip`), verifies its SHA-256, and compiles `build/version.dll`:

```sh
./build.sh en   # EN-only build (-DMEW_EN_ONLY=1, matches Nexus / EN zip)
./build.sh ru   # bilingual RU | EN build
```

Technical notes:
- Offline DLL with zero network, shell, or registry calls (PE imports: `KERNEL32.dll`, `USER32.dll`, `GDI32.dll`, `gdiplus.dll`, UCRT).
- `src/version_proxy.c` forwards standard Windows `version.dll` exports from `%SystemRoot%\System32\version.dll`.
- `src/mew_live.c` resolves the game's built-in console inside `Mewgenics.exe` and hooks the `GDI32.dll!SwapBuffers` IAT entry so queued commands execute on the main game thread.
- `src/mew_save.c` reads and backs up local SQLite campaign saves under `%APPDATA%\Glaiel Games\Mewgenics\`.
- `MEW_LAB_QA=1` in `src/mew_overlay.c` is an opt-in local test harness flag (disabled by default; untouched unless the environment variable is explicitly set).

## VirusTotal & SHA-256

| File | Result | SHA-256 | Report |
| :--- | :---: | :--- | :--- |
| `Mewgenics-GeneticsLab-v1.0.zip` (EN) | 0 / 67 | `2e5970e052abc0130fe28bea879b5c341728a6a7b394af93f2b8b491a0771377` | [Open](https://www.virustotal.com/gui/file/2e5970e052abc0130fe28bea879b5c341728a6a7b394af93f2b8b491a0771377) |
| `version.dll` (inside EN ZIP) | 0 / 69 | `ee4079e581dba6dddcc891238194818c014027d4436e2cc5c51df47fad913f7b` | [Open](https://www.virustotal.com/gui/file/ee4079e581dba6dddcc891238194818c014027d4436e2cc5c51df47fad913f7b) |
| `Mewgenics-GeneticsLab-RU-v1.0.zip` (RU \| EN) | 0 / 50 | `8971610a1879d0688e875d828955b89d2d82ebaa17a817e3b8c4c73f1fb8ef6f` | [Open](https://www.virustotal.com/gui/file/8971610a1879d0688e875d828955b89d2d82ebaa17a817e3b8c4c73f1fb8ef6f) |
| `Mewgenics_v1.0.CT` (EN, +44) | 0 / 54 | `56b10cfe9b469df7a942b3169a176998aa0ca7ac65d252ca1e7a86b73c230902` | [Open](https://www.virustotal.com/gui/file/56b10cfe9b469df7a942b3169a176998aa0ca7ac65d252ca1e7a86b73c230902) |
| `Mewgenics_RU_v1.0.CT` (RU, +44) | 0 / 61 | `58e38f17a968ae6c86477c092749e831a3410506ae6eeb18ade25396edf1ff79` | [Open](https://www.virustotal.com/gui/file/58e38f17a968ae6c86477c092749e831a3410506ae6eeb18ade25396edf1ff79) |

- Storefront / Витрина: [neoru-droid.github.io/games/mewgenics/](https://neoru-droid.github.io/games/mewgenics/) ([English](https://neoru-droid.github.io/en/games/mewgenics/))
