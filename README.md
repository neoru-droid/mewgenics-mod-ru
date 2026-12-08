<!-- NEORU_EN_START -->
[Русский ↓](#user-content-ru) · [English Showcase](https://neoru-droid.github.io/en/games/mewgenics/)

# Mewgenics - Dr. Beanies' Live Lab v1.0.1

Hand-drawn in-game genetics lab and sandbox overlay (`version.dll`) for **Mewgenics** (verified on Steam build `25143593`), plus Cheat Engine tables (`.CT`). All builds and updates are open to everyone; support on [Boosty](https://boosty.to/cd_tixo) is completely voluntary.

**[Video demo, screenshots & download on the Showcase](https://neoru-droid.github.io/en/games/mewgenics/)**

Mirror: [GitHub Releases](https://github.com/neoru-droid/mewgenics-mod-ru/releases/latest) · Optional support & patch alerts: [Boosty](https://boosty.to/cd_tixo/posts/8fb89d6d-0b76-487c-90c8-7f8bb467784e)

Included packages:
- **English (`Mewgenics-GeneticsLab-v1.0.1.zip`)**: English-only build (`-DMEW_EN_ONLY=1`), no Cyrillic strings.
- **Bilingual (`Mewgenics-GeneticsLab-RU-v1.0.1.zip`)**: Russian and English build with instant language switch inside the overlay.
- **Cheat Engine Tables (`Mewgenics_v1.0.CT`, `Mewgenics_RU_v1.0.1.CT`)**: AOB scripts for Cheat Engine `7.5+` with revert on disable.

![Dr. Beanies' Live Lab v1.0.1 - Live House overlay](docs/screenshots/mod_01_live_house_en.png)

## Features

- **Live House (no restart needed)**: Secret Special Stray Vat to spawn `Isaac`, `Edmund`, `Mothman`, `Bigfoot`, `Nessie`, `Bunny`, `Dog`, `Pig`, `Slenderman`, or `Tyler` outside your house, live `+500 Coins` and `+200 Food` straight into the House HUD, random loot drop, upgrade all rooms, max NPC favor, trigger house boss rush, cycle chapter weather, and unlock adventure content.
- **Battle Chaos**: live mutate in combat, top gear loadout, enemy and boss takeover, `999` stats / god mode, chaos mode, all enemies `1 HP`, kill all, instant win, and photo / no-HUD mode.
- **Breeding Lab & Graveyard Reanimator**: real Wright inbreeding percentage computed directly from your campaign `files.pedigree` tree (`0.0% CLEAN` green vat vs `INBREEDING RISK` red vat), 7-stat offspring forecast, move breeding pair to Attic, elite pair boost, cure all house illnesses, and reanimator to return fallen or archived cats onto Floor 1.
- **Save Backups & Steam Deck**: 3 offline SQLite save backup slots, `Alt+0` rollback to the pre-edit snapshot, and `80% / 100%` scale for Steam Deck (`1280x800`).

## Screenshots

| Live House (+500 Coins, Isaac Spawn) | Battle Chaos over Act I Alley |
| :---: | :---: |
| ![Live House overlay with +500 Coins and Isaac Spawn](docs/screenshots/mod_01_live_house_en.png) | ![Battle Chaos overlay over Act I Alley](docs/screenshots/mod_02_battle_chaos_en.png) |

| Live Mutate & Top Gear in Combat | 3-Vat Breeding Lab (25.0% Inbreeding Risk) |
| :---: | :---: |
| ![Live Mutate and Top Gear in combat](docs/screenshots/mod_03_battle_mutated_en.png) | ![3-Vat Lab with real pedigree inbreeding risk](docs/screenshots/mod_04_3vat_risk_en.png) |

| Steam Deck 80% Scale (0.0% Clean Bloodline) | Cheat Engine Table (English) |
| :---: | :---: |
| ![Steam Deck 80% scale showing clean bloodline](docs/screenshots/mod_05_deck80_en.png) | ![Cheat Engine Table in English](docs/screenshots/ct_01_table_en.jpg) |

## Install

### Windows
1. Close `Mewgenics`.
2. Download `Mewgenics-GeneticsLab-v1.0.1.zip` (English) or `Mewgenics-GeneticsLab-RU-v1.0.1.zip` (Russian and English) from [GitHub Releases](https://github.com/neoru-droid/mewgenics-mod-ru/releases/latest).
3. Copy `version.dll` next to `Mewgenics.exe`.
4. Launch the game and press `F1` or `F2` (`ESC` closes the overlay, `Alt+0` rolls back save edits).

### Steam Deck / Linux (Proton)
1. Unpack the archive and run `sh install-steamdeck.sh`.
2. Add to Steam Launch Options:
   ```text
   WINEDLLOVERRIDES="version=n,b" %command%
   ```

### Uninstall
Delete `version.dll` from the Mewgenics game folder. Original game files remain untouched.

## Cheat Engine Table

Available under [GitHub Releases](https://github.com/neoru-droid/mewgenics-mod-ru/releases/latest) as `Mewgenics_v1.0.CT` (English) and `Mewgenics_RU_v1.0.1.CT` (Russian) for Cheat Engine `7.5+` (Steam build `25143593`, AOB scripts with revert on disable):
- **Combat**: god mode, one-hit kill, unlimited mana, moves, attacks, and actions.
- **Active Cat Stats**: live editable HP, max HP, shield, mana, max mana, move points, and action points.
- **House & Progression**: live Coins and Food pointers, `+500 Coins`, `+200 Food`, random loot, upgrade all rooms, max NPC favor, house bosses, chapter weather, and unlock adventure content.
- **Secret Special Strays**: spawn `Isaac`, `Edmund`, `Mothman`, `Bigfoot`, `Nessie`, `Bunny`, `Dog`, `Pig`, `Slenderman`, or `Tyler`.
- **Battle Chaos & Console**: mutate cat parts, top gear, takeover toggle, `999` stats, chaos mode, enemies `1 HP`, kill all, instant win, no-HUD toggle, zoom out, complete adventure, and custom command runner.

## Building from Source

Requires `x86_64-w64-mingw32-gcc` (MinGW-w64), `curl`, and `unzip` (macOS, Linux, or MSYS2 on Windows). `build.sh` fetches the official SQLite `3.49.1` amalgamation (`sqlite-amalgamation-3490100.zip`), verifies its SHA-256, and compiles `build/version.dll`:

```sh
./build.sh en # English-only build (-DMEW_EN_ONLY=1)
./build.sh ru # Bilingual Russian and English build
```

Technical notes:
- Offline DLL with no background network or registry calls (static PE imports: `KERNEL32.dll`, `USER32.dll`, `GDI32.dll`, `gdiplus.dll`, UCRT; clicking a button in the `?` About tab lazily loads `shell32.dll` to open the project page in your default browser).
- `src/version_proxy.c` forwards standard Windows `version.dll` exports from `%SystemRoot%\System32\version.dll`.
- `src/mew_live.c` resolves the game's built-in console inside `Mewgenics.exe` and hooks the `GDI32.dll!SwapBuffers` IAT entry so queued commands execute on the main game thread.
- `src/mew_save.c` reads and backs up local SQLite campaign saves under `%APPDATA%\Glaiel Games\Mewgenics\`.
- `MEW_LAB_QA=1` in `src/mew_overlay.c` is an opt-in local test harness flag (disabled by default unless explicitly set).

## VirusTotal & SHA-256

| File | Result | SHA-256 | Report |
| :--- | :---: | :--- | :--- |
| `Mewgenics-GeneticsLab-v1.0.1.zip` (English) | 0 / 67 | `9c3032e75fb50f7101c82c82514a23a1f126258d750d8f4b4a45ee92ef431b85` | [Open](https://www.virustotal.com/gui/file/9c3032e75fb50f7101c82c82514a23a1f126258d750d8f4b4a45ee92ef431b85) |
| `version.dll` (inside English ZIP) | 0 / 68 | `4e7f24e1a79cbc8403ea56294b47675862a5913f1c611091425863e70ee1efeb` | [Open](https://www.virustotal.com/gui/file/4e7f24e1a79cbc8403ea56294b47675862a5913f1c611091425863e70ee1efeb) |
| `Mewgenics-GeneticsLab-RU-v1.0.1.zip` (Bilingual) | 0 / 67 | `2a49f5a997f9601e2ab0756fd1bce5daec08cc139f4593e7968bcc9f84acf574` | [Open](https://www.virustotal.com/gui/file/2a49f5a997f9601e2ab0756fd1bce5daec08cc139f4593e7968bcc9f84acf574) |
| `version.dll` (inside Bilingual ZIP) | 0 / 67 | `360345e6b226c5fcf127072563ddf572cdda88fdf10cc5d9161e863e6ebf969a` | [Open](https://www.virustotal.com/gui/file/360345e6b226c5fcf127072563ddf572cdda88fdf10cc5d9161e863e6ebf969a) |
| `Mewgenics_v1.0.CT` (English) | 0 / 54 | `56b10cfe9b469df7a942b3169a176998aa0ca7ac65d252ca1e7a86b73c230902` | [Open](https://www.virustotal.com/gui/file/56b10cfe9b469df7a942b3169a176998aa0ca7ac65d252ca1e7a86b73c230902) |
| `Mewgenics_RU_v1.0.1.CT` (Russian) | 0 / 61 | `1942224332a1b004310f570faca7fa44772afe2e639691378f150c856b12d27b` | [Open](https://www.virustotal.com/gui/file/1942224332a1b004310f570faca7fa44772afe2e639691378f150c856b12d27b) |

## Links

- [GitHub Releases](https://github.com/neoru-droid/mewgenics-mod-ru/releases/latest)
- [Game page with demo video and screenshots](https://neoru-droid.github.io/en/games/mewgenics/)
- [Boosty (optional voluntary support)](https://boosty.to/cd_tixo)

Author: **neoru-droid**
<!-- NEORU_EN_END -->

---

<a id="user-content-ru"></a>

# Mewgenics - Живая Лаборатория доктора Бини v1.0.1

Сделал рисованную лабораторию генетики и песочницу (`version.dll`) для **Mewgenics** (проверено на сборке Steam `25143593`) вместе с таблицами Cheat Engine (`.CT`). Все сборки и обновления открыты сразу для всех, поддержка на [Boosty](https://boosty.to/cd_tixo) полностью добровольная.

**[Видео-демо, скриншоты и файлы на витрине](https://neoru-droid.github.io/games/mewgenics/)**

Зеркало: [GitHub Releases](https://github.com/neoru-droid/mewgenics-mod-ru/releases/latest) · Обновления и поддержка: [Boosty](https://boosty.to/cd_tixo/posts/8fb89d6d-0b76-487c-90c8-7f8bb467784e) · [Telegram @neoru_droid](https://t.me/neoru_droid)

В [GitHub Releases](https://github.com/neoru-droid/mewgenics-mod-ru/releases/latest) лежат:
- `Mewgenics-GeneticsLab-RU-v1.0.1.zip` - сборка с переключением русского и английского языка прямо в окне.
- `Mewgenics-GeneticsLab-v1.0.1.zip` - английская сборка.
- `Mewgenics_RU_v1.0.1.CT` и `Mewgenics_v1.0.CT` - таблицы Cheat Engine для версии `7.5+`.

![Живая Лаборатория доктора Бини v1.0.1 - вкладка Живой дом](docs/screenshots/mod_01_live_house_ru.png)

## Что умеет лаборатория

- **Живой дом (без перезапуска):** спавн секретных бродяг у порога дома (`Isaac`, `Edmund`, `Mothman`, `Bigfoot`, `Nessie`, `Bunny`, `Dog`, `Pig`, `Slenderman`, `Tyler`), `+500` монет и `+200` еды сразу в интерфейс дома, случайный лут, улучшение всех комнат, максимальное отношение NPC, запуск босс-раша в доме, смена погоды главы и открытие контента приключений.
- **Боевой хаос:** мутации прямо на арене, выдача топового снаряжения, перехват управления врагами и боссами, статы `999` и бессмертие, режим хаоса, враги с `1 HP`, добивание всех на карте, мгновенная победа и фоторежим без HUD.
- **Лаборатория скрещивания и Реаниматор:** честный расчёт процента инбридинга по Райту из дерева родословной `files.pedigree` (зелёная колба без риска против красной при риске инбридинга), прогноз 7 статов потомства, перенос пары на чердак, усиление элитной пары, лечение болезней по всему дому и возврат погибших или архивных котов на первый этаж.
- **Резервные копии и Steam Deck:** 3 слота локальных копий сохранения SQLite, откат правок сейва по `Alt+0` и масштаб `80% / 100%` под экран Steam Deck (`1280x800`).
- **Таблица Cheat Engine (`Mewgenics_RU_v1.0.1.CT`):** бессмертие, убийство с удара, бесконечная мана, ходы и действия, живые статы активного кота, указатели монет и еды, управление домом, секретные бродяги и запуск консольных команд прямо из Cheat Engine `7.5+`.

## Скриншоты

| Живой дом (монеты, еда, секретные бродяги) | Боевой хаос на аллее I акта |
| :---: | :---: |
| ![Живой дом на русском](docs/screenshots/mod_01_live_house_ru.png) | ![Боевой хаос в бою на русском](docs/screenshots/mod_02_battle_chaos_ru.png) |

| Лаборатория скрещивания (0.0% без риска) | Масштаб 80% для Steam Deck |
| :---: | :---: |
| ![Лаборатория скрещивания с зелёной колбой](docs/screenshots/mod_03_3vat_clean_ru.png) | ![Окно лаборатории на Steam Deck 80%](docs/screenshots/mod_04_deck80_ru.png) |

| Таблица Cheat Engine (русская версия) | Сборка из исходников и EN-версия |
| :---: | :---: |
| ![Таблица Cheat Engine на русском](docs/screenshots/ct_01_table_ru.jpg) | ![Таблица Cheat Engine на английском](docs/screenshots/ct_01_table_en.jpg) |

## Установка и удаление

### Windows
1. Закрой `Mewgenics`.
2. Скачай `Mewgenics-GeneticsLab-RU-v1.0.1.zip` из [GitHub Releases](https://github.com/neoru-droid/mewgenics-mod-ru/releases/latest).
3. Скопируй `version.dll` рядом с `Mewgenics.exe`.
4. Запусти игру и нажми `F1` или `F2` (`ESC` закрывает окно, `Alt+0` откатывает правки сейва).

### Steam Deck / Linux (Proton)
1. Распакуй архив и выполни `sh install-steamdeck.sh`.
2. Добавь в параметры запуска Steam:
   ```text
   WINEDLLOVERRIDES="version=n,b" %command%
   ```

### Удаление
Удали `version.dll` из папки игры. Файлы самой игры не меняются.

## Ссылки

- [Скачать в GitHub Releases](https://github.com/neoru-droid/mewgenics-mod-ru/releases/latest)
- [Страница игры с видео-демо и скриншотами](https://neoru-droid.github.io/games/mewgenics/)
- [Telegram @neoru_droid - обновления и фиксы под патчи](https://t.me/neoru_droid)
- [Поддержать проект на Boosty (добровольно)](https://boosty.to/cd_tixo)

Автор: **neoru-droid**
