#!/usr/bin/env python3
"""Puts together the player's version: the exe without translated code and what it needs to prepare the data from the
player's own games (hypermax.ps1 -From 6 -Player -Pack). Nothing in it comes from the games, and that is checked.

  python setup/pack_player.py --game game --toolchain toolchain/llvm-mingw --downloads build/downloads --out release

Result: <out>/HyperSFAMax/HyperSFAMax.exe, which is all that is needed to play, with README.txt and LICENSES.txt; and the
three in <out>/HyperSFAMax-v<version>-windows.zip
Python and its three packages are downloaded once from nuget.org and pypi.org, and their SHA-256 is checked.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import urllib.request
import zipfile
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent
PYTHON = ("python.3.13.5.nupkg", "https://api.nuget.org/v3-flatcontainer/python/3.13.5/python.3.13.5.nupkg",
          "fc496ae8aa3f7318704e24c4885c0cc0e3e6060c6e8af28aaa266226c01d96a1")
WHEELS = {"capstone-5.0.6-py3-none-win_amd64.whl": "761c3deae00b22ac697081cdae1383bb90659dd0d79387a09cf5bdbb22b17064",
          "numpy-2.3.5-cp313-cp313-win_amd64.whl": "00dc4e846108a382c5869e77c6ed514394bdeb3403461d25a829711041217d5b",
          "pillow-12.0.0-cp313-cp313-win_amd64.whl": "4cf7fed4b4580601c4345ceb5d4cbf5a980d030fd5ad07c4d2ec589f95f09905"}
NOT_USED = ("Lib/test", "Lib/ensurepip", "Lib/idlelib", "Lib/tkinter", "Lib/turtledemo", "Lib/site-packages")
SCRIPTS = ("patch_hsfa.py", "save_graft.py", "extract_endings.py", "prepare_hypermax_audio.py", "prepare_hypermax_data.py",
           "program_fixes.py", "max_endings.py", "ending_pictures.py")
ENGINE_FILES = ("tools/audit_anthology.py", "third_party/SFA3MAX_PSP_Mapping/tools/inspect_iso.py",
                "third_party/hyper_checkpoint_reference/analysis/audio/hyper_audio_manifest.json", "credit.md", "DISCLAIMER.md")
# HSFA: what its own all-in-one builder takes (tools/constructeur/hsfa_constructeur.spec)
HSFA_FOLDERS = ("scripts", "src", "tools", "max")
HSFA_NOT = {"android", "rocknix", "recalbox", "windows", "ppsspp-banc", "constructeur"}
HSFA_FILES = ("LICENSE", "NOTICE.md", "CREDITS.md", "README.md", "requirements.txt", "patches/fbneo/LICENSE-FBNeo.txt")
HSFA_LEFT_OUT = {"tools/decors/reimport/blocs_libres.json"}      # research notes with a table of the game, not used here
GAME_FILES = (".iso", ".chd", ".cso", ".bin", ".raw", ".adx", ".wav", ".pac", ".zip", ".hrep", ".13m", ".rom")
COMPARED = ("program.bin", "program_extra.bin", "graphics.bin", "voices.bin", "audio/commands.bin", "audio/shouts.bin")


def fail(message):
    sys.exit("ERROR: " + message)


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def download(folder, name, url, expected):
    path = folder / name
    if not path.is_file() or sha(path) != expected:
        print(f"  downloading {name}")
        folder.mkdir(parents=True, exist_ok=True)
        part = path.with_suffix(".part")
        with urllib.request.urlopen(url, timeout=60) as source, part.open("wb") as target:
            shutil.copyfileobj(source, target)
        if sha(part) != expected:
            fail(f"{name} is not the expected file (its SHA-256 is different)")
        os.replace(part, path)
    return path


def wheel(folder, name, expected):
    if (folder / name).is_file() and sha(folder / name) == expected:
        return folder / name
    project, version = name.split("-")[:2]
    with urllib.request.urlopen(f"https://pypi.org/pypi/{project}/{version}/json", timeout=60) as r:
        url = next((u["url"] for u in json.load(r)["urls"] if u["filename"] == name), None)
    return download(folder, name, url, expected) if url else fail(f"pypi.org no longer has {name}")


def python(target, downloads):
    with zipfile.ZipFile(download(downloads, *PYTHON)) as z:
        for item in z.infolist():
            name = item.filename.removeprefix("tools/")
            if item.is_dir() or name == item.filename or name.startswith(tuple(n + "/" for n in (*NOT_USED, "include", "libs"))):
                continue
            path = target / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(z.read(item))
    packages = target / "Lib/site-packages"
    for name, expected in WHEELS.items():
        with zipfile.ZipFile(wheel(downloads, name, expected)) as z:
            z.extractall(packages)
    for tests in list(packages.rglob("tests")):
        if tests.is_dir():
            shutil.rmtree(tests)


def copy(source, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, target)


def tools(target):
    for name in SCRIPTS:
        copy(REPO / name, target / name)
    for name in ENGINE_FILES:
        copy(REPO / "third_party/alpha-anthology" / name, target / "third_party/alpha-anthology" / name)
    source, hsfa = REPO / "third_party/hsfa", target / "third_party/hsfa"
    for folder in HSFA_FOLDERS:
        for path in sorted((source / folder).rglob("*")):
            parts = path.relative_to(source).parts
            if path.is_file() and "__pycache__" not in parts and "/".join(parts) not in HSFA_LEFT_OUT \
                    and not (parts[0] == "tools" and parts[1] in HSFA_NOT):
                copy(path, hsfa.joinpath(*parts))
    for name in HSFA_FILES:
        if (source / name).is_file():
            copy(source / name, hsfa / name)


def replay_tool(target, toolchain):
    """HSFA needs a small program of its own in C++, and compiles it with whatever g++ there is. Here it goes compiled."""
    suffix = ".exe" if os.name == "nt" else ""
    compiler, source = toolchain / "bin" / f"x86_64-w64-mingw32-clang++{suffix}", REPO / "third_party/hsfa/tools/son-hyper"
    target.parent.mkdir(parents=True, exist_ok=True)
    if subprocess.run([str(compiler), "-O2", "-std=c++11", "-static", "-s", "-I", str(source / "tests"), "-o", str(target),
                       str(source / "rejeu_iso/rejeu_iso.cpp")]).returncode:
        fail("could not compile hsfa_rejeu_iso")
    copy(source / "tests/z80.LICENSE", target.with_name("LICENSE-z80.txt"))
    if os.name == "nt":       # HSFA's own test of it, without any game
        if subprocess.run([sys.executable, "-B", str(source / "rejeu_iso/gen_rejeu_iso.py"), "--essai", str(target)]).returncode:
            fail("hsfa_rejeu_iso does not give the expected result")


def check_clean(folder, data):
    """No file of a kind that games come in, and no piece of the prepared data inside any other."""
    files = [p for p in folder.rglob("*") if p.is_file()]
    bad = [p for p in files if p.suffix.lower() in GAME_FILES]
    if bad:
        fail(f"this should not be in the package: {bad[0]}")
    # Pieces of 32 bytes of the game, at every 32; the package is looked at from every position. Those with few
    # different bytes are left out: ramps and tables of numbers are the same everywhere.
    size, pieces = 32, set()
    for name in ("program.bin", "program_extra.bin", "graphics.bin", "voices.bin"):
        content = (data / name).read_bytes()
        pieces.update(content[i:i + size] for i in range(0, len(content) - size + 1, size) if len(set(content[i:i + size])) >= 20)
    first = {p[:4] for p in pieces}
    found = {}
    for path in files:
        if "python" in path.relative_to(folder).parts:
            continue
        content = path.read_bytes()
        texts = [content]
        if path.suffix.lower() not in (".exe", ".dll"):       # in a text, data would be written in hexadecimal
            texts += [bytes.fromhex(m.decode()) for m in re.findall(rb"(?:[0-9A-Fa-f]{2}){64,}", content)]
        for text in texts:
            hits = sum(1 for i in range(len(text) - size + 1) if text[i:i + 4] in first and text[i:i + size] in pieces)
            if hits:
                found[path] = found.get(path, 0) + hits
    for path, hits in found.items():
        print(f"  {path.relative_to(folder)}: {hits} pieces equal to the game's data")
    if found:
        fail("there are pieces of the game in the package: it cannot be shared")
    print(f"  clean: {len(files)} files, {len(pieces):,} pieces of the game looked for")


def join(exe, inside, target):
    """The program and, after it, the files it unpacks for the first setup (the format is in hypersfa/bundle.h)."""
    checks = b""
    with target.open("wb") as out:
        program = exe.read_bytes()
        out.write(program)
        for path in sorted(p for p in inside.rglob("*") if p.is_file()):
            content, name = path.read_bytes(), path.relative_to(inside).as_posix().encode()
            deflate = zlib.compressobj(9, zlib.DEFLATED, -15)
            packed, check = deflate.compress(content) + deflate.flush(), zlib.crc32(content)
            out.write(struct.pack("<H", len(name)) + name + struct.pack("<III", len(content), len(packed), check) + packed)
            checks += struct.pack("<I", check) + name
        out.write(struct.pack("<QI", out.tell() - len(program), zlib.crc32(checks)) + b"HSFASET1")


def licenses(target, inside):
    """All the licenses in one file: the tools are deleted after the first setup, and this one stays."""
    site, hsfa = inside / "python/Lib/site-packages", inside / "tools/third_party/hsfa"
    parts = [("Hyper Street Fighter Alpha MAX: GNU GPL 3.0. Source code: https://github.com/LetramChi/hypermax", REPO / "LICENSE"),
             ("Credits", REPO / "CREDITS.md"), ("HSFA", hsfa / "LICENSE"), ("HSFA, notices", hsfa / "NOTICE.md"),
             ("z80.h, of HSFA", inside / "bin/LICENSE-z80.txt"), ("Engine: credits", REPO / "third_party/alpha-anthology/credit.md"),
             ("Python", inside / "python/LICENSE.txt")]
    parts += [(p.stem, p) for p in sorted((REPO / "third_party/windows/licenses").glob("*.txt"))]
    parts += [(p.relative_to(site).as_posix(), p) for p in sorted(site.rglob("*")) if p.is_file() and p.name.upper().startswith(("LICENSE", "COPYING"))
              and p.suffix.lower() in ("", ".txt", ".md")]
    text = [f"{'=' * 100}\n{name}\n{'=' * 100}\n\n{path.read_text(encoding='utf-8', errors='replace').strip()}\n" for name, path in parts]
    target.write_text("\n\n".join(text), encoding="utf-8", newline="\r\n")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--game", type=Path, required=True, help="folder with HyperSFAMax-player.exe and data")
    p.add_argument("--toolchain", type=Path, required=True)
    p.add_argument("--downloads", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True)
    a = p.parse_args()
    exe, data = a.game / "HyperSFAMax-player.exe", a.game / "data"
    if not exe.is_file():
        fail(f"{exe} is missing: build it with -Player")
    version = re.search(r'APP_VERSION\s*=?\s*\\?"([0-9][^"\\]*)', (REPO / "hypersfa/build_hypersfa.py").read_text(encoding="utf-8")
                        + (REPO / "hypersfa/hypersfa_main.cpp").read_text(encoding="utf-8"))
    version = version[1] if version else "test"
    folder, inside = a.out / "HyperSFAMax", a.downloads.parent / "player_setup"
    for old in (folder, inside):
        if old.exists():
            shutil.rmtree(old)
        old.mkdir(parents=True)
    print("Tools of the first setup")
    for name in ("prepare_game.py", "hsfa_step.py"):
        copy(HERE / name, inside / name)
    tools(inside / "tools")
    replay_tool(inside / "bin/hsfa_rejeu_iso.exe", a.toolchain)
    python(inside / "python", a.downloads)
    (inside / "expected.json").write_text(json.dumps({n: sha(data / n) for n in COMPARED}, indent=2) + "\n", encoding="utf-8")
    print("Looking for anything that belongs to the games")
    copy(exe, inside / "program.exe")          # looked at too, and taken out again
    check_clean(inside, data)
    (inside / "program.exe").unlink()
    print("One exe")
    join(exe, inside, folder / "HyperSFAMax.exe")
    copy(HERE / "README.txt", folder / "README.txt")
    licenses(folder / "LICENSES.txt", inside)
    target = a.out / f"HyperSFAMax-v{version}-windows.zip"
    target.unlink(missing_ok=True)
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as z:
        for path in sorted(folder.iterdir()):
            z.write(path, path.name)
    print(f"\nDone: {folder / 'HyperSFAMax.exe'} ({(folder / 'HyperSFAMax.exe').stat().st_size / 1e6:.0f} MB), and {target.name}")


if __name__ == "__main__":
    main()
