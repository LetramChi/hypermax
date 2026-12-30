# Third-party code

Copies of the exact versions this project is built with, so it does not depend on other repositories. Nothing here is
downloaded or updated by itself.

| Folder | What it is | Origin | License |
|---|---|---|---|
| `alpha-anthology` | the engine: only the files the build reads, unchanged, in their original paths | [Alpha Anthology Recomp Redux](https://github.com/Zer0-NexuS/alpha-anthology-recomp-redux), commit `103f764` (Dec 17, 2026) | see below |
| `alpha-anthology/third_party/cps2recomp` | CPS-2 runtime and 68000 translator | [CPS2Recomp](https://github.com/tmcleroy/cps2recomp), as included in the Anthology | GPL-3.0 |
| `alpha-anthology/third_party/RecompHostKit` | controller input | as included in the Anthology | MIT |
| `alpha-anthology/third_party/libchdr/deps/zstd-1.5.7` | decompression | [Zstandard](https://github.com/facebook/zstd) | BSD or GPL-2.0, in the file itself |
| `hsfa` | puts the MAX characters into Hyper (step 2) | [HSFA](https://github.com/Rickow/HSFA), commit `8b750ce` (Nov 29, 2026), with 7 files from the Anthology's RC 1.1 source package. Without its `re`, `docs` and `legacy` folders, which the build does not use | MIT |
| `windows` | SDL 3.4.22 and libsodium 1.0.20 for Windows | the official MinGW packages; `lib/libSDL3.a`, for the player's exe, is built from the official 3.4.22 source with LLVM-MinGW and SDL's own options | Zlib and ISC, in `windows/licenses` |

The 7 HSFA files changed or added by the Anthology team, to graft the four MAX characters instead of only Eagle:

- `src/hsfa/mame_test.py`
- `tools/greffe-arcade/construction/ro9a41/greffe/etape3/greffe3.py`
- in `tools/greffe-arcade/construction/ro9a41/greffe/max/`: `integre_max_ro9.py`, `l2_sources.py`, `prep_max_ro9.py`, `hyper_max_cpu.py` and `hyper_max_roster_tables.py`

In `prep_max_ro9.py`, `MAX_IA` is also 1 here (0 in both originals): it converts the CPU behaviour of the MAX characters.

The Anthology's repository does not state a license for its own code (`src`, `tools`, `reference`) or for those 7 files.
Its credits and notices are in `alpha-anthology/credit.md` and `alpha-anthology/DISCLAIMER.md`.

This project's changes to the engine are not applied here: `hypersfa/build_hypersfa.py` and `hypersfa/widescreen_patch.py`
apply them to a copy when building.
