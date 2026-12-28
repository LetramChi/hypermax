#!/usr/bin/env python3
"""Endings of the 4 MAX characters: takes what they need from the Street Fighter Alpha 3 MAX disc (PSP, USA).

  python extract_endings.py --iso media\\alpha3-max-usa.iso --out endings

It writes, in --out:
  raw\\           the files as they are on the disc
  preview\\NN\\    each character's texts (texts.txt) and pictures (PNG)
  endings_psp.zip  the raw files with their SHA-256, for the conversion

It only reads the disc and changes nothing in the game. Python 3.8+, no extra packages.
"""
import argparse, hashlib, json, re, struct, sys, zipfile, zlib
from pathlib import Path

SECTOR = 2048
FIGHTERS = {"26": "Eagle", "27": "Maki", "28": "Yun", "29": "Ingrid"}      # numbers on the PSP
BOOT_SHA = "3b613b5a580bb67bf380d130b57c61b6355d7c792886c3a89292f6aaef294acb"
SYSTEM = ["PSP_GAME/SYSDIR/BOOT.BIN"]
# end: ending; op: prologue; bd: rival dialogue; win: victory; pl: fighter (it also holds an ending's guests)
DATA = ["endcom.pac", "end10_u.pac"] + [f"{k}{n}_u.pac" for n in FIGHTERS for k in ("end", "op", "bd", "win", "pl")]


def fail(text):
    raise SystemExit("ERROR: " + text)


class Iso:
    def __init__(self, path):
        self.f, self.files = open(path, "rb"), {}
        head = self.read(16 * SECTOR, SECTOR)
        if head[1:6] != b"CD001":
            fail(f"{path} is not an ISO image (if it is a .cso, convert it to .iso first)")
        self.walk(*struct.unpack_from("<I4xI", head, 158), "", set())

    def read(self, at, size):
        self.f.seek(at)
        data = self.f.read(size)
        if len(data) != size:
            fail("the ISO is cut short")
        return data

    def walk(self, lba, size, parent, seen):
        if lba in seen:
            return
        seen.add(lba)
        data, at = self.read(lba * SECTOR, size), 0
        while at < size:
            n = data[at]
            if not n:
                at = (at // SECTOR + 1) * SECTOR
                continue
            r = data[at:at + n]
            at += n
            name = r[33:33 + r[32]]
            if name in (b"\0", b"\1"):
                continue
            where, length = struct.unpack_from("<I4xI", r, 2)
            path = parent + name.decode("latin-1").split(";")[0]
            if r[25] & 2:
                self.walk(where, length, path + "/", seen)
            else:
                self.files[path.upper()] = (where * SECTOR, length)

    def get(self, path):
        if path.upper() not in self.files:
            fail(f"the disc has no {path}: is it Street Fighter Alpha 3 MAX for PSP, USA?")
        return self.read(*self.files[path.upper()])


def pac(data, name):
    count, payload = struct.unpack_from("<II", data)
    if not 0 < count <= 255 or payload + SECTOR != len(data):
        fail(f"{name}: unexpected archive format")
    out, at = [], SECTOR
    for i in range(count):
        kind, size = struct.unpack_from("<II", data, 8 + 8 * i)
        out.append((kind, data[at:at + size]))
        at += (size + SECTOR - 1) // SECTOR * SECTOR
    return out


def png(path, w, h, rgba):
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    rows = b"".join(b"\0" + rgba[y * w * 4:(y + 1) * w * 4] for y in range(h))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


def colour(v, bgr565=False):
    if bgr565:
        return bytes(((v & 31) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v >> 11) * 255 // 31, 255))
    return bytes(((v & 31) * 255 // 31, (v >> 5 & 31) * 255 // 31, (v >> 10 & 31) * 255 // 31, 255 if v >> 15 else 0))


def texture(data):
    """(width, height, RGBA) or None. Indexed textures come out in grey: the disc doesn't say which palette they use."""
    at = data.find(b"PVRT", 0, 64)
    if at < 0:
        return None
    pixel, kind, w, h = struct.unpack_from("<BB2xHH", data, at + 8)
    body, n = data[at + 16:], w * h
    if kind == 1 and len(body) >= n * 2:
        table = {}
        out = bytearray()
        for (v,) in struct.iter_unpack("<H", body[:n * 2]):
            if v not in table:
                table[v] = colour(v, pixel == 1)
            out += table[v]
        return w, h, bytes(out)
    if kind == 5 and len(body) >= n // 2:
        grey = [bytes((i * 17,) * 3 + (255 if i else 0,)) for i in range(16)]
        return w, h, b"".join(grey[b & 15] + grey[b >> 4] for b in body[:n // 2])
    if kind == 7 and len(body) >= n:
        return w, h, b"".join(bytes((b, b, b, 255 if b else 0)) for b in body[:n])
    return None


def main():
    p = argparse.ArgumentParser(description="Takes the endings of the 4 MAX characters from the PSP disc")
    p.add_argument("--iso", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True)
    a = p.parse_args()
    if not a.iso.is_file():
        fail(f"{a.iso} not found")
    iso = Iso(a.iso)
    raw = a.out / "raw"
    raw.mkdir(parents=True, exist_ok=True)
    sums = {}
    for path in SYSTEM + [f"PSP_GAME/USRDIR/usa/data/{n}" for n in DATA]:
        data, name = iso.get(path), path.split("/")[-1]
        (raw / name).write_bytes(data)
        sums[name] = hashlib.sha256(data).hexdigest()
    if sums["BOOT.BIN"] != BOOT_SHA:
        print("WARNING: BOOT.BIN is not the one from the USA disc (ULUS10062 1.00); send the zip anyway")
    for number, who in FIGHTERS.items():
        folder = a.out / "preview" / f"{number}_{who}"
        folder.mkdir(parents=True, exist_ok=True)
        lines, pictures = [], 0
        for name in (f"op{number}_u.pac", f"bd{number}_u.pac", f"end{number}_u.pac"):
            for i, (kind, data) in enumerate(pac((raw / name).read_bytes(), name)):
                if kind & 0xFFFF0000 == 0x00010000:
                    lines.append(f"== {name} entry {i}")
                    lines += [m.group().decode() for m in re.finditer(rb"[\x20-\x7e]{3,}", data)]
                elif kind & 0xFFFF0000 & 0x10000000:
                    t = texture(data)
                    if t:
                        png(folder / f"{name.split('_')[0]}_{i:02d}.png", *t)
                        pictures += 1
        (folder / "texts.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
        print(f"  {who:7} {len(lines)} lines of text, {pictures} pictures")
    target = a.out / "endings_psp.zip"
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("sha256.json", json.dumps(sums, indent=1))
        for name in sums:
            z.write(raw / name, name)
    print(f"Done: {target} ({target.stat().st_size / 1e6:.1f} MB)")


if __name__ == "__main__":
    main()
