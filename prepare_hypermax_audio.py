#!/usr/bin/env python3
"""HYPER MAX audio: extracts from the Street Fighter Alpha Anthology disc (PS2, ISO) what the
engine needs in data/hyper-max/audio (step 3 of hypermax.ps1).

  commands.bin, shouts.bin   sound tables from module 544 of X_DATA.BIN (MWo3 decoded)
  X_0313.raw ... X_0346.raw  effect and voice banks (original, unchanged)
  Y_0000.adx ... Y_0586.adx  music and streams (original, unchanged; ~1.7 GB)

Everything is checked against the Anthology's audio manifest
(third_party/hyper_checkpoint_reference/analysis/audio/hyper_audio_manifest.json):
each command in the table and the SHA-256 of each music stream. The ADX files are left as they are:
the engine reads them directly, with no Opus or codec DLL.

Usage:
  python prepare_hypermax_audio.py --repo third_party\\alpha-anthology ^
         --iso "media\\anthology-usa.iso" --out game\\data\\hyper-max\\audio
"""
import argparse
import hashlib
import json
import struct
import sys
import time
from pathlib import Path

X_BANKS = range(313, 347)
MODULE = 544
MODULE_BASE = 0x1F0000           # load address of module 544
COMMANDS = (0x5CB300, 4608 * 8)
SHOUTS = (0x5D4380, 0x48)


def fail(message):
    sys.exit("ERROR: " + message)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--repo", type=Path, required=True, help="engine folder (third_party\\alpha-anthology)")
    p.add_argument("--iso", type=Path, required=True, help="ISO of Street Fighter Alpha Anthology (PS2)")
    p.add_argument("--out", type=Path, required=True, help="audio folder inside data/hyper-max")
    p.add_argument("--no-music", action="store_true", help="tables and effects only, without the 1.7 GB of music")
    a = p.parse_args()

    sys.path.insert(0, str(a.repo / "tools"))
    sys.path.insert(0, str(a.repo / "third_party/SFA3MAX_PSP_Mapping/tools"))
    from inspect_iso import Iso
    from audit_anthology import mwo3_decode
    manifest_path = a.repo / "third_party/hyper_checkpoint_reference/analysis/audio/hyper_audio_manifest.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    a.out.mkdir(parents=True, exist_ok=True)

    iso = Iso(a.iso)
    files = {e["path"].upper(): e for e in iso.entries}
    try:
        x, y = files["/X_DATA.BIN"], files["/Y_DATA.BIN"]
    except KeyError:
        fail("the ISO has no X_DATA.BIN and Y_DATA.BIN in its root: is it Street Fighter Alpha Anthology for PS2?")
    x_base, y_base = x["lba"] * 2048, y["lba"] * 2048

    # X_DATA.BIN is an AFS: "AFS\0", count and then (position, size) per entry.
    head = iso.read(x_base, 8)
    if head[:4] != b"AFS\0":
        fail("X_DATA.BIN is not an AFS file")
    count = struct.unpack_from("<I", head, 4)[0]
    table = iso.read(x_base + 8, count * 8)
    entries = [struct.unpack_from("<II", table, i * 8) for i in range(count)]
    print(f"Disc: {iso.volume}  X_DATA.BIN {count} entries")

    # Module 544 -> command and cry tables.
    offset, size = entries[MODULE]
    start = time.time()
    module = mwo3_decode(iso.read(x_base + offset, size))
    commands = module[COMMANDS[0] - MODULE_BASE:][:COMMANDS[1]]
    shouts = module[SHOUTS[0] - MODULE_BASE:][:SHOUTS[1]]
    if len(commands) != COMMANDS[1] or len(shouts) != SHOUTS[1]:
        fail("module 544 does not have the expected size")
    wrong = [r["command"] for r in manifest["commands"]
             if commands[r["command"] * 8:r["command"] * 8 + 8].hex() != r["record"]]
    if wrong:
        fail(f"{len(wrong)} sound commands do not match the Anthology's reference (another version of the disc?)")
    (a.out / "commands.bin").write_bytes(commands)
    (a.out / "shouts.bin").write_bytes(shouts)
    print(f"commands.bin       4608 commands checked ({time.time() - start:.0f} s)")

    for index in X_BANKS:
        offset, size = entries[index]
        (a.out / f"X_{index:04d}.raw").write_bytes(iso.read(x_base + offset, size))
    print(f"X_0313..X_0346     {len(X_BANKS)} effect and voice banks")

    if a.no_music:
        print("\n--no-music: no music. Done.")
        return
    streams = manifest["streams"]
    done = bad = 0
    total = sum(r["size"] for r in streams)
    for n, r in enumerate(streams, 1):
        path = a.out / r["file"]
        if path.exists() and path.stat().st_size == r["size"] and \
                hashlib.sha256(path.read_bytes()).hexdigest() == r["sha256"]:
            done += r["size"]
            continue
        data = iso.read(y_base + r["offset"], r["size"])
        if hashlib.sha256(data).hexdigest() != r["sha256"]:
            bad += 1
            print(f"  {r['file']}: SHA-256 differs, skipped")
            continue
        path.write_bytes(data)
        done += r["size"]
        if n % 50 == 0 or n == len(streams):
            print(f"  music {n}/{len(streams)}  ({done / 1e9:.2f} of {total / 1e9:.2f} GB)", flush=True)
    print(f"\nDone: {len(streams) - bad} of {len(streams)} streams in {a.out}" + (f", {bad} with errors" if bad else ""))


if __name__ == "__main__":
    main()
