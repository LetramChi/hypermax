# Credits

Hyper SFA MAX is a fan project for game preservation. It is not affiliated with or endorsed by Capcom, it is free and it
must not be sold. The repository holds no game data: everyone builds the game from their own discs and ROMs.

- **Capcom** and the original teams: *Street Fighter Alpha 3*, *Hyper Street Fighter Alpha* (*Street Fighter Alpha
  Anthology*, PS2) and *Street Fighter Alpha 3 MAX* (PSP).
- **Rickow** and contributors, [HSFA](https://github.com/Rickow/HSFA) (MIT): puts Eagle, Maki, Yun and Ingrid into Hyper
  on CPS-2. Everything here starts from its result. `patch_hsfa.py` changes HSFA's code and `save_graft.py` is based on
  its output layout and uses its graphics decoder. License in `licenses/HSFA/LICENSE`.
- **Zer0-NexuS** and contributors,
  [Alpha Anthology Recomp Redux](https://github.com/Zer0-NexuS/alpha-anthology-recomp-redux): the engine (`NativeGame`),
  16:9 composition, audio, and the preparation tools used by steps 3 and 5.
- **Tommy McLeroy** and contributors, [CPS2Recomp](https://github.com/tmcleroy/cps2recomp) (GPL-3.0): CPS-2 runtime and
  68000 translator.

Inside those projects, and so inside the game that is built:

- **MAME** contributors: the CPS-2 cipher (Paul Leaman, Andreas Naive, Nicola Salmoria and Charles MacDonald) and the
  QSound sound chip (superctr and Valley Bell), under the BSD-3-Clause license; and the graphics of the CPS-2 board.
- **Jotego**, [jtcores](https://github.com/jotego/jtcores), and **Loic Petit**: the timing of the board, which CPS2Recomp
  follows.
- **RecompHostKit** contributors (controller input), **Sam Lantinga** and the **SDL** contributors, **Frank Denis** and the
  **libsodium** contributors, **Yann Collet** and the **Zstandard** contributors, and **Igor Pavlov** (LZMA SDK).
- **Martin Storsjö** and contributors (LLVM-MinGW), and the **LLVM** and **MinGW-w64** projects: the compiler.

HSFA, CPS2Recomp and the Anthology build in turn on the work and the research of many more people: MAME, FinalBurn Neo,
PPSSPP, PCSX2, a3mx and others. They thank them one by one in [HSFA's credits](third_party/hsfa/CREDITS.md),
[CPS2Recomp's notices](third_party/alpha-anthology/third_party/cps2recomp/THIRD_PARTY_NOTICES.md) and
[the Anthology's credits](third_party/alpha-anthology/credit.md). Our thanks to them too.

Hyper SFA MAX is by **Letram Chi**, made with the help of **Claude** (Anthropic) as programming assistant.

Copies of the versions used are in `third_party`; [its README](third_party/README.md) says where each one comes from and
its license.
