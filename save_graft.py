#!/usr/bin/env python3
"""Saves the result of the HSFA graft, so nothing else needs HSFA (end of step 2 of hypermax.ps1).

HSFA (by Rickow) puts Eagle, Maki, Yun and Ingrid into Hyper Street Fighter Alpha and leaves the result spread over its
work folder. This script gathers it, laid out as the native engine expects, and still without the fixes of
program_fixes.py. The rest of the steps only read this folder:

  program.bin        4 MB 68000 program (HSFA's MAX build)
  program_extra.bin  extension $410000-$EFFFFF (12 ext_*.bin blocks)
  graphics.bin       96 MB graphics region:
                       $0000000 decoded SFA3 graphics ROM (sz3.13m-20m)
                       $2000000 Hyper graphics     (mame_ro9/hsfa_gfx.bin)
                       $3000000 Hyper planes       (mame_ro9/hsfa_plans.bin)
                       $4000000 Upper planes       (mame_ro5/hsfa_plans.bin)
                       $5400000 tiles of the 4 MAX (hsfa_gfx_max.bin)
  tables/            bank tables (banques_hx of the MAX build)
  voices.bin         voices of Eagle, Maki, Yun and Ingrid (HMAXVOC1 format)
  maps/              HSFA's program maps: which parts are code (stock.txt, max.txt)
  graft.json         sizes and SHA-256 of all of the above

  python save_graft.py --hsfa-work hsfa_out\\hsfa-travail --hsfa-src hsfa --out graft

It runs with HSFA's Python (it needs numpy). It only reads the HSFA folders; an existing graft is replaced only once the
new one is complete.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import stat
import struct
import sys
import wave
from collections import Counter
from pathlib import Path

FORMAT = "hypermax-graft-v1"
PROGRAM_FILES = ["sz3ud.03c", "sz3ud.04c", "sz3.05c", "sz3.06c", "sz3.07c", "sz3.08c", "sz3.09c", "sz3.10b"]
EXTERNAL_BASE = 0x410000
EXTERNAL_END = 0xF00000
GRAPHICS_BYTES = 0x6000000

# ROM windows hard-coded in the author's player (src/native_game.cpp, hyperMaxRomWindows).
ROM_WINDOWS = [(0x410000, 0x4DA1A8), (0x4E8000, 0x537220), (0x5D4000, 0x6169B0), (0x710000, 0x7CB578),
               (0x810000, 0x84DEA8), (0x84E000, 0x887228), (0x888000, 0x8C1AEC), (0x8C2000, 0x8FDEAC),
               (0x940000, 0xC5B210), (0xC70000, 0xC84000), (0xC84000, 0xD0B188), (0xD0C000, 0xF00000)]

# Instructions the native player corrects (they must be at these addresses).
FINGERPRINTS = [(0x080C36, "41F9000D6241"), (0x3B71EE, "65024240"), (0x3B71FA, "6504422E"),
                (0x018654, "1B500503"), (0x018674, "1B500903"), (0x018694, "1B500D03"), (0x0186B4, "1B501103"),
                (0x00FE38, "422D00A9"), (0x010158, "4EB90009"), (0x0102A0, "102DC201"),
                (0x0953DC, "303B00064EFB0002"), (0x015BA2, "323B00084EBB1004"), (0x015BAC, "00080008001A0028")]

# Voices: MAX id on the PSP -> fighter id in Hyper (the author's tools/stage_hyper_max_voices.py).
VOICE_FIGHTERS = {0x26: 0x26, 0x27: 0x27, 0x28: 0x2D, 0x29: 0x2E}
FIGHTER_NAMES = {0x26: "Eagle", 0x27: "Maki", 0x2D: "Yun", 0x2E: "Ingrid"}
EXPECTED_VOICES = 143
AUTHOR_HYPER = "e1a91fadc8214068c938e92673e1c74966fe0fc51bf6d1324535baeeb6bf22d9"


def fail(message):
    sys.exit("ERROR: " + message)


def remove_folder(target):
    """rmtree that also deletes read-only files."""
    def retry(func, path, _exc):
        os.chmod(path, stat.S_IWRITE)
        func(path)
    try:
        if sys.version_info >= (3, 12):
            shutil.rmtree(target, onexc=retry)
        else:
            shutil.rmtree(target, onerror=retry)
    except PermissionError as error:
        fail(f"Cannot delete {error.filename}: it is in use")


def read_program(folder):
    parts = []
    for name in PROGRAM_FILES:
        path = folder / name
        if not path.is_file():
            fail(f"{path} is missing")
        data = path.read_bytes()
        if len(data) != 0x80000:
            fail(f"{name} is {len(data)} bytes long (524288 expected)")
        parts.append(data)
    swapped = b"".join(parts)
    program = bytearray(len(swapped))
    program[::2], program[1::2] = swapped[1::2], swapped[::2]
    return bytes(program)


def save_program(build, out):
    program = read_program(build / "b9/roms_ro9/sfa3ud")
    for address, expected in FINGERPRINTS:
        if program[address:address + len(expected) // 2] != bytes.fromhex(expected):
            fail(f"The fingerprint at ${address:06X} does not match: the player's fixes do not fit this program")
    (out / "program.bin").write_bytes(program)
    print("program.bin        OK  (13 fingerprints checked)")


def save_extension(build, out, report):
    names = (build / "b9/ext_liste.txt").read_text(encoding="utf-8").split()
    extra = bytearray(b"\xff" * (EXTERNAL_END - EXTERNAL_BASE))
    blocks = []
    for name in names:
        base = int(name, 16)
        data = (build / f"b9/ext_{name}.bin").read_bytes()
        if base < EXTERNAL_BASE or base + len(data) > EXTERNAL_END:
            fail(f"Block ${base:06X} is out of the extension's range")
        if any(base < b + n and b < base + len(data) for b, n in blocks):
            fail(f"Block ${base:06X} overlaps another one")
        extra[base - EXTERNAL_BASE:base - EXTERNAL_BASE + len(data)] = data
        blocks.append((base, len(data)))
    windows = sorted((b, b + n) for b, n in blocks)
    if windows != ROM_WINDOWS:   # normal here: the MAX Arcade makes the $710000 block longer
        print("  note: blocks that differ from the author's windows: " +
              ", ".join(f"${s:06X}-${e:06X}" for s, e in windows if (s, e) not in ROM_WINDOWS))
    (out / "program_extra.bin").write_bytes(extra)
    report["extension_blocks"] = [dict(base=f"{b:06X}", bytes=n) for b, n in sorted(blocks)]
    print(f"program_extra.bin  OK  {len(blocks)} blocks, {len(extra):,} bytes")


def decoded_base_graphics(work, hsfa_src):
    sys.path.insert(0, str(hsfa_src / "src/hsfa"))
    try:
        import numpy as np
        import cps2rom
    except ImportError as error:
        fail(f"Cannot import numpy or HSFA's cps2rom ({error}). Use HSFA's Python and check --hsfa-src.")
    folder = work / "cache/arcade/sfa3ud"
    roms = {}
    for group in cps2rom.GROUPS:
        for suffix in group:
            path = folder / ("sz3." + suffix)
            if not path.is_file():
                fail(f"{path} is missing")
            roms[suffix] = path.read_bytes()
    pixels = cps2rom.decode(roms).reshape(-1, 2, 8)
    packed = np.stack([np.packbits((pixels >> bit) & 1, axis=-1)[..., 0] for bit in range(4)],
                      axis=-1).astype(np.uint8)
    base = packed.tobytes()
    if len(base) != 0x2000000:
        fail(f"The decoded graphics ROM is {len(base)} bytes long (32 MB expected)")
    return base


def save_graphics(work, build, hsfa_src, out, report):
    print("graphics.bin       decoding the SFA3 graphics ROM (takes a moment)...")
    graphics = bytearray(b"\xff" * GRAPHICS_BYTES)
    sections = [("SFA3 graphics ROM", 0x0000000, decoded_base_graphics(work, hsfa_src)),
                ("mame_ro9/hsfa_gfx.bin", 0x2000000, (work / "travail/mame_ro9/hsfa_gfx.bin").read_bytes()),
                ("mame_ro9/hsfa_plans.bin", 0x3000000, (work / "travail/mame_ro9/hsfa_plans.bin").read_bytes()),
                ("mame_ro5/hsfa_plans.bin", 0x4000000, (work / "travail/mame_ro5/hsfa_plans.bin").read_bytes()),
                ("hsfa_gfx_max.bin", 0x5400000, (build / "hsfa_gfx_max.bin").read_bytes())]
    if len(sections[-1][2]) != 0xC00000:
        fail("hsfa_gfx_max.bin is not 12 MB long")
    used = []
    for name, offset, data in sections:
        end = offset + len(data)
        if end > GRAPHICS_BYTES or any(offset < e and s < end for s, e in used):
            fail(f"{name} leaves the region or overlaps")
        graphics[offset:end] = data
        used.append((offset, end))
        print(f"  {name:28s} -> ${offset:07X} ({len(data):,} bytes)")
    (out / "graphics.bin").write_bytes(graphics)
    report["graphics_sections"] = [dict(name=n, offset=f"{o:07X}", bytes=len(d)) for n, o, d in sections]
    print(f"graphics.bin       OK  {len(graphics):,} bytes")


def save_tables(build, out):
    source = build / "banques_hx"
    if not (source / "carte.txt").is_file():
        fail(f"{source / 'carte.txt'} is missing")
    shutil.copytree(source, out / "tables")
    print(f"tables/            OK  {sum(1 for _ in (out / 'tables').iterdir())} files")


def save_voices(work, out, report):
    listing = work / "cache/max_prep_ro9/outils_max/ag/prep/tout.s"
    voices = work / "cache/max_regen/converti"
    common = work / "travail/agent_son_max/communs/psp"
    if not listing.is_file():
        fail(f"{listing} is missing")
    text = listing.read_text(encoding="utf-8", errors="replace")
    rows = []

    def add(command, fighter, path):
        with wave.open(str(path), "rb") as sample:
            if (sample.getnchannels(), sample.getsampwidth()) != (1, 2):
                fail(f"{path} is not 16-bit mono")
            frames = sample.getnframes()
            rows.append((command, fighter, sample.getframerate(), frames, sample.readframes(frames)))

    for pl, cue, cmd in re.findall(r"^CMD_VOIX_([0-9A-F]{2})_E(\d+) equ \$([0-9a-f]+)", text, re.M):
        add(int(cmd, 16), VOICE_FIGHTERS[int(pl, 16)], voices / f"pl{pl.lower()}/voix/v{int(cue):02}.wav")
    for cue, cmd in re.findall(r"^CMD_VOIX_29_A_(\d+) equ \$([0-9a-f]+)", text, re.M):
        add(int(cmd, 16), 0x2E, common / f"A_{int(cue):03}.wav")
    if len({row[0] for row in rows}) != len(rows):
        fail("There are repeated voice commands")
    if len(rows) != EXPECTED_VOICES:
        print(f"  WARNING: {len(rows)} voices (the author had {EXPECTED_VOICES})")
    with (out / "voices.bin").open("wb") as target:
        target.write(b"HMAXVOC1" + struct.pack("<I", len(rows)))
        for command, fighter, rate, frames, pcm in sorted(rows):
            target.write(struct.pack("<HBBII", command, fighter, 0, rate, frames) + pcm)
    per = {FIGHTER_NAMES[k]: v for k, v in sorted(Counter(f for _, f, *_ in rows).items())}
    report["voices"] = per
    print("voices.bin         OK  " + ", ".join(f"{k} {v}" for k, v in per.items()))


def save_maps(work, build, out):
    (out / "maps").mkdir()
    for name, source in (("stock", work / "travail/mame_ro9/carte_image.txt"), ("max", build / "b9/carte_image.txt")):
        if not source.is_file():
            fail(f"{source} is missing")
        shutil.copyfile(source, out / f"maps/{name}.txt")
    print("maps/              OK")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--hsfa-work", type=Path, required=True, help="HSFA's hsfa-travail folder")
    parser.add_argument("--hsfa-src", type=Path, required=True, help="HSFA folder (the one with src/hsfa)")
    parser.add_argument("--out", type=Path, required=True, help="where to save the graft")
    parser.add_argument("--construction", default="ro9a41_max_fige")
    a = parser.parse_args()
    work = a.hsfa_work.resolve()
    build = work / "travail/greffe_arcade/constructions" / a.construction
    if not build.is_dir():
        fail(f"{build} does not exist")
    final = a.out.resolve()
    out = final.with_name(final.name + ".new")
    if out.exists():
        remove_folder(out)
    out.mkdir(parents=True)
    report = dict(format=FORMAT)
    save_program(build, out)
    save_extension(build, out, report)
    save_graphics(work, build, a.hsfa_src.resolve(), out, report)
    save_tables(build, out)
    save_voices(work, out, report)
    save_maps(work, build, out)
    stock = hashlib.sha256(read_program(work / "travail/mame_ro9/roms_ro9/sfa3ud")).hexdigest()
    report["stock_hyper_program_sha256"], report["stock_hyper_matches_author"] = stock, stock == AUTHOR_HYPER
    print(f"base Hyper         {'SAME as' if stock == AUTHOR_HYPER else 'DIFFERENT from'} the author's ({stock[:16]}...)")
    files = sorted(p for p in out.rglob("*") if p.is_file())
    report["files"] = {p.relative_to(out).as_posix(): dict(bytes=p.stat().st_size, sha256=hashlib.sha256(p.read_bytes()).hexdigest())
                       for p in files}
    (out / "graft.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    if final.exists():
        remove_folder(final)
    out.rename(final)
    print(f"\nDone: {final} ({sum(f['bytes'] for f in report['files'].values()) / 1e6:.0f} MB). HSFA is no longer needed for the next steps.")


if __name__ == "__main__":
    main()
