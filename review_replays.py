#!/usr/bin/env python3
"""Quick character review: runs each replay without a window and builds contact sheets.

For every .hrep in the folder it opens HyperSFAMax.exe with --headless and saves 1 of every N frames; then it joins the
pictures into sheets of 64 thumbnails (with their frame number) and deletes the loose captures. At the end it leaves
review\\index.html to see them all in the browser.

  python review_replays.py                         (uses game and game\\replays\\tests)
  python review_replays.py --every 10              (denser: 6 frames per second)
  python review_replays.py --only ryu ken          (just those replays)
  python review_replays.py --keep                  (does not delete the .bmp/.txt captures)

It needs Pillow, installed in venv by hypermax.ps1.
"""
import argparse
import html
import shutil
import subprocess
import sys
import time
from pathlib import Path

try:
    from PIL import Image, ImageDraw
except ImportError:
    sys.exit("Pillow is missing: use venv\\Scripts\\python.exe review_replays.py")

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent if HERE.name.lower() == "tools" else HERE      # like hypermax.ps1
COLUMNS, ROWS = 8, 8


def sheets(name, folder, target):
    frames = sorted(folder.glob("f*.bmp"))
    saved = []
    per_sheet = COLUMNS * ROWS
    for start in range(0, len(frames), per_sheet):
        group = frames[start:start + per_sheet]
        first = Image.open(group[0])
        tw, th = first.width // 2, first.height // 2
        rows = (len(group) + COLUMNS - 1) // COLUMNS
        sheet = Image.new("RGB", (COLUMNS * (tw + 4) + 4, rows * (th + 18) + 4), (24, 24, 24))
        draw = ImageDraw.Draw(sheet)
        for k, path in enumerate(group):
            picture = Image.open(path).convert("RGB").resize((tw, th), Image.NEAREST)
            x, y = 4 + (k % COLUMNS) * (tw + 4), 4 + (k // COLUMNS) * (th + 18)
            sheet.paste(picture, (x, y))
            draw.text((x + 2, y + th + 2), path.stem[1:].lstrip("0") or "0", fill=(230, 230, 120))
        out = target / f"{name}_{start // per_sheet + 1:02d}.png"
        sheet.save(out)
        saved.append(out)
    return saved


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--game", default=ROOT / "game")
    parser.add_argument("--folder", default="replays\\tests", help="folder with the .hrep files (relative to --game)")
    parser.add_argument("--every", type=int, default=15, help="1 of every N frames (15 = 4 per second)")
    parser.add_argument("--only", nargs="*", help="replay names (without .hrep)")
    parser.add_argument("--keep", action="store_true", help="do not delete the captures")
    a = parser.parse_args()

    game = Path(a.game)
    # the last one built, the normal one or -dev
    exe = max((game / n for n in ("HyperSFAMax.exe", "HyperSFAMax-dev.exe")), key=lambda f: f.stat().st_mtime if f.is_file() else 0)
    replays = sorted((game / a.folder).glob("*.hrep"))
    if a.only:
        replays = [r for r in replays if r.stem.lower() in {s.lower() for s in a.only}]
    if not exe.is_file() or not replays:
        sys.exit(f"{exe} is missing or there are no .hrep files in {game / a.folder}")
    target = game / "review"
    target.mkdir(exist_ok=True)
    mark = game / "screenshots" / "capture_last.txt"

    results = []
    for replay in replays:
        start = time.time()
        print(f"{replay.stem}: playing back...", flush=True)
        mark.unlink(missing_ok=True)
        run = subprocess.run([str(exe), "--replay", str(replay), "--capture", "all", "--capture-every", str(a.every),
                              "--headless"], cwd=game, capture_output=True, text=True)
        if not mark.is_file():
            print(f"  no captures (code {run.returncode}) {run.stderr.strip()[:300]}")
            results.append((replay.stem, [], "no captures"))
            continue
        folder = Path(mark.read_text(encoding="utf-8").splitlines()[0])
        made = sheets(replay.stem, folder, target)
        print(f"  {len(list(folder.glob('f*.bmp')))} frames -> {len(made)} sheets ({time.time() - start:.0f} s)")
        results.append((replay.stem, made, ""))
        if not a.keep:
            shutil.rmtree(folder, ignore_errors=True)

    body = []
    for name, made, note in results:
        body.append(f"<h2>{html.escape(name)}</h2>" + (f"<p>{html.escape(note)}</p>" if note else ""))
        body += [f'<p><img src="{s.name}" loading="lazy"></p>' for s in made]
    (target / "index.html").write_text(
        "<!doctype html><meta charset=utf-8><title>HyperSFAMax review</title>"
        "<style>body{background:#111;color:#ddd;font-family:sans-serif}img{max-width:100%;image-rendering:pixelated}</style>"
        + "\n".join(body), encoding="utf-8")
    print(f"\nDone: {target / 'index.html'}")


if __name__ == "__main__":
    main()
