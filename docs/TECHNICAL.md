# Technical notes

How the project works inside, for whoever wants to change it. To build and play, the [README](../README.md) is enough.

- [Building](#building)
- [Folders](#folders)
- [Files](#files)
- [The graft](#the-graft)
- [What `program_fixes.py` corrects](#what-program_fixespy-corrects)
- [What `build_hypersfa.py` changes in the engine](#what-build_hypersfapy-changes-in-the-engine)
- [Replays and testing](#replays-and-testing)

## Building

Steps:

1. Creates the folders, checks that the games and LLVM-MinGW are there, and creates the Python environment.
2. Makes the graft with HSFA and saves it in `graft`. If it is already saved, it does nothing.
3. Extracts Hyper's audio.
4. Phase 1: Hyper MAX data.
5. Phase 2: native code.
6. Phase 3: `game\HyperSFAMax.exe`.

Options:

- `-From N` and `-To N` run only some of the steps. With new tools, `-From 4`; `-From 6` rebuilds only the exe.
- `-Console` builds the exe with a console, for diagnostics.
- `-Dev` builds `HyperSFAMax-dev.exe`, with DEV in the title of its window, to tell it from the released one. It is on by itself when the folder's name ends in `-dev`; `-Dev:$false` turns it off.
- `-RebuildGraft` runs HSFA again.
- `-Repo` uses another copy of the engine instead of `third_party\alpha-anthology`.
- `-Root` builds in another folder instead of the repository's.
- `-SourceMedia`, `-SourceHsfa` and `-SourceToolchain` copy from those folders whatever is missing.

## Folders

The script creates them inside the repository's folder. Git ignores them, so your games and what is built from them are never uploaded.

| Folder | Contents |
|---|---|
| `media` | games: anthology-usa.iso, alpha3-max-usa.iso, sfa3.zip |
| `graft` | saved result of HSFA |
| `endings` | the MAX characters' endings, from the PSP ISO |
| `toolchain\llvm-mingw` | compiler |
| `venv` | Python environment for these scripts |
| `build` | intermediate files: gen and compiler objects |
| `game` | **the game**: HyperSFAMax.exe, SDL3.dll, config.ini, controls.ini and data\hyper-max (with audio) |
| `logs` | logs |
| `hsfa`, `hsfa_out` | HSFA and its build. Only step 2 uses them |

## Files

| File | What it is for |
|---|---|
| `hypermax.ps1` | everything, in 6 steps |
| `patch_hsfa.py` | temporary changes to HSFA so the 4 MAX characters have Arcade mode; the script undoes them itself |
| `save_graft.py` | saves the result of HSFA in `graft` |
| `prepare_hypermax_audio.py` | Hyper's audio, from the PS2 ISO |
| `extract_endings.py` | takes the MAX characters' endings from the PSP ISO |
| `max_endings.py` | converts them for the arcade engine |
| `ending_pictures.py` | the pictures those endings have only on the PSP |
| `prepare_hypermax_data.py` | phase 1: `data\hyper-max`, from the graft and the fixes |
| `program_fixes.py` | the fixes to the game's program |
| `hypersfa\generate_hypermax_native.py` | phase 2: native code |
| `hypersfa\edge_sites.py` | phase 2: the 69 places in the program that used the 4:3 edge and use the visible edge in 16:9 |
| `hypersfa\build_hypersfa.py` | phase 3: the exe. It also patches the engine |
| `hypersfa\widescreen_patch.py` | the 16:9 changes to the engine |
| `hypersfa\hypersfa_main.cpp` | the exe's program: window, menu and settings |
| `hypersfa\rewind.h` | the rewind |
| `hypersfa\stages.h` | the stage cheats |
| `hypersfa\config_file.h`, `hypersfa\controls_file.h` | `config.ini` and `controls.ini` |
| `hypersfa\training.h`, `hypersfa\menu_font.h` | training mode and the lettering of its menu |
| `hypersfa\closing_message.h` | the message at the end of the endings |
| `hypersfa\pad_thread.h` | controllers on their own thread |
| `review_replays.py`, `pack_tests.ps1` | testing tools |
| `third_party` | the engine, HSFA and the Windows libraries, in the exact versions used (see [its README](../third_party/README.md)) |

## The graft

HSFA, by Rickow, puts the four PSP characters into the CPS-2 version of Hyper. That happens once: `save_graft.py` gathers the result (program, graphics, tables, voices and code maps, about 125 MB) in `graft`, with the SHA-256 of every file. Steps 3 to 6 only read that folder, so `hsfa` and `hsfa_out` can be deleted afterwards. They are only needed again to redo the graft with a new HSFA version.

`patch_hsfa.py` is needed because HSFA's grafted Arcade was written for a single MAX character. With all four:

1. **Arcade data.** Their values are completed in the 15 tables that only had Eagle's, and the writes are limited to the characters chosen with `-ArcadeMax` (`26,27,2d,2e`).
2. **Room in T4.** The full roster tables overlapped the Arcade ones. The Arcade areas are now: dialogues `$7D0000`, prologue `$7E8000`, stages `$7EE000`, WINNER `$7F0000` and the four bios at `$7FC000`. `program_fixes.py` uses part of `$7F2000-$7FBFFF`.
3. **Arcade select.** The four can be chosen in Arcade and when continuing.
4. **Name on the map.** The vertical name column is relocated and uses Hyper's tile codes.

## What `program_fixes.py` corrects

It runs inside step 4, on the graft's program and graphics:

- **Damage to Yun and Ingrid:** 7 per-character tables had 40 slots and these two read outside them. They now have 48; the new slots use Ryu's value.
- **Victory icon:** recorded when the round closes, even if the winner does not get to pose.
- **Colors of the scenes before Bison (Balrog, Juni and Juli):** the MAX characters wore Ryu's palette and Balrog, Bison's, until the round began.
- **Eagle's eyes on the victory screen:** their layer was missing. They are now the PSP's, iris included.
- **Borrowed ending:** Zangief was drawn in pieces and Honda with someone else's art.
- **Prologues:** the pages Eagle, Yun and Ingrid were missing are back.
- **Versus RESULT:** matches with MAX characters were added to other characters' rows. They now count only in the totals per player.
- **Cries and KO of the MAX characters:** each uses their own Alpha 3 MAX recordings instead of Ryu's.
- **Mute voices of the Alpha 1 and 2 versions:** they use the same character's Alpha 3 voice.
- **Select screen ribbons:** they show the MAX names.
- **Round lost to the CPU:** the CPU poses with the WIN sign before the next round.
- **"WINNER: EAGLE" on the victory screen:** the vertical text of the 4 MAX characters is drawn correctly.
- **Blocked specials and supers:** they do reduced damage (1/4, 1/8 or 1/16 depending on both ISMs).
- **"?" slots:** they change every 4 frames.
- **Alpha 1 and 2 versions drawn in pieces:** HSFA's copy of the table that says whose graphics a fighter uses had 48 slots instead of 128, so the Alpha 2 Gold versions used the other player's. Five more tables per version were extended as well.
- **The four MAX characters' own endings** (`max_endings.py`): the PSP's. Maki's, Eagle's and Yun's are reworks of Guy's, Zangief's and Fei Long's. The MAX actors' behaviours ($4B52-$4B57, $4F19), present in HSFA but never called, are connected here. The scripts, the actors, the texts and the sprite palettes come from the user's own disc in step 4; the backgrounds, the animations and the code were already in the program. The drawings only the PSP has (`ending_pictures.py`: the four closing pictures, Yun and Yang's, and Rose, the Psycho Drive, the monk and Ingrid in her ending) come from the disc too: the tiles go in an unused part of `graphics.bin`.
- **Endings of the Alpha 1 and 2 versions:** the fighter fell to pieces for a moment when the ending changed from the winning pose to its own Alpha 3 animations (Sagat, Birdie, Gen). The graphics now change at the same time.
- **THANK YOU at the end of every ending** (`hypersfa\closing_message.h`): the closing picture had an empty band below. When the last credits have left it, a message comes in, written with the game's own alphabets. Most of those pictures now stay a bit longer (28 scripts, `program_fixes.py`), so that it can be read for about three seconds in all of them.
- **Training:** guard at any height, life that goes down during the combo, and the dummy's roll.

The 4 MAX characters have no theme of their own here: they use those of Birdie (Eagle), Guy (Maki), Gen (Yun) and Rose (Ingrid). They can be changed in `config.ini`, section `[music]`; almost every Alpha 3 track is the character number + 9 (Ryu 0 = track 9).

## What `build_hypersfa.py` changes in the engine

- **Arcade and T4 window** (`native_game.cpp`): Arcade hooks according to the fingerprint, and T4 up to `$800000`.
- **MAX music and cries** (`hyper_audio_backend.h`, `hyper_audio.cpp`).
- **Controllers** (`pad_thread.h`): connecting one no longer freezes the game. If a loop takes more than 1/4 of a second, `pauses.log` (next to the exe) says where the time went.
- **Quick copy of the state** (`native_game.h`, `native_game.cpp`), for the rewind (`rewind.h`).
- **MAX slot background** on the select screen (`ro3_resources.cpp`).
- **16:9** (`widescreen_patch.py`): sides of the stages read from the stage map, Arcade screens composed across the full width, camera from end to end in every stage (only Akuma's cave, Vega's columns and Sagat's statue stop 8, 32 and 40 pixels earlier), and bands, sparks and super backgrounds up to the edge. In the endings, stages are shown whole, illustrations are mirrored beyond the original edge, and faces and figures that ended cut go with the new one. In the dialogues, the dark bands cross the whole screen and the faces go with the edges.

## Replays and testing

Every session records itself: on closing the game it stays in `replays\last.hrep`.

```powershell
cd game
.\HyperSFAMax.exe --replay replays\last.hrep
.\HyperSFAMax.exe --replay replays\last.hrep --replay-pause-at 5400     # freezes at frame 5400
.\HyperSFAMax.exe --replay replays\last.hrep --capture 1125-1145 --headless
```

- F4, F9, F8, F12 and F7 work during a replay, and holding **TAB** plays it 8 times faster. When it ends the game freezes; F9 goes on live from there.
- `--capture A-B` saves the picture and sprite list of each frame in the range (`all` for everything, with `--capture-every N`). With `--headless` there is no window or sound and it closes by itself.
- A replay can go out of sync if the game's program changes between versions.

`review_replays.py` runs every replay in `game\replays\tests` and leaves contact sheets in `game\review\index.html`:

```powershell
venv\Scripts\python.exe review_replays.py
```

The game can also play Arcade by itself, to check a character's screens:

```powershell
.\HyperSFAMax.exe --auto-fighter 27 --auto-fights 30 --auto-from 9          # Maki's ending; hold TAB to go faster
```

`--auto-fighter`: 00 Ryu ... 24, 26 Eagle, 27 Maki, 2d Yun, 2e Ingrid; also the older versions, 30-3c Alpha 1, 40-5d Alpha 2 and 60-7e Alpha 2 Gold (68 is Alpha 2 Gold Birdie). `--auto-fights 30` goes through the whole Arcade. Adding `--auto-from 9` skips the middle fights: after the first one it goes almost straight to Bison, to check an ending in less than half the time. With `--auto-rival 2e` and a replay that enters Versus, it also picks player 2.

### Diagnostics

Build with `-Console`, then:

```powershell
$env:CPS2RECOMP_PC_HISTORY = "1"   # last 64 places of the CPU if it jumps to something that is not an instruction
$env:CPS2RECOMP_UNMAPPED = "1"     # reads and writes to empty addresses (those of 8040E0 are normal)
.\HyperSFAMax.exe *> ..\logs\exe.txt
```

With `--headless`, `HYPERSFA_RAM_LOG=file` stores the 64 KB of RAM of every frame.

## Stages left out

- Stages 12 and 14, spares of Chun-Li's and Sodom's, are left out: no fighter uses them and they add nothing. They have the same maps and colors as 04 and 06; 12 only has its far layer misplaced.
