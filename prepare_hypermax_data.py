#!/usr/bin/env python3
"""Phase 1 of the Hyper SFA MAX native port: builds data/hyper-max from the saved graft (step 4 of hypermax.ps1).

Takes the graft saved by save_graft.py, applies program_fixes.py and leaves what the engine reads: program.bin,
program_extra.bin, graphics.bin, tables/, voices.bin and manifest.json. The audio folder is not touched.

  python prepare_hypermax_data.py --graft graft --out game\\data\\hyper-max
"""
import argparse
import hashlib
import json
import shutil
import sys
from pathlib import Path

import program_fixes

GRAFT_FORMAT = "hypermax-graft-v1"


def sha(data):
    return hashlib.sha256(data).hexdigest()


def fail(message):
    sys.exit("ERROR: " + message)


def read_graft(folder):
    """Checks every file against graft.json and returns ({name: content}, report)."""
    index = folder / "graft.json"
    if not index.is_file():
        fail(f"{index} is missing: run step 2 first")
    report = json.loads(index.read_text(encoding="utf-8"))
    if report.get("format") != GRAFT_FORMAT:
        fail(f"{index} has another format: repeat step 2 with -RebuildGraft")
    content = {}
    for name, expected in report["files"].items():
        path = folder / name
        if not path.is_file():
            fail(f"{path} is missing: the saved graft is incomplete")
        content[name] = path.read_bytes()
        if sha(content[name]) != expected["sha256"]:
            fail(f"{path} is damaged (its SHA-256 does not match)")
    return content, report


def write(path, data):
    try:
        path.write_bytes(data)
    except PermissionError:
        fail(f"Cannot write {path}: is HyperSFAMax.exe still open? Close it and try again")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--graft", type=Path, required=True, help="saved graft (save_graft.py)")
    parser.add_argument("--out", type=Path, required=True, help="output folder, data/hyper-max")
    parser.add_argument("--endings", type=Path, help="raw folder of extract_endings.py, for the MAX characters' own endings")
    a = parser.parse_args()
    content, graft = read_graft(a.graft.resolve())
    print(f"graft              OK  {len(content)} files checked")
    out = a.out.resolve()
    (out / "tables").mkdir(parents=True, exist_ok=True)

    names = ("program.bin", "program_extra.bin", "graphics.bin")
    data = [bytearray(content[name]) for name in names]
    tables = {name[7:]: value for name, value in content.items() if name.startswith("tables/")}
    done = program_fixes.apply_all(*data, a.endings, tables)
    print("fixes              OK  " + ", ".join(f"{name} ({n})" for name, n in done.items()))
    if not done.get("MAX characters' own endings"):
        print("  note: without the PSP files, the MAX characters keep the borrowed ending")
    if not done["Eagle's eyes"]:
        print("  note: this graft does not have Eagle's victory portrait in the expected place; his eyes are unchanged")
    for name, value in zip(names, data):
        write(out / name, value)
        print(f"{name:18s} OK  {len(value):,} bytes")

    content.update((f"tables/{name}", value) for name, value in tables.items())
    tables = {name for name in content if name.startswith("tables/")}
    for path in (out / "tables").iterdir():
        if f"tables/{path.name}" not in tables:
            shutil.rmtree(path) if path.is_dir() else path.unlink()
    for name in tables | {"voices.bin"}:
        (out / name).parent.mkdir(parents=True, exist_ok=True)
        write(out / name, content[name])
    print(f"tables/            OK  {len(tables)} files\nvoices.bin         OK  " +
          ", ".join(f"{k} {v}" for k, v in graft["voices"].items()))

    manifest = dict(format="hypermax-data-v1", program_sha256=sha(data[0]), program_extra_sha256=sha(data[1]),
                    graphics_sha256=sha(data[2]), voices=graft["voices"], fixes=done,
                    graft_program_sha256=graft["files"]["program.bin"]["sha256"])
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(f"\nDone: {out}")


if __name__ == "__main__":
    main()
