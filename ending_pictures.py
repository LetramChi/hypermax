#!/usr/bin/env python3
"""The pictures the MAX characters' endings have only on the PSP: the closing illustrations and Ingrid's own scenes.

The arcade version never had them, so everything goes in new: the 16 x 16 tiles in an unused part of graphics.bin, the pictures
(lists of tiles) in the program and one more bank table that says where each tile is. All of it comes from the user's disc.

Formats (PSP file endNN_u.pac)
  $2000019   offsets of 32 bits, then each tile, compressed: a byte of flags, lowest bit first; 0 = a byte as it is, 1 = copy
             (high half: distance, low half: how many bytes; with no distance, the next byte once more than that). 4 bits a dot.
  $1000019   pictures, 12 bytes: where, columns, rows, x, y, whether the next one is drawn with it. Then, per tile, $FF for a
             gap or 3 bytes: number (2) and row of palette.
  $20004/02  the steps of each animation: time, 0, picture, how many steps to go on to
"""
import struct

FIRST_TILE, LAST_TILE = 0x92800, 0x94000          # nothing there in HSFA's graphics
# HSFA's converter left here Ingrid's pictures with only one of their layers and no tiles; nothing uses them. Ours go on top.
AREA, AREA_END, AREA_START = 0x8FA000, 0x8FDE80, "00020020001f0000"
BANK = 900                                        # tables/f900.bin
GAME_BANK, FACE_CODES = "plan2.bin", 0x1000       # where the faces of the MAX characters are
FACES = 0x7C4348                                  # per character
ZANGIEF, ZANGIEF_SIZE, ZANGIEF_COUNT = 0x326690, 0x500, 5            # his pictures (the machine in pieces...), used by all four
POINTERS = 0x35EFFC                               # per character: the pictures of his ending. The bank goes with them


def unpack(data, at, size):
    out = bytearray()
    while len(out) < size:
        flags = data[at]
        at += 1
        for bit in range(8):
            if len(out) >= size:
                break
            v = data[at]
            at += 1
            if not flags >> bit & 1:
                out.append(v)
            elif v >> 4:
                for _ in range(v & 15):
                    out.append(out[-(v >> 4)])
            else:
                out += bytes((data[at],)) * ((v & 15) + 1)
                at += 1
    return bytes(out[:size])


def tile(data):
    """PSP dots to the board's four planes: there the transparent colour is the first one, here the last."""
    out = bytearray(128)
    for i in range(256):
        v = ((data[i >> 1] >> 4 * (i & 1) & 15) - 1) & 15
        for k in range(4):
            if v >> k & 1:
                out[(i >> 4) * 8 + (i >> 3 & 1) * 4 + k] |= 0x80 >> (i & 7)
    return bytes(out)


class Pictures:
    def __init__(self):
        self.tiles, self.index, self.pictures = [], {}, []          # pictures: [[(time, [(x, y, code, how many, row)])]]

    def runs(self, cells):
        """cells: [(x, y, tile, row)]; tile: its 128 bytes, or what the game's own table says of it."""
        runs = []
        for x, y, content, row in cells:
            if content not in self.index:
                self.index[content] = len(self.tiles)
                self.tiles.append(content)
            code, last = self.index[content], runs[-1] if runs else None
            if last and last[4] == row and last[1] == y and x == last[0] + 16 * last[3] and code == last[2] + last[3] \
                    and code & 15:                # the board draws a wide block with tiles in a row, inside a line of 16
                last[3] += 1
            else:
                runs.append([x, y, code, 1, row])
        return runs[::-1]                         # the first one is drawn on top

    def add_face(self, img, character, table):
        """The game's face of a MAX character. The endings' actor for faces takes them from the wrong bank."""
        long = lambda a: int.from_bytes(img.read(a + 2, 2) + img.read(a, 2), "big")
        at = long(FACES + img.w(FACES + 4) + 8 * character + 4) - 0x1000000
        count, cells = img.w(at + 4) + 1, []
        for i in range(count):
            code, attribute, x, y = struct.unpack(">HHhh", img.read(at + 6 + 8 * i, 8))
            for row in reversed(range((attribute >> 12) + 1)):
                for column in range((attribute >> 8 & 15) + 1):
                    entry = struct.unpack_from("<I", table, 4 * (code + FACE_CODES + column + 16 * row))[0]
                    cells.insert(0, (x + 16 * column, y + 16 * row, entry, attribute & 31))
        self.pictures.append([(0x40FF, self.runs(cells))])
        return ZANGIEF_COUNT + len(self.pictures) - 1
    def add(self, parts, wanted):
        """parts: the file's, by kind. Returns {number on the PSP: number here}."""
        graphics, frames, steps, starts = (parts[k] for k in (0x02000019, 0x01000019, 0x20002, 0x20004))
        out = {}

        def picture(f):
            cells = []
            while True:
                at, columns, rows, x, y, more = struct.unpack_from("<IBBhhH", frames, 12 * f)
                for i in range(columns * rows):
                    if frames[at] == 0xFF:
                        at += 1
                        continue
                    cells.append((i % columns * 16 - x, i // columns * 16 - y, frames[at] << 8 | frames[at + 1], frames[at + 2] & 31))
                    at += 3
                if not more:
                    return cells
                f += 1
        for number in wanted:
            at, listed = 8 * struct.unpack_from("<H", starts, 2 * number)[0], []
            while True:
                time, _, f, _ = struct.unpack_from("<4H", steps, at)
                cells = [(x, y, unpack(graphics, struct.unpack_from("<I", graphics, 4 * n)[0], 128), row)
                         for x, y, n, row in picture(f)]
                listed.append((time, self.runs([c for c in cells if any(c[2])])))
                at += 8
                if time & 0xC000:
                    break
            out[number] = ZANGIEF_COUNT + len(self.pictures)
            self.pictures.append(listed)
        return out

    def install(self, img, slots, graphics, tables, words, pointer):
        """tables: {file name: bytes} of the tables folder; the new bank and its line in carte.txt go in."""
        new = [tile(t) for t in self.tiles if isinstance(t, bytes)]
        if FIRST_TILE + len(new) > LAST_TILE or bytes(graphics[FIRST_TILE * 128:LAST_TILE * 128]).strip(b"\0\xFF"):
            raise SystemExit("ERROR: no room for the endings' pictures in graphics.bin")
        if img.read(AREA, 8).hex() != AREA_START:
            raise SystemExit("ERROR: HSFA's own pictures of Ingrid's ending are not where expected")
        free = AREA

        def put(data):
            nonlocal free
            where, free = free, (free + len(data) + 3) & ~3
            if free > AREA_END:
                raise SystemExit("ERROR: the endings' pictures do not fit")
            img.put(where, data)
            return where
        # Zangief's go first, with their numbers and codes as they are: what the scenery throws around is drawn with them.
        old_key = int.from_bytes(img.read(POINTERS + 4 * 0x10, 4), "big")
        lines = [line for line in tables["carte.txt"].decode("utf-8").splitlines() if not line.endswith(f" {BANK}")]
        old = tables[f"f{[line.split()[2] for line in lines if line.startswith(f'anim {old_key} ')][-1]}.bin"]
        old += b"\xFF" * (-len(old) % 64)
        first_code = len(old) // 4
        graphics[FIRST_TILE * 128:(FIRST_TILE + len(new)) * 128] = b"".join(new)
        starts = []
        for listed in self.pictures:
            frames = []
            for time, runs in listed:
                places = put(words(v for r in runs for v in r[:2]))
                frames.append(put(words((2, len(runs), len(runs) - 1, 0)) + pointer(places) +
                                  words(v for _, _, code, n, row in runs for v in (first_code + code, (n - 1) << 8 | row))))
            first = put(bytes(8 * len(frames) + 12))
            img.put(first, b"".join(words((time, 0)) + pointer(f) for (time, _), f in zip(listed, frames)) + pointer(first))
            starts.append(first)
        offsets = [img.w(ZANGIEF + 2 * i) for i in range(ZANGIEF_COUNT)]
        if offsets != [0x454, 0x3EC, 0x00C, 0x0B0, 0x1A4]:
            raise SystemExit("ERROR: the pictures of Zangief's ending are not where expected")
        copy = put(img.read(ZANGIEF, ZANGIEF_SIZE))
        table = put(bytes(2 * (ZANGIEF_COUNT + len(starts))))
        img.put(table, words([copy + v - table for v in offsets] + [s - table for s in starts]))
        for slot in slots:
            img.put(POINTERS + 4 * slot, pointer(table))
        numbers = iter(range(FIRST_TILE, FIRST_TILE + len(new)))
        tables[f"f{BANK}.bin"] = old + b"".join(struct.pack("<I", next(numbers) if isinstance(t, bytes) else t) for t in self.tiles)
        key = int.from_bytes(pointer(table), "big")
        tables["carte.txt"] = ("\n".join(lines + [f"anim {key} {BANK}"]) + "\n").encode("utf-8")
