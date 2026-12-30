# Changes

## 0.2.0

New:

- **REPLAYS**, in the menu: every fight is kept when it ends, up to the last 50, to watch it with pause, faster, and 5 seconds back or forward. **At any moment you can take the controls** of 1P or 2P, and try again from there as many times as you want.
- **Side panels** in 4:3 (`F6`): fights won, character and style, last combo and input history, over a background drawn by the port, your own PNG or none.
- **Frame meter** (`F3`) and **hitboxes** (`Shift` + `F3`), in any fight.
- **Training:** DUMMY RESPONSE, with reversals, guard by height and counter hits; four recordings, which are kept on closing; restart in a corner or in a saved position. Its options are kept in `config.ini`.
- **Cheats:** life, super gauge, custom combo, guard gauge and clock, for either player, and the next rival of the Arcade. The picture says which ones are on. In Training, the gauges work too.
- **Filters:** SHARP, the new default, SCANLINES and CRT, besides PIXEL and SMOOTH. An existing `config.ini` keeps the one it had.
- **New menu:** categories on the left, their options on the right, and what each one does below. It can be used with the mouse and the left stick, and `F1` opens it too. CONTROLS shows the keyboard and the controller of a player at once, and HELP what every key does.

Changed:

- `F5` saves the fight for good, in REPLAYS. `Shift` + `F5` saves the whole session, as `F5` did.
- The title no longer has OPTION, which led nowhere: everything is in the menu. EXIT asks right there, YES or NO.
- The game's data is directly in `data`, no longer in `data\hyper-max`. An existing folder is moved by itself, without preparing anything again.
- Building no longer needs a `g++` installed.

Corrected:

- CHANGE STAGE NOW: the fighters no longer change color after moving the fight to BALROG (LAS VEGAS).
- Training: with GUARD in AUTO, the dummy also guards projectiles thrown from afar, and CUSTOM GAUGE: INFINITY no longer cuts the custom combo short.
- `log.txt` says what happened in each session, also if the program freezes or closes on its own, and the recording of that session is no longer lost (`replays\unfinished.hrep`).

Known limits, besides those of 0.1.0:

- A fight in REPLAYS may not open, or not play back well, in another version. The same goes for sessions recorded with 0.1.0.

## 0.1.0

First public version.

- Hyper Street Fighter Alpha as a native Windows game, with Eagle, Maki, Yun and Ingrid from Alpha 3 MAX in every mode.
- Their Arcade mode complete: prologues, rivals, dialogues and the endings of the PSP version.
- 4:3 as the original, and 16:9 composed for the whole screen.
- Rewind, up to a minute.
- 40 stages to choose from, which can be changed at any moment without stopping the fight.
- Training with the PS2 version's menu.
- `config.ini` and `controls.ini` readable and editable by hand.
- Replays of every session.

Known limits:

- Windows only.
- The four MAX fighters have no music of their own: they use that of other fighters, and it can be changed in `config.ini`.
- In 16:9, the camera stops 8 to 40 pixels before the end in Akuma's cave, Vega's columns and Sagat's statue.
- A replay may not play back well in another version.
