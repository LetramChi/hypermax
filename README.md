# Hyper SFA MAX

**Hyper Street Fighter Alpha as a native Windows game, with Eagle, Maki, Yun and Ingrid from Street Fighter Alpha 3 MAX.**

No emulator: the arcade program is translated to native code and built on your PC, from your own games.

![Ingrid against Blanka, in 16:9](docs/images/ingrid.jpg)

| | |
|---|---|
| ![Eagle](docs/images/eagle.jpg) | ![Maki](docs/images/maki.jpg) |
| ![Yun](docs/images/yun.jpg) | ![Character select](docs/images/select.jpg) |

> There is no exe to download. It would contain Capcom's work, so everyone builds their own: a single command does everything (see [How to build it](#how-to-build-it)).

## Features

### The four MAX fighters, complete

- **Eagle, Maki, Yun and Ingrid** can be played in every mode, next to the whole cast of Hyper and its Alpha 1, Alpha 2, Alpha 2 Gold and Alpha 3 versions.
- **Their own Arcade mode**: prologue, map, rivals, dialogues and the endings of the PSP version, drawings included.
- Their own voices and cries, and a CPU that knows how to play them.

| | |
|---|---|
| ![Ingrid's prologue](docs/images/prologue.jpg) | ![Maki's ending](docs/images/ending.jpg) |

### 4:3 or real 16:9

- **4:3** is the default, exactly as the original.
- **16:9** shows more of the stage instead of stretching it: stages, supers, bars, map, dialogues and endings are composed for the whole screen.
- `F2` changes it at any moment.

![The same moment in 4:3 and 16:9](docs/images/aspect.jpg)

### Rewind

Hold `F4` and the fight goes back, up to a minute; let go and play on from there. It works in every mode and on every screen, and can also go on a controller button.

![Rewind](docs/images/rewind.jpg)

### Change the stage without stopping the fight

40 stages to choose from. **CHANGE STAGE NOW** changes it at any moment, from the curtain after the VS screen to the victory pose: life, gauges, time and positions stay as they are.

![The same fight, before and after](docs/images/stage.jpg)

### And also

- **Training** with the PS2 version's menu: dummy actions, guard, recovery, recording and playback, infinite gauges, attack data and input display.
- **Game options** as on PS2: difficulty, damage, timer, speed, rounds and CPU against CPU.
- **Controllers and keyboard** through SDL (XInput, PlayStation and others), for two players. A second player can join at any moment.
- **Settings that can be read**: `config.ini` and `controls.ini` are plain text with every option explained, and change from the game or by hand.
- **Replays**: every session is recorded, and can be watched, frozen and stepped frame by frame.
- **Corrections** to the original combination: damage, colors, voices, endings and more. The list is in the [technical notes](docs/TECHNICAL.md#what-program_fixespy-corrects).

## How to build it

### What you need

- **Windows 10 or 11** (64 bits) and an internet connection the first time.
- **[Python](https://www.python.org/downloads/) 3.10 or later.** In its installer, check *Add python.exe to PATH*.
- **[Git](https://git-scm.com/downloads/win)**, to download the project and its updates.
- **LLVM-MinGW**, the compiler: [`llvm-mingw-20261202-ucrt-x86_64.zip`](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261202). It is only unzipped, not installed.
- **Your own copies of these games:**

| Game | Name the file must have |
|---|---|
| Street Fighter Alpha Anthology (PS2, USA) | `anthology-usa.iso` |
| Street Fighter Alpha 3 MAX (PSP, USA) | `alpha3-max-usa.iso` |
| Street Fighter Alpha 3 (arcade, MAME set) | `sfa3.zip` |

### Steps

1. In PowerShell, go to the folder where you want it (its path must not have spaces) and download the project:

```powershell
git clone https://github.com/LetramChi/hypermax.git
cd hypermax
```

2. Leave the games and the compiler like this:

```
hypermax\
  media\
    anthology-usa.iso
    alpha3-max-usa.iso
    sfa3.zip
  toolchain\
    llvm-mingw\
      bin\
      ...
```

3. Build it. Administrator rights are not needed:

```powershell
powershell -ExecutionPolicy Bypass -File .\hypermax.ps1
```

The first time takes a while. If something is missing, it says what and where. At the end the game is in `game\HyperSFAMax.exe`.

### Updating

```powershell
git pull
powershell -ExecutionPolicy Bypass -File .\hypermax.ps1 -From 4
```

Your settings and controls are kept.

## How to play

`ESC`, or `SELECT` + `START` on the controller, opens the menu; the same button closes it from any page.

![Cheats menu](docs/images/cheats.jpg)

| | Keyboard, player 1 | Keyboard, player 2 | Controller |
|---|---|---|---|
| Move | arrows | W A S D | d-pad or left stick |
| Punches: light, medium, heavy | Z X C | U I O | X Y LB |
| Kicks: light, medium, heavy | V B N | J K L | A B RB |
| Start | Enter | Tab | START |

They are changed in `ESC` > `CONTROLS`, or in `game\controls.ini`.

| Key | What it does |
|---|---|
| ESC | menu |
| F2 | 4:3 / 16:9 / 16:9 with Arcade in 4:3 |
| F4 (held) | rewind |
| F5 | saves the replay in `replays\` |
| F9, F8 | freezes the game; while frozen, next frame |
| F11 | full screen |
| F12 | saves the picture in `screenshots\` |
| F7 | saves the last 3 seconds, frame by frame |

- In Training, `START` opens the training menu. `START` with an attack held is still the taunt.
- `config.ini` and `controls.ini`, next to the exe, can be edited with the game open: it reads them again on going back to its window. Deleting one brings back the original settings.

## Stages

`ESC` > `CHEATS` > `STAGE`. They are numbered 1 to 40 there, in this order (down each column). The code is for the command line: `HyperSFAMax.exe --stage 0c`.

| Code | Stage | Code | Stage | Code | Stage | Code | Stage |
|---|---|---|---|---|---|---|---|
| 00 | RYU | 0a | M.BISON | 16 | CAMMY | 20 | GUILE |
| 01 | KEN | 0b | SAGAT | 17 | EVIL RYU | 21 | FEI LONG |
| 02 | AKUMA | 0c | DAN | 18 | E.HONDA | 22 | DEE JAY |
| 03 | CHARLIE | 0d | SAKURA | 19 | BLANKA | 23 | T.HAWK |
| 04 | CHUN-LI | 0e | ROLENTO | 1a | R.MIKA | 24 | SHIN AKUMA |
| 05 | ADON | 0f | DHALSIM | 1b | CODY | 25 | BALROG (LAS VEGAS) |
| 06 | SODOM | 10 | ZANGIEF | 1c | VEGA | c1 | GREAT WALL |
| 07 | GUY | 11 | GEN | 1d | KARIN | c2 | WATERFALL |
| 08 | BIRDIE | 13 | GEN (CRANE) | 1e | JULI | c3 | ROCKS (NIGHT) |
| 09 | ROSE | 15 | BALROG (FIELD) | 1f | JUNI | c4 | ROCKS (DAY) |

- `c1` to `c4` are the classic ones, for Versus and Training only. The game uses the Great Wall when player 2 is an Alpha 1 version and the waterfall when it is an Alpha 2 one; it never chooses the two of rocks.

## If something goes wrong

- **It does not build:** read the last lines; they say what is missing. The logs stay in `logs`.
- **"MISSING data/..." on opening the game:** build again with `-From 3`.
- **A glitch in the game:** close it and report it with `game\replays\last.hrep`, which holds the whole session, and at what moment it happened. The version is at the bottom right of the menu. A replay holds only the buttons pressed, no game data.

## More

- [Technical notes](docs/TECHNICAL.md): how it works, folders, files, replays and testing tools.
- [Changes in each version](CHANGELOG.md).

## Thanks

This project exists because of the work of others:

- **[HSFA](https://github.com/Rickow/HSFA)**, by Rickow: puts the four MAX fighters into Hyper. Everything starts there.
- **[Alpha Anthology Recomp Redux](https://github.com/Zer0-NexuS/alpha-anthology-recomp-redux)**, by Zer0-NexuS and contributors: the engine, the sound and the base of the 16:9 picture.
- **[CPS2Recomp](https://github.com/tmcleroy/cps2recomp)**, by Tommy McLeroy and contributors: the translation of the arcade program to native code.
- **[MAME](https://www.mamedev.org/)** contributors, whose work on the CPS-2 board is inside CPS2Recomp.
- **Capcom** and the teams who made these games.

The full list is in [CREDITS.md](CREDITS.md).

## License

GPL-3.0 (see [LICENSE](LICENSE)). It is a free fan project for game preservation, not affiliated with or endorsed by Capcom, and it must not be sold. Third parties, in [CREDITS.md](CREDITS.md).

The exe and the data hold Capcom's work: do not publish them.
