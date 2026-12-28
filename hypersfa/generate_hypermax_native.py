#!/usr/bin/env python3
"""Phase 2 of the Hyper SFA MAX native port: translates the 68000 program to C++.

Uses the tools of the Alpha Anthology repo (Zer0-NexuS/alpha-anthology-recomp-redux):
  tools/prepare_hyper_max_native.py       locates the 16:9 adjustments and the selection hooks
  third_party/cps2recomp/tools/recomp.py  generates the native code

Steps:
  1. Builds program_aot.bin: program ($000000) + extension ($410000-$EFFFFF), as the CPU sees it.
  2. Runs prepare_hyper_max_native.py: checks fingerprints and writes wide_hyper_max_sites.h,
     hyper_max_identity.h, entries.txt and hooks.txt.
  3. Gathers the translation seeds:
       - 68000 vectors and the author's stage entries (those in entries.txt),
       - routine starts according to the map of the MAX build (whatever follows rts/rte/jmp/bra),
       - extra seeds with --seeds (for example, addresses a test saw being interpreted).
  4. Runs recomp.py with --guess (looks for more routines by reading the program).
  Anything still untranslated is run by the engine's fallback interpreter.

Usage (hypermax.ps1 step 5 does this):
  python generate_hypermax_native.py --repo third_party\\alpha-anthology ^
         --graft graft --data game\\data\\hyper-max --out build\\gen

Output in --out: aot\\native_*.cpp (translated code), both .h files and the entry/hook lists.
"""
import argparse
import hashlib
import re
import struct
import subprocess
import sys
import time
from pathlib import Path

EXTERNAL_BASE = 0x410000
IMAGE_END = 0xF00000
# Places where NativeGame (src/native_game.cpp, bindServices) steps into the program to
# fix the HYPER MAX selection: OPTION, version check (+ continue), mode
# guards, saving the fighters in Versus, the title's default mode and frame/reaction
# dispatches. prepare_hyper_max_native.py does not add all of them to hooks.txt.
SERVICE_HOOKS = {0x01037E, 0x080C36, 0x080C3C, 0x3B71EE, 0x3B71FA, 0x018654, 0x018674, 0x018694,
                 0x0186B4, 0x00FE38, 0x010158, 0x0102A0, 0x0953DC, 0x015BA2,
                 # Added by HyperSFAMax (Arcade mode): the two tests that turn the
                 # MAX characters into random when the title is on Arcade.
                 0x3B71BA, 0x0B980A}
FLOW_ENDS = re.compile(r"^(rts|rte|rtr|jmp|bra)\b", re.I)


def fail(message):
    sys.exit("ERROR: " + message)


def build_image(data, out):
    program = (data / "program.bin").read_bytes()
    extra = (data / "program_extra.bin").read_bytes()
    if len(program) != 0x400000 or len(extra) != IMAGE_END - EXTERNAL_BASE:
        fail("program.bin or program_extra.bin do not have the expected size (run phase 1 first)")
    image = bytearray(b"\xff" * IMAGE_END)
    image[:len(program)] = program
    image[EXTERNAL_BASE:] = extra
    path = out / "program_aot.bin"
    path.write_bytes(image)
    print(f"program_aot.bin    {len(image):,} bytes (program + extension)")
    return path, image


def read_hex_list(path):
    values = set()
    for line in path.read_text(encoding="utf-8").splitlines():
        value = line.split("#")[0].strip()
        if value:
            number = int(value, 16)
            if number and not number & 1:
                values.add(number)
    return values


def vector_seeds(image):
    return {v for (v,) in struct.iter_unpack(">I", image[4:0x400]) if 0 < v < IMAGE_END and not v & 1}


def map_seeds(max_map):
    """Instructions in HSFA's map that follow the end of a flow (rts, rte, rtr, jmp, bra)."""
    rows = []
    for line in max_map.read_text(encoding="utf-8", errors="replace").splitlines():
        parts = line.split(None, 2)
        if len(parts) >= 2 and re.fullmatch(r"[0-9a-f]+", parts[0]):
            rows.append((int(parts[0], 16), parts[2] if len(parts) > 2 else ""))
    rows.sort()
    seeds = set()
    for (pc, mnemonic), (next_pc, _) in zip(rows, rows[1:]):
        if FLOW_ENDS.match(mnemonic.strip()) and next_pc < IMAGE_END and not next_pc & 1:
            seeds.add(next_pc)
    return seeds, len(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--repo", type=Path, required=True, help="engine folder (third_party\\alpha-anthology)")
    parser.add_argument("--graft", type=Path, required=True, help="saved graft (save_graft.py)")
    parser.add_argument("--data", type=Path, required=True, help="data/hyper-max from phase 1")
    parser.add_argument("--out", type=Path, required=True, help="output folder for the generated code")
    parser.add_argument("--no-recomp", action="store_true", help="only prepare and check, no translation")
    parser.add_argument("--no-guess", action="store_true", help="do not use recomp.py's routine search")
    parser.add_argument("--seeds", type=Path, nargs="*", default=[],
                        help="extra seed files (hex, one per line), e.g. those reported by a test")
    a = parser.parse_args()

    repo, graft, data, out = (p.resolve() for p in (a.repo, a.graft, a.data, a.out))
    tool = repo / "tools/prepare_hyper_max_native.py"
    recomp = repo / "third_party/cps2recomp/tools/recomp.py"
    wide = repo / "src/wide_sites.h"
    stage = repo / "reference/hyper_max_stage_native_entries.txt"
    stock_map = graft / "maps/stock.txt"
    max_map = graft / "maps/max.txt"
    for path in (tool, recomp, wide, stage, stock_map, max_map):
        if not path.is_file():
            fail(f"Cannot find {path}")
    out.mkdir(parents=True, exist_ok=True)

    image_path, image = build_image(data, out)

    # prepare_hyper_max_native.py only expects addresses: comments, blanks and zeros are removed.
    stage_clean = out / "stage_entries.txt"
    stage_clean.write_text("".join(f"{v:06x}\n" for v in sorted(read_hex_list(stage))), encoding="utf-8")

    print("\nprepare_hyper_max_native.py: checking fingerprints...")
    result = subprocess.run([sys.executable, str(tool), "--program", str(image_path), "--stock-map", str(stock_map),
                             "--max-map", str(max_map), "--wide-header", str(wide), "--entries", str(stage_clean),
                             "--output", str(out)])
    if result.returncode:
        fail(f"prepare_hyper_max_native.py ended with code {result.returncode} (see the message above)")

    # The core recognizes the game by the SHA-256 of program.bin (4 MB), not of the full image
    # used for translating (src/native_game.cpp, Assets::Assets).
    identity = out / "hyper_max_identity.h"
    program_sha = hashlib.sha256((data / "program.bin").read_bytes()).hexdigest()
    text = identity.read_text(encoding="utf-8")
    identity.write_text(re.sub(r'hyperMaxProgramSHA\[\] = "[0-9a-f]{64}"',
                               f'hyperMaxProgramSHA[] = "{program_sha}"', text), encoding="utf-8")
    print(f"identity           SHA-256 of program.bin ({program_sha[:16]}...)")
    for name in ("wide_hyper_max_sites.h", "hyper_max_identity.h", "entries.txt", "hooks.txt"):
        if not (out / name).is_file():
            fail(f"prepare_hyper_max_native.py did not generate {name}")

    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import edge_sites
    print(f"16:9 edges        {edge_sites.extend(out, image, fail)} sites added")
    hooks_path = out / "hooks.txt"
    hooks = read_hex_list(hooks_path)
    added = SERVICE_HOOKS - hooks
    hooks_path.write_text("".join(f"{v:06x}\n" for v in sorted(hooks | SERVICE_HOOKS)), encoding="utf-8")
    print(f"hooks             {len(hooks | SERVICE_HOOKS)} ({len(added)} service sites added)")

    base = read_hex_list(out / "entries.txt") | vector_seeds(image)
    from_map, map_rows = map_seeds(max_map)
    extra = set().union(*(read_hex_list(p) for p in a.seeds)) if a.seeds else set()
    seeds = base | from_map | extra
    seeds_path = out / "entries_all.txt"
    seeds_path.write_text("".join(f"{v:06x}\n" for v in sorted(seeds)), encoding="utf-8")
    print(f"seeds              {len(seeds):,} (author and vectors {len(base):,}, MAX map {len(from_map):,} of "
          f"{map_rows:,} instructions, extra {len(extra):,})")
    if a.no_recomp:
        print("\n--no-recomp: check done, nothing translated.")
        return

    command = [sys.executable, str(recomp), "--program", str(image_path), "--entries", str(seeds_path),
               "--hooks", str(out / "hooks.txt"), "--out", str(out / "aot"), "--no-tables"]
    if not a.no_guess:
        command += ["--guess", str(out / "guess.txt")]
    print("\nrecomp.py: translating" + ("" if a.no_guess else " with routine search") +
          " (can take quite a while)...")
    start = time.time()
    result = subprocess.run(command)
    if result.returncode:
        fail(f"recomp.py ended with code {result.returncode} (see the message above)")
    table = (out / "aot" / "native_table.cpp").read_text(encoding="utf-8")
    found = re.search(r"kHooks\[\] = \{([^}]*)\}", table)
    present = {int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]+", found.group(1))} if found else set()
    if missing := sorted(SERVICE_HOOKS - present):
        fail("the generated code lacks the hooks " + ", ".join(f"{v:06x}" for v in missing))
    print(f"hooks in the generated code: {len(present)} (all {len(SERVICE_HOOKS)} service ones, OK)")
    units = sorted((out / "aot").glob("native_*.cpp"))
    size = sum(p.stat().st_size for p in units)
    print(f"\nDone in {time.time() - start:.0f} s: {len(units)} files native_*.cpp, {size / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
