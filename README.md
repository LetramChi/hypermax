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

### Watch your fights, and take the controls

Your last 50 fights are in the menu, in REPLAYS: pause, faster, and 5 seconds back or forward. **At any moment you can take 1P or 2P** and play on from there, as many times as you want; the other side does what it did, and the computer answers to what you do.

| | |
|---|---|
| ![The list of fights](docs/images/replays.jpg) | ![Watching one](docs/images/watch.jpg) |

### Side panels

In 4:3, the space at the sides shows the fights won, character and style, the last combo and the input history. They can also carry your own PNG, or be left black.

![Side panels](docs/images/panels.jpg)

### Change the stage without stopping the fight

40 stages to choose from. **CHANGE STAGE NOW** changes it at any moment, from the curtain after the VS screen to the victory pose: life, gauges, time and positions stay as they are.

![The same fight, before and after](docs/images/stage.jpg)

### And also

- **Training** with the PS2 version's menu: dummy actions, guard, recovery, reversals, guard by height, counter hits, four recordings that are kept, restart in a corner or in a saved position, infinite gauges, attack data and input display.
- **Cheats**, off unless you turn them on: life, gauges, the clock, the next rival of the Arcade and the stage. While one is on, the picture says so.
- **Five filters** for the picture: PIXEL, SHARP, SMOOTH, SCANLINES and CRT.
- **Frame meter and hitboxes** in any fight and in replays: startup, active, recovery and advantage of every move, measured from the game itself.
- **Game options** as on PS2: difficulty, damage, timer, speed, rounds and CPU against CPU.
- **Controllers and keyboard** through SDL (XInput, PlayStation and others), for two players. A second player can join at any moment.
- **Settings that can be read**: `config.ini` and `controls.ini` are plain text with every option explained, and change from the game or by hand.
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

`F1` or `ESC`, or `SELECT` + `START` on the controller, opens the menu; the same button closes it from any page. It works with the keyboard, the controller or the mouse, and the line at the bottom says what the chosen option does.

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
| F1, ESC | menu |
| F2 | 4:3 / 16:9 / 16:9 with Arcade in 4:3 |
| F3 | frame meter: below, above or off |
| Shift + F3 | hitboxes |
| F4 (held) | rewind |
| F5 | saves the fight in REPLAYS, for good |
| Shift + F5 | saves the replay of the whole session in `replays\` |
| F6 | input history: off, at the sides or always |
| F9, F8 | freezes the game; while frozen, next frame |
| F11 | full screen |
| F12 | saves the picture in `screenshots\` |
| F7 | saves the last 3 seconds, frame by frame |

- In Training, `START` opens the training menu. `START` with an attack held is still the taunt.
- `config.ini` and `controls.ini`, next to the exe, can be edited with the game open: it reads them again on going back to its window. Deleting one brings back the original settings.

## Training

`START` > `DUMMY RESPONSE`:

- **GUARD HEIGHT:** ANY guards everything. HIGH and LOW let the other height through, and RANDOM is one or the other.
- **REVERSAL:** a throw, a jump, a low kick, a special, a super or your own recording, in the first frame in which the dummy can move: on wake up, after guard or after a hit. The special or super that comes out is the character's own for that motion.
- **COUNTER HIT:** the dummy counts as attacking. In this game a counter hit only changes something with some moves and styles, the same as in a fight.
- **RECORD TO** and **PLAYBACK OF:** four slots of up to a minute, or RANDOM. They are kept in `recordings.bin`.

In `TRAINING MENU`, **RESTART AT** chooses where RESTART puts both: the start, a corner, or where they were with **SAVE POSITION**.

## Replays

`F1` > `REPLAYS`. On a fight, left and right choose WATCH, SAVE or DELETE. The ones you save, there or with `F5`, are never deleted on their own; those of Training are only kept with `F5`. While watching, with the buttons of player 1:

| Button | What it does |
|---|---|
| START | pause, or from the beginning when it has ended |
| Left, right | 5 seconds back or forward |
| Heavy punch (held) | faster |
| Light punch, medium punch | takes 1P, 2P |
| Light kick | back to the list; the game you were playing is as you left it |

After taking the controls, `START` tries again from the same point, and `START` held goes back to the replay. A side played by the computer cannot be taken.

## Filters

`F1` > `VIDEO & SOUND` > `FILTER`, or `filter` in `config.ini`:

- **PIXEL:** the game's pixels, with nothing added.
- **SHARP** (the default)**:** clear pixels, all of the same size in any window.
- **SMOOTH:** softened.
- **SCANLINES** and **CRT:** an old monitor and an arcade's tube. They need a window at least three times as high as the original picture (672 lines), and are better in bigger ones.

## Side panels

`F1` > `VIDEO & SOUND` > `THE SIDES, IN 4:3`. They use the space a 16:9 screen has at both sides of the 4:3 game.

- **SIDE PANELS:** NONE leaves them black. BUILT IN is drawn by the port. PNG shows your own picture: put it in `game\overlays\hypermax.png` (or any `.png` in that folder), 16:9, with the game in the middle.
- **1P / 2P AND WINS:** the fights each side has won, until the title screen.
- **CHARACTER AND COMBO:** who fights and in what style, and the last combo: hits, damage and how much of the life it was.
- **INPUT HISTORY** (`F6`)**:** what each one presses and for how many frames: the direction as a number and an arrow, punches above and kicks below. ALWAYS shows it over the game when there is no room at the sides, as in 16:9.

## Frame meter and hitboxes

`F1` > `TRAINING`, or `F3` and `Shift` + `F3`. They work in any mode.

![Frame meter and hitboxes](docs/images/training.jpg)

The meter has a row for each fighter and a cell for each frame, and counts as Street Fighter 6's does:

| Cell | |
|---|---|
| green | startup |
| red | it hits |
| blue | recovery |
| yellow, orange | it was hit; it guards a hit |
| grey | it jumps |
| red line below | its projectile can hit |
| white line above | nothing can hit it |
| darker | the hit stops only that one |

- `STARTUP` includes the first frame that hits. `ACTIVE 3(13)3` is twice 3, with 13 between them. `HIT +2` is who attacked being free 2 frames before the other; `GUARD -3`, 3 after.
- The frames in which a hit stops both, and a super's flash, are not counted.
- With `TURBO` the game takes more than one step in some frames: the meter counts steps, so a move measures the same at any speed.
- Boxes: red hits, blue can be hit, green is the body that pushes. The white cross is where each one stands.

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
- **A glitch in the game:** close it and report it with `game\log.txt` and `game\replays\last.hrep`, which holds the whole session, and at what moment it happened. If the program froze or closed on its own, open it once more and send `replays\unfinished.hrep` instead of `last.hrep`. The version is at the top of the menu. Those files hold only the buttons pressed, no game data. The ones of a single fight, in REPLAYS, also hold the game's memory when it began: please do not attach them.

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
