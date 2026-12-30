#!/usr/bin/env python3
"""Prepares the game's data from the player's own three games. HyperSFAMax-player.exe starts it from its first screen.

  python prepare_game.py --anthology anthology.iso --max alpha3max.iso --arcade sfa3.zip --out data
  python prepare_game.py --check anthology|max|arcade FILE        only looks at one file

It does what steps 2, 3 and 4 of hypermax.ps1 do, with the same scripts, and it only reads the games. What it has done is
kept in a work folder until the end, so after a failure or a stop it goes on from there. The folder for the data gets its
final name only when everything is complete and is exactly what the exe expects (expected.json).

For whoever started it, it writes lines that begin with @:
  @progress <0 to 100> <what it is doing>      @error <what happened>      @done
Everything else goes to setup_log.txt, next to the data folder.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import stat
import subprocess
import sys
import threading
import time
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOLS = HERE.parent if (HERE.parent / "save_graft.py").is_file() else HERE / "tools"     # the repository, or the player's package
ENGINE = TOOLS / "third_party/alpha-anthology"
HSFA = TOOLS / "third_party/hsfa"
RECIPE = "tools/greffe-arcade/construction/ro9a41/greffe/vars_ro9a45_max_140.txt"
# The same settings as step 2 of hypermax.ps1: the four MAX characters, all with Arcade mode.
SETTINGS = (" MAX_PERSOS=26,27,2d,2e MAX_MARKED_GRID=1 MAX_FULL_ROSTER=1 MAX_ALL_COMBAT=1 MAX_CPU=1 MAX_ARCADE=1"
            " X2_VALEURS=26,27,2d,2e MAX_SEUIL_ARCADE=0 CONV_JUMEAU=1 MAX_BIO=1 X2_BUDGET=1E000")
ARCADE_FILES = [f"sz3.{n}m" for n in range(13, 21)]
KINDS = ("anthology", "max", "arcade")     # Alpha Anthology (PS2, USA), Alpha 3 MAX (PSP, USA), Alpha 3 (arcade)
WORK_BYTES, DATA_BYTES = 4_300_000_000, 2_100_000_000     # measured: 4.0 and 1.9
X = ".exe" if os.name == "nt" else ""


class Problem(Exception):
    """Something the player can understand and act on."""


def say(line):
    print(line, flush=True)


# ---------------------------------------------------------------- the three games
def iso_files(path):
    """The disc, with .files {path: (position, size)}, or None if it is not an ISO."""
    sys.path.insert(0, str(TOOLS))
    import extract_endings
    try:
        return extract_endings.Iso(path)
    except (SystemExit, Exception):       # its fail() ends the program: here it only means "not this"
        return None


def check(kind, path):
    """Raises Problem if the file is not the game it should be. Quick: it does not read the whole disc."""
    path = Path(path)
    if not path.is_file():
        raise Problem(f"{path.name} is not there any more")
    if kind == "arcade":
        if not zipfile.is_zipfile(path):
            raise Problem(f"{path.name} is not a zip file")
        with zipfile.ZipFile(path) as z:
            have = {os.path.basename(i.filename).lower(): i for i in z.infolist()}
        missing = [n for n in ARCADE_FILES if n not in have and n[:-1] not in have]
        if missing:
            raise Problem(f"{path.name} is not this game: {missing[0]} is missing")
        return
    if path.suffix.lower() in (".chd", ".cso", ".7z", ".zip", ".rar"):
        raise Problem(f"{path.name} is compressed: convert it to .iso first")
    disc = iso_files(path)
    if disc is None:
        raise Problem(f"{path.name} is not a complete .iso disc image")
    names = {n.upper().lstrip("/"): size for n, (_, size) in disc.files.items()}
    size = path.stat().st_size
    end = max((at + length for at, length in disc.files.values()), default=0)
    if kind == "anthology":
        if "SLUS_213.17" not in names or "X_DATA.BIN" not in names or "Y_DATA.BIN" not in names:
            raise Problem(f"{path.name} is not this game: SLUS-21317 is needed")
    else:
        if "PSP_GAME/SYSDIR/BOOT.BIN" not in names or "PSP_GAME/USRDIR/USA/DATA/END26_U.PAC" not in names:
            raise Problem(f"{path.name} is not this game: ULUS-10062 is needed")
        import extract_endings
        if hashlib.sha256(disc.get("PSP_GAME/SYSDIR/BOOT.BIN")).hexdigest() != extract_endings.BOOT_SHA:
            raise Problem(f"{path.name} is another version: ULUS-10062, 1.00 is needed")
    if end > size:
        raise Problem(f"{path.name} is cut short: it should have at least {end / 1e9:.2f} GB")


# ---------------------------------------------------------------- folders
def clean(path):
    """HSFA does not work in a path with spaces, and a long one goes over what Windows allows."""
    return re.fullmatch(r"[A-Za-z0-9_.:\\/~-]{1,60}", str(path)) is not None


def work_folder(asked, out):
    if asked:
        if not clean(asked):
            raise Problem(f"The work folder cannot have spaces or accents, and must be short: {asked}")
        return asked
    near = out.parent / "setup_work"
    places = [near]
    if os.name == "nt":
        places += [Path(os.environ.get("PUBLIC", "C:\\Users\\Public")) / "HyperSFAMax-setup", Path(near.anchor) / "HyperSFAMax-setup"]
    else:
        places += [Path("/var/tmp/HyperSFAMax-setup")]
    for place in places:
        if not clean(place):
            continue
        try:
            place.mkdir(parents=True, exist_ok=True)
            (place / "test").write_bytes(b"")
            (place / "test").unlink()
            return place
        except OSError:
            continue
    raise Problem("Move the game to a folder with a short path without spaces, such as C:\\HyperSFAMax, and try again")


def remove(folder):
    def retry(func, path, _):
        try:
            os.chmod(path, stat.S_IWRITE)
            func(path)
        except OSError:
            pass
    if folder.is_dir():
        shutil.rmtree(folder, **({"onexc": retry} if sys.version_info >= (3, 12) else {"onerror": retry}))


def check_space(work, out):
    needs = {}
    for place, size in ((work, WORK_BYTES), (out.parent, DATA_BYTES)):
        disk = place.stat().st_dev
        needs[disk] = (place, max(size, needs.get(disk, (place, 0))[1]))     # the biggest part of the work folder goes before the music comes
    # what an earlier try left counts as free
    used = sum(f.stat().st_size for kept in (work, out.with_name(out.name + ".part")) for f in kept.rglob("*") if f.is_file() and not f.is_symlink())
    for place, size in needs.values():
        if shutil.disk_usage(place).free + used < size:
            raise Problem(f"There is not enough free space in {place.anchor or place}: {size / 1e9:.1f} GB are needed while preparing")


# ---------------------------------------------------------------- progress
class Progress:
    """Between two known points it goes on with the clock, never past the second one."""
    def __init__(self):
        self.lock = threading.Lock()
        self.low = self.high = 0.0
        self.seconds, self.since, self.text, self.shown = 1.0, time.monotonic(), "", None
        threading.Thread(target=self.loop, daemon=True).start()

    def span(self, low, high, seconds, text):
        with self.lock:
            self.low, self.high = max(low, self.now()) if self.shown else low, high
            self.seconds, self.since, self.text = max(1.0, seconds), time.monotonic(), text
        self.show()

    def now(self):
        part = (time.monotonic() - self.since) / self.seconds
        return self.low + max(0.0, self.high - self.low) * min(0.97, part if part < 0.7 else 0.7 + (part - 0.7) * 0.4)

    def show(self):
        with self.lock:
            line = f"@progress {self.now():.1f} {self.text}"
            if line != self.shown:
                self.shown = line
                say(line)

    def loop(self):
        while True:
            time.sleep(1)
            self.show()


# ---------------------------------------------------------------- the steps
def environment(work):
    """Nothing from this computer's own Python or compilers gets in: everyone must get the same data."""
    keep = {k: v for k, v in os.environ.items()
            if not k.upper().startswith(("PYTHON", "HSFA", "HA_", "MAX_")) and k.upper() not in ("CC", "CXX")}
    if os.name == "nt":
        root = os.environ.get("SystemRoot", "C:\\Windows")
        keep["PATH"] = f"{root}\\System32;{root}"
        for path in [p for p in keep if p.upper() == "PATH" and p != "PATH"]:
            del keep[path]
    temp = work / "tmp"
    temp.mkdir(exist_ok=True)
    tool = HERE / "bin" / ("hsfa_rejeu_iso" + X)
    if tool.is_file():
        keep["HSFA_REJEU_ISO"] = str(tool)
    keep.update(PYTHONUTF8="1", PYTHONUNBUFFERED="1", PYTHONDONTWRITEBYTECODE="1", PYTHONNOUSERSITE="1",
                TEMP=str(temp), TMP=str(temp), TMPDIR=str(temp))
    return keep


class Steps:
    def __init__(self, a, work, log):
        self.a, self.work, self.log, self.env = a, work, log, environment(work)
        self.progress = Progress()

    def write(self, line):
        self.log.write(line + "\n")
        self.log.flush()

    def run(self, what, script, *arguments, line=None, cwd=None):
        command = [sys.executable, str(script), *map(str, arguments)]
        self.write(f"\n=== {what}: " + " ".join(command))
        start, last = time.monotonic(), ""
        p = subprocess.Popen(command, env=self.env, cwd=cwd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")
        for text in p.stdout:
            text = text.rstrip()
            if line and line(text):
                continue
            self.write(text)
            if text.startswith("ERROR:"):
                last = text[6:].strip()
        code = p.wait()
        self.write(f"=== {what}: code {code}, {time.monotonic() - start:.0f} s")
        if code:
            self.journals()
            raise Problem(f"{what} failed" + (f": {last}" if last else ". Try again; if it repeats, setup_log.txt says why"))

    def journals(self):
        """HSFA explains its failures in its own files: the end of the latest ones goes to the log."""
        folder = self.work / "hsfa_out/hsfa-travail/journaux"
        found = sorted(folder.glob("*.log"), key=lambda f: f.stat().st_mtime) if folder.is_dir() else []
        for f in found[-2:]:
            self.write(f"--- end of {f.name}")
            self.write("\n".join(f.read_text(encoding="utf-8", errors="replace").splitlines()[-60:]))

    def graft(self):
        graft = self.work / "graft"
        if (graft / "graft.json").is_file():
            return graft
        hsfa, out = self.work / "hsfa", self.work / "hsfa_out"
        self.progress.span(1, 2, 5, "Getting the tools ready")
        remove(hsfa)              # always a clean copy: a stopped run could have left it half changed
        shutil.copytree(HSFA, hsfa, ignore=shutil.ignore_patterns("__pycache__", ".git", "venv"))
        recipe = hsfa / RECIPE
        recipe.write_bytes(recipe.read_bytes() + SETTINGS.encode())
        self.run("Adjusting the tools", TOOLS / "patch_hsfa.py", hsfa)
        first, last = 2.0, 80.0

        def line(text):
            m = re.match(r"@left (\d+) (\d+) (\w+)", text)
            if not m:
                return False
            left, total = int(m[1]), max(1, int(m[2]))
            at = first + (last - first) * max(0.0, 1 - left / total)
            # the next point is not known: the longest step takes less than half of the total
            self.progress.span(at, min(last, at + (last - first) * 0.45), total * 0.45, "Putting the MAX characters into the game")
            self.write(text)
            return True
        self.run("Putting the MAX characters into the game", HERE / "hsfa_step.py", hsfa, "--anthology", self.a.anthology,
                 "--psp-iso", self.a.max, "--arcade", self.a.arcade, "--jeux", "hyperarcademax", "--sortie", out,
                 "--flux-format", "adx", "--oui", line=line, cwd=hsfa)
        self.progress.span(80, 84, 25, "Saving the characters")
        self.run("Saving the characters", TOOLS / "save_graft.py", "--hsfa-work", out / "hsfa-travail", "--hsfa-src", hsfa, "--out", graft)
        self.write(f"work folder: {sum(f.stat().st_size for f in self.work.rglob('*') if f.is_file() and not f.is_symlink()) / 1e9:.2f} GB")
        remove(out)               # it is the biggest part, and nothing else needs it
        remove(hsfa)
        return graft

    def music(self, data):
        def line(text):
            m = re.search(r"music (\d+)/(\d+)", text)
            if m:
                at = 84 + 11 * int(m[1]) / int(m[2])
                self.progress.span(at, min(95, at + 1), 5, "Taking the music and voices")
            return False
        self.progress.span(84, 85, 10, "Taking the music and voices")
        self.run("Taking the music and voices", TOOLS / "prepare_hypermax_audio.py", "--repo", ENGINE, "--iso", self.a.anthology,
                 "--out", data / "audio", line=line)

    def data(self, graft, data):
        self.progress.span(95, 97, 6, "Taking the endings")
        endings = self.work / "endings"
        self.run("Taking the endings", TOOLS / "extract_endings.py", "--iso", self.a.max, "--out", endings)
        self.progress.span(97, 99, 10, "Writing the game's data")
        self.run("Writing the game's data", TOOLS / "prepare_hypermax_data.py", "--graft", graft, "--out", data, "--endings", endings / "raw")


def verify(data, expected):
    """The exe only takes the program it was made for, and a difference anywhere else would be a fault nobody sees."""
    if not expected or not expected.is_file():
        return "not compared (there is no expected.json)"
    for name, sha in json.loads(expected.read_text(encoding="utf-8")).items():
        path = data / name
        if not path.is_file():
            raise Problem(f"{name} was not made")
        if hashlib.sha256(path.read_bytes()).hexdigest() != sha:
            raise Problem(f"{name} is not what this version of the game expects. Please report it with setup_log.txt")
    return "the same as expected"


def prepare(a):
    out = a.out.resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    for name in KINDS:
        setattr(a, name, getattr(a, name).resolve())
    log_path = out.parent / "setup_log.txt"
    with log_path.open("w", encoding="utf-8") as log:
        try:
            log.write(f"Python {sys.version}\n{sys.platform}  data: {out}\n")
            say("@progress 0.0 Checking the games")
            for kind in KINDS:
                path = getattr(a, kind)
                check(kind, path)
                log.write(f"{kind}: {path.name}, {path.stat().st_size:,} bytes\n")
            work = work_folder(a.work, out)
            log.write(f"work: {work}\n")
            check_space(work, out)
            data = out.with_name(out.name + ".part")
            steps, start = Steps(a, work, log), time.monotonic()
            graft = steps.graft()
            steps.music(data)
            steps.data(graft, data)
            steps.progress.span(99, 100, 5, "Checking the result")
            log.write(f"result: {verify(data, a.expected)}\n")
            old = out.with_name(out.name + ".old")
            remove(old)
            if out.exists():
                out.rename(old)
            data.rename(out)
            remove(old)
            remove(work)
            log.write(f"done in {time.monotonic() - start:.0f} s\n")
        except Problem as e:
            log.write(f"PROBLEM: {e}\n")
            say(f"@error {e}")
            return 1
        except Exception as e:
            import traceback
            log.write(traceback.format_exc())
            say(f"@error {type(e).__name__}: {e}")
            return 1
    say("@done")
    return 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--check", nargs=2, metavar=("KIND", "FILE"))
    p.add_argument("--anthology", type=Path)
    p.add_argument("--max", type=Path)
    p.add_argument("--arcade", type=Path)
    p.add_argument("--out", type=Path, help="data")
    p.add_argument("--work", type=Path, help="work folder; empty: next to the game, or a public one if that path has spaces")
    p.add_argument("--expected", type=Path, default=HERE / "expected.json")
    a = p.parse_args()
    if a.check:
        if a.check[0] not in KINDS:
            p.error("--check anthology, max or arcade")
        try:
            check(*a.check)
        except Problem as e:
            say(f"@error {e}")
            return 1
        say("@done")
        return 0
    if not (a.anthology and a.max and a.arcade and a.out):
        p.error("--anthology, --max, --arcade and --out are needed")
    return prepare(a)


if __name__ == "__main__":
    sys.exit(main())
