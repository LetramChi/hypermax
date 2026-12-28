#!/usr/bin/env python3
"""The MAX characters' own endings, taken from the user's PSP disc (the raw files extract_endings.py writes).

The PSP endings are arcade endings with the same engine: a script of scenes, a list of actors and texts. Maki's is a rework
of Guy's. Everything it needs is already in the program (her ending animations, the actors' code, the backgrounds), except the
script, the actors and the texts, which this file converts. Without the PSP files, the character keeps the borrowed ending.

Formats
  script   words: delay, command, arguments. The command's last hex digit is how many arguments follow.
  actors   32 bytes: class, type, picture, ... x, y ..., first scene, last scene ..., animation bank (the character's number).
           Same order in both; on the PSP byte 4 is a plane (0-7), in the arcade that number << 5.
  texts    x, characters, 0; x, characters, 0. A 'p' in place of the second x means there is no second line.
"""
import struct
from pathlib import Path

import ending_pictures

AREA, AREA_END = 0x7F4800, 0x7FBF00
MIRROR = 0x1000000                                # the engine reads its tables here, so that it doesn't relocate them
ACTORS, COLOURS, MAPS, SCRIPTS, TIMES = 0x4B90B0, 0x4B9230, 0x4B93B0, 0x4B9530, 0x4B96B0      # one entry per character
SECOND = 0xC0                                     # each of the first four has a copy, used in one of the two regions
ANIMATIONS = 0xDF5E20                             # animations for the endings, per character
TEXT_SITE, TEXT_OLD = 0x0A44FA, "d040303000000280" "0000ffffd1c0"
FIRST_TEXT = 0x400
LAST_SCENE = 0xC0                                 # frames, as in the arcade; the PSP waits 448
CHARACTER_COLOURS = 0x47DF70                      # ending palettes per character; slots $2A-$2C are nobody's
TEXT_CODE = (
    "0c400400" "650c"                             # cmpi.w #$400,d0 / bcs game's own text
    "04400400" "41f9{table:08x}"                  # subi.w #$400,d0 / lea our table,a0
    "4e71"
    "d040" "30300000" "02800000ffff" "d1c0" "4e75")                          # what the call replaced / rts

# A guest who didn't fight (Guy in Maki's ending) has no graphics slot of his own: he takes player 1's while Maki is out of
# the picture (before scene $2C) and player 2's afterwards, when Bison is gone. Maki always goes in player 1's.
GUEST = AREA + 0x20
GUEST_CODE = (
    "0c2d000a0005" "663a"                         # cmpi.b #$a,$5(a5) / bne out          (ending)
    "0c2d002701c9" "6632"                         # cmpi.b #$27,$1c9(a5) / bne out       (Maki's)
    "0c000027" "670e"                             # cmpi.b #$27,d0 / beq first
    "0c000007" "6626"                             # cmpi.b #$07,d0 / bne out             (only Guy)
    "0c6d002c01ca" "640a"                         # cmpi.w #$2c,$1ca(a5) / bcc second
    "1b400503" "1b400517" "6014"                  # first: move.b d0,$503(a5) / move.b d0,$517(a5) / bra out
    "1b400903" "1b400917"                         # second, and Maki back in the first
    "1b7c00270503" "1b7c00270517"
    "4ef900079106")                               # out: jmp $79106                      (picks the slot)
GUEST_SITE = 0x7F4700                             # program_fixes.ENDING_ROUTINE, whose last jump comes here

# The sets of palettes of an ending: each is a list of pieces, (kind, which, from, how many) in the game's own tables, or
# ("own", row, how many) in the PSP ending's; or a set of an arcade ending, (ending, set).
BISON, BLANK = 0x14, (0x30, 0x10, 0x60, 1)

# What each ending needs besides the PSP's files:
#   slot, pac, actors     who it is here, the file and where the actors are in BOOT.BIN
#   model                 the arcade ending with the same background maps
#   animations            the ending's animations, already in the program
#   colours, main         the sets of palettes, and which one goes with the stage
#   scenes                each change of scene in order: three positions, order of planes, sprites' set and the planes' three
#   guests                animations with another number in the arcade, per character. Any other guest is in the MAX
#                         character's own graphics (host)
#   closing               the set of the closing picture
#   follow                a stage loaded in the middle takes the last scene's set, not the main one
#   opening               the set until the second group of actors, instead of the main one
#   palettes              actors whose palette is another row here: (class, type, picture): row, or a function of the scene
ENDINGS = {
    0x27: dict(
        slot=0x27, pac="end27_u.pac", actors=0x2C4FF0, model=0x07, animations=0x187E000, colour_slot=0x2B,
        colours=[[("own", 0, 29)], [(0x18, BISON, 0, 32)], [(0x20, BISON, 0, 32)], [(0x28, BISON, 0, 32)],
                 [(0x2C, 4, 0, 31), (0x30, 0x36, 0x40, 1)], [("own", 27, 8)] + [BLANK] * 24,
                 [("own", 0, 26), (0x0C, 0x1C, 0x180, 1), ("own", 27, 2)]],               # 6: with an explosion, for the opening
        main=0, closing=5, opening=6, explosion=0x18,
        scenes=[(0, 0, 0x0830, 0, 6, 1, 2, 3), (0, 0, 0x003D, 0, 0, 1, 2, 3), (0, 0, 0x0020, 0, 0, 1, 2, 4),
                (0, 0, 0x0830, 0, 0, 1, 2, 3), (0, 0, 0x003D, 0, 0, 1, 2, 3)],
        guests={0x0A: {0: 0x40, 1: 0x44, 2: 0x4D, 3: 0x4B, 4: 0x4C}, 0x07: {0x18: 0x40, 0x19: 0x44, 0x1A: 0x43, 0x1B: 0x45}},
        palettes={}, times=(0x0A96, 0x0010, 0x1626)),
    0x26: dict(
        slot=0x26, pac="end26_u.pac", actors=0x2C4A38, model=0x10, animations=0x1840000, colour_slot=0x2A,
        colours=[(0x10, n) for n in range(0x18)] + [
            # $18: Eagle, Guile, Charlie, the beam (2), Bison (5), the tube (5), six rows the forest uses, Bison's face (5), the blast
            [("own", 0, 1), ("own", 4, 1), ("own", 5, 1), (0, 0xF4, 0, 2), (0x0C, BISON, 0x140, 5), (0, 0xC0, 0, 5), BLANK,
             (0, 0xF4, 0, 5), (0, 0x28, 0x160, 5), (0x0C, 0x1C, 0x180, 1), BLANK, BLANK],
            # $19: the base's gate and Guile's face
            [(0, 0x28, 0x160, 5), (0, 0x28, 0x80, 3), (0, 0xE0, 0x40, 2), (0x30, 0x20, 0x100, 2), (0x30, 0x40, 0x100, 4),
             (0x0C, 0x20, 0x140, 5), (0x0C, 0x30, 0x140, 5), BLANK, BLANK, BLANK],
            (0x21, 2), (0x21, 3),                 # $1A, $1B: the Psycho Drive
            (0x1D, 0),                            # $1C: the gate and the beam
            (0x07, 0),                            # $1D: Bison's end
            [("own", 55, 8)] + [BLANK] * 24],
        main=0x18, closing=0x1E,
        scenes=[(0, 0x0001, 0, 0, 0x19, 1, 2, 3), (0, 0x2009, 0x0819, 0, 0x18, 1, 9, 10), (0, 0x0020, 0x2010, 0, 0x1A, 5, 6, 7),
                (0, 0x00F0, 0x004E, 0, 0x1B, 1, 2, 8), (0, 0x0809, 0x0039, 0, 0x1A, 1, 0x10, 3),
                (0, 0x00F0, 0x004E, 0, 0x1B, 1, 2, 8), (0, 0x2009, 0x0819, 0, 0x18, 1, 9, 10), (0, 0x0001, 0, 0, 0x1C, 1, 2, 3),
                (0, 0x202B, 0, 0, 0x1B, 1, 4, 4), (0, 0x00F0, 0x000D, 0, 0x1D, 1, 0x14, 3),
                (0, 0x00F0, 0x282C, 0, 0x1D, 1, 0x14, 3), (0, 0x00F0, 0x000D, 0, 0x1D, 1, 0x14, 3)],
        guests={0x0A: {0: 0x44, 4: 0x41, 8: 0x43, 9: 0x40, 0x0A: 0x41}},
        palettes={(0x49, 0, 0x4A): 6, (0x49, 0, 0x4B): 6, (0x4A, 0, 0x20): 0x0C, (0x4F, 8, 0): 1, (0x4F, 0x0B, 0): 1,
                  (0x49, 0, 0x4C): 0x0F, (0x49, 0, 0x4D): 0x0F, (0x49, 1, 0x6D): 3, (0x50, 0x14, 0x68): 3,
                  (0x49, 0, 0x68): 3, (0x49, 1, 0x68): lambda scene: 0x12 if 0x60 <= scene < 0x70 else 3,
                  (0x49, 0, 0x20): 0x0A, (0x4F, 8, 0x88): 0x18, (0x49, 0, 0x48): 0, (0x49, 0, 0x49): 0,
                  (0x49, 0, 0x1A): 0x13, (0x49, 0, 0x21): 0xF5, (0x49, 0x1F, 0x22): 0xF5, (0x49, 0x1E, 0x22): 0xF5, (0x50, 2, 0x84): 0xF0},
        times=(0x13B0, 0x0010, 0x1F40)),
    0x28: dict(
        slot=0x2D, pac="end28_u.pac", actors=0x2C56D8, model=0x10, animations=0x18B8000, colour_slot=0x2C,
        blocks={12: 0x77, 13: 0x78, 14: 0x79, 15: 0,        # the command room and the Harrier's pilot, side by side
                **dict.fromkeys(range(16, 24), 0x7B)},                          # and the sky that goes by behind the pilot
        colours=[(0x10, n) for n in range(0x18)] + [
            [("own", 0, 26), (0x0C, 0x1C, 0x180, 1)] + [BLANK] * 5,             # $18: and an explosion
            [("own", 0, 3), (0, 0xC0, 0, 5), ("own", 8, 21)] + [BLANK] * 3,                   # $19: with the tube
            (0x00, 1), (0x00, 2), (0x00, 5), (0x00, 3),                         # $1A-$1D: command room and pilot
            [("own", 39, 5), ("own", 5, 21), (0x0C, 0x1C, 0x180, 1)] + [BLANK] * 5,               # $1E: Yun and Yang's picture
            [("own", 31, 8)] + [BLANK] * 24],
        main=0x18, closing=0x1F, follow=True,
        scenes=[(0, 0x00F0, 0x000D, 0, 0x18, 1, 0x14, 3), (0, 0x2009, 0x0819, 0, 0x19, 1, 9, 10),
                (0, 0x1801, 0x0069, 0, 0x18, 0x1A, 0x1C, 0x1D), (0, 0x00F9, 0, 0, 0x18, 0x1A, 0x1B, 0x1D),
                (0, 0x1801, 0x0069, 0, 0x18, 0x1A, 0x1C, 0x1D), (0, 0x2009, 0x0819, 0, 0x19, 1, 9, 10),
                (0, 0x00F0, 0x282C, 0, 0x18, 1, 0x14, 3), (0, 0x00F0, 0x000D, 0, 0x18, 1, 0x14, 3),
                (0, 0x00F0, 0x000A, 0, 0x1E, 1, 0x14, 3)],
        guests={0x0A: {0: 0x40, 1: 0x41, 2: 0x40, 3: 0x46, 4: 0x47, 5: 0x42, 6: 0x5F}},
        palettes={(0x49, 0, 0x40): 3, (0x49, 0, 0x41): 3}, moved={(0x4F, 2, 0x0A): 0x100},      # the pilot: he goes with the map
        without={(0x48, 0, 3)},                   # a flicker of colours: the arcade's number 3 spoils Yun and Yang's
        explosion=0x18, times=(0x0DEA, 0x0010, 0x197A), low_until=0x0A),
    0x29: dict(
        slot=0x2E, pac="end29_u.pac", actors=0x2C5E44, model=0x10, animations=0x18F2000, colour_slot=0x29,
        colours=[(0x10, n) for n in range(0x18)] + [
            # $18: the forest. Its lightning rewrites rows $0F-$14, so the faces (Ingrid, Bison, Rose) go around them
            [("own", 0, 7), ("own", 33, 8), BLANK, (0, 0xF4, 0, 5), ("own", 41, 4)] + [BLANK] * 7,
            [("own", 12, 12), ("own", 45, 8), ("own", 41, 4), ("own", 24, 1)] + [BLANK] * 7,      # $19: Bison's attack
            [("own", 0, 2), ("own", 5, 1), ("own", 7, 5), ("own", 33, 4), ("own", 41, 4), ("own", 53, 6),   # $1A: the rest
             ("own", 43, 2), ("own", 24, 1), ("own", 41, 4)] + [BLANK] * 3,
            [("own", 25, 8)] + [BLANK] * 24,
            [("own", 0, 12), ("own", 33, 12), ("own", 24, 1)] + [BLANK] * 7],                     # $1C: Bison and his machine
        main=0x18, closing=0x1B, follow=True,
        scenes=[(0, 0x00F0, 0x004E, 0, 0x1C, 1, 2, 8), (0, 0x2009, 0x0819, 0, 0x1C, 1, 9, 10),
                (0, 0x00F0, 0x000D, 0, 0x19, 1, 0x14, 3), (0, 0x00F0, 0x282C, 0, 0x19, 1, 0x14, 3),
                (0, 0x00F0, 0x000D, 0, 0x19, 1, 0x14, 3), (0, 0x2009, 0x0819, 0, 0x1A, 1, 9, 10),
                (0, 0x00F0, 0x004E, 0, 0x1A, 1, 2, 8), (0, 0x00F0, 0x003A, 0, 0x1A, 1, 0x14, 3)],
        guests={0x0A: {1: 0x44, 2: 0x40, 3: 0x41}},
        palettes={(0x4A, 0, 0x29): lambda scene: 7 if scene < 0x10 else 0x0C if scene < 0x30 else 8,
                  (0x4A, 0, 0x0A): lambda scene: 0x0B if scene < 0x10 else 0x10,
                  (0x4A, 0, 0x09): lambda scene: 0x15 if scene < 0x10 else 0x19},
        times=(0x0F86, 0x0010, 0x1B16), low_until=0x10),
}
OTHER_ANIMATIONS = {0x1C: (30,), 0x3D: (30,), 0x53: (29, 30), 0x57: (26, 27, 28, 29)}      # arguments that are animations too
EFFECTS = {(0x48, 1, 2): 6, (0x48, 1, 3): 5, (0x48, 1, 4): 8, (0x48, 0, 4): 1, (0x48, 0, 5): 1, (0x49, 0x16, 0x79): 0x53}   # class, type, number
FIRST_PICTURE = 0x70                              # class $49 from here on: pictures only the PSP has


# What Fei Long leaves behind in his attack (class $4B, type $55) is created with nobody's graphics: now, with his.
TRAIL_SITE, TRAIL_OLD, TRAIL = 0x3B3F5C, "422c007f" "422c007e", "196e007e007e" "4e71"

# The MAX versions brought new behaviours for the actors. HSFA has them all in place, but the tables that choose them still
# lead to empty routines: whoever had one of them was not seen (Eagle hitting the machine, Yun's and Bison's last fight).
BEHAVIOURS = [(0x0B233C, 0x0BF506, 0x3B38BC), (0x0B2342, 0x0BF50E, 0x3B3B3E), (0x0B2348, 0x0BF516, 0x3B3CB6),     # $4B52-$4B54
              (0x0B234E, 0x0BF51E, 0x3B3E4E), (0x0B2354, 0x0BF526, 0x3B411C), (0x0B235A, 0x0BF52E, 0x3B4A34),     # $4B55-$4B57
]
# Yun's last fight, where Yang joins him. The converted routine had lost sight of him: his speed was stored in the wrong
# half, he was hidden until the end, nobody moved him, Yun was the one given his attack, at double speed, and the place
# where Bison is held came from an empty field.
YANG = [(0x3B4400, "297c040000000040297cf800ffff0044", "297c000004000040297c0000f8000044"), (0x3B4B18, "3d6900500012", "3d6900720012"),
        (0x3B4428, "196e0078007b", "422c007b4e71")]
YANG_STEP, YANG_STEP_OLD = 0x3B4682, "670c4eb9000942644eb900094264"      # one animation step of Yun's, or none in slow motion
YANG_STEP_CODE = "6706" "4ef900094264" "326e0036" "52290033" "4e75"      # then Yang waits too: his own code moves him on
# What those behaviours create was drawn behind the background: plane 7 is written $E000 here.
PLANES, PLANE_OLD, PLANE = (0x3B3830, 0x3B6440), bytes.fromhex("397c00070018"), bytes.fromhex("397ce0000018")
YANG_FALL, YANG_FALL_OLD = 0x3B42AA, "4eb900028d6e4eb900094264"          # what Yun does until Yang lands
YANG_FALL_CODE = (
    "326e0036"                                    # movea.w $36(a6),a1                   (Yang)
    "20290040" "4840" "22290010" "4841" "d280" "4841" "23410010"      # his x plus his speed
    "20290044" "4840" "22290014" "4841" "d280" "4841" "23410014"      # and his y
    "30290016" "b06e0064" "6c22"                  # still above the ground: out
    "422e0066" "542e0004" "336e00640016"          # Bison is let go of, next state, and Yang on the ground
    "7000" "102e007a" "5c40"                      # his attack is six animations after Yun's first
    "2f0e" "2c49" "4eb9000b52e4" "2c5f" "4e75")   # the routine that sets it wants him in a6

def fail(text):
    raise SystemExit("ERROR: " + text)


def pac(data):
    count, out, at = struct.unpack_from("<I", data)[0], [], 0x800
    for i in range(count):
        kind, size = struct.unpack_from("<II", data, 8 + 8 * i)
        out.append((kind, data[at:at + size]))
        at += (size + 0x7FF) // 0x800 * 0x800
    return out


def words(values):
    return b"".join(struct.pack(">H", v & 0xFFFF) for v in values)


def crossed(data):                                # the engine reads the bytes of these tables in pairs, swapped
    data = bytes(data) + b"\0" * (len(data) & 1)
    out = bytearray(data)
    out[0::2], out[1::2] = data[1::2], data[0::2]
    return bytes(out)


def pointer(address):                             # and the pointers with their two words swapped
    address += MIRROR if address < MIRROR else 0
    return struct.pack(">HH", address & 0xFFFF, address >> 16)


def script(data, e, first_text=FIRST_TEXT):
    source, out, i = [v for (v,) in struct.iter_unpack("<H", data[:len(data) & ~1])], [], 0
    started, pending, after = False, 0, []
    out.append([0, 0x0B00])                        # the two fighters leave: the actors take their place
    scenes, main, stage, planes = iter(e["scenes"]), e.get("opening", e["main"]), False, (1, 2, 3)
    while i + 1 < len(source):
        delay, command = source[i:i + 2]
        n = command & 15
        a = source[i + 2:i + 2 + n]
        i += 2 + n
        if command & 0xFF == 0x34:                # text
            a[2] = a[3] = first_text + a[2]
        elif command == 0x1109:                   # scene
            out += [[delay + pending, 0x2700], [0, 0x0A02, 0, 0]]     # no rain and the camera still
            command, a, delay, pending, stage = 0x1108, list(next(scenes)), 0, 0, False
            if e.get("follow"):
                main, planes = a[4], a[5:]
        elif command == 0x1402:
            stage = True
            command, a, after = 0x1401, [a[0] * 2], [[0, 0x1904, 4, main, 0, 29]]    # the stage brings its own palettes
        elif command == 0x0402:
            # The picture goes to black first, before the next group of actors comes in, and the forest's leaves are taken
            # away: they would be drawn with the new stage's people.
            at = next((k for k in range(len(out) - 1, -1, -1) if out[k][1] == 0xF501 and not any(c[0] for c in out[k + 1:])), len(out))
            dark = next((c[1] == 0x0200 for c in reversed(out) if c[1] & 0xFFF in (0x200, 0x904, 0x108, 0x204)), False)
            first = out[at][0] if at < len(out) else delay + pending
            if at < len(out):
                out[at] = [0] + out[at][1:]
            out[at:at] = [[first + (16 if at == len(out) and dark else 0), 0x2700]] if dark else [[first, 0x0200], [16, 0x2700]]
            command, delay, pending = 0x1401 if len(a) == 1 or a[1] == 0 else 0x0401, 2, 0
            after = [[0, 0x1904, 4, main, 0, 29]] if command == 0x1401 else [[0, 0x0904, 4, e["closing"], 0, 8]]
            a = [a[0] * 2]
        elif command & 0xFF == 0x05:              # group of actors and palettes: the stage or the scene brings these
            command, a = 0xF501, a[:1]
        elif command == 0x0904:                   # load pictures: here, the sprite palettes, and only at the start
            if i > len(source) // 2:
                pending += delay
                continue
            command, a = 0x1904, [4, main, 0, 29]
        elif command in (0x1204, 0x3204) and stage:           # it came with them
            pending += delay
            continue
        elif command in (0x1204, 0x3204):         # colours of the background
            command, a = 0x1204, [main, *planes]
        elif command >> 8 == 0x0A and not started:            # the first scene goes on with the fight's camera
            pending += delay
            continue
        elif command == 0xA200:                   # to white at once; here that number never comes back from it
            command = 0x4200
        elif command == 0x6200 and out[-1][1] != 0x4200:      # back from white: otherwise it blacks the screen out
            pending += delay
            continue
        if command == 0xF501 and a[0] == 2 and "opening" in e:
            main = e["main"]
        started = started or command == 0x0301 or command & 0xFF == 0x34
        out += [[delay + pending, command] + a] + after
        pending, after = 0, []
    assert out[-1][1] == 0                        # command 0: the end
    out[-1][0] = min(out[-1][0], LAST_SCENE)
    return words(v for c in out for v in c)


def groups_of(boot, e):
    """Where each group of actors starts, and where the last one ends."""
    at = lambda va: va + 0x74
    long = lambda va: struct.unpack_from("<I", boot, at(va))[0]
    first, last = long(e["actors"]), long(e["actors"] + 4)
    groups = []
    for p in range(first, last, 4):
        if not 0x2B0000 <= long(p) < first:       # the list of groups ends where the scene list begins
            break
        groups.append(long(p))
    return groups, first


def wanted_pictures(boot, e):
    """The pictures this ending has that the arcade does not."""
    groups, end = groups_of(boot, e)
    found = [boot[p + 0x74:p + 0x78] for p in range(groups[0], end, 32)]
    return sorted({r[3] for r in found if is_picture(r)})


def is_picture(r):
    return r[0] & 0x7F == 0x4E or r[0] & 0x7F == 0x49 and r[3] >= FIRST_PICTURE and (r[0] & 0x7F, r[1], r[3]) not in EFFECTS


def actors(boot, e, pictures):
    at = lambda va: va + 0x74
    groups, first = groups_of(boot, e)
    index, body = [], b""
    for g, start in enumerate(groups):
        stop, index_at = (groups + [first])[g + 1], 2 * len(groups) + len(body)
        index.append(index_at)
        for p in range(start, stop, 32):
            r = bytearray(boot[at(p):at(p) + 32])
            r[0] &= 0x7F
            row = e["palettes"].get((r[0], r[1], r[3]))
            if r[:2] == b"\x49\x2E" or (r[0], r[1], r[3]) in e.get("without", ()):     # the first does nothing
                continue
            if r[0] == 0x4F and r[1] == 0x19 and "explosion" in e:      # an explosion the arcade has with another number
                r[:8], r[30:32] = bytes((0x4F, 8, 0, 0x88, r[4], 0, e["explosion"], 0)), bytes((2, 6))
            if is_picture(r):                     # the $80 is "from the pictures of this ending"
                if r[1] == 0x30:                  # flies away; the arcade can only move in a straight line
                    r[1], r[16:20] = 0x11, bytes((2, 0, 0, 0x1A))
                r[0], r[1], r[3] = 0x49, r[1] | 0x80, pictures[r[3]]
                if r[4] & 7 < 7:                  # behind those of plane 7, as with the pipes below
                    r[5] = 6
            if r[:4] == b"\x49\0\0\x41" and r[4] & 7 < 7:       # the machine's pipes go behind the people: on the PSP because
                r[5] = 6                          # of their plane, which here only counts against the background
            r[4] = (r[4] & 7) << 5
            if r[7] == 0xFF:                      # on the PSP, "go on from the actor before"
                r[7] = 0
            if r[0] == 0x4F and r[1] == 4:        # frame of the picture
                body += crossed(bytes((0x4F if not g else 0x49, 0x0F if not g else 0, 0, 0x5D, 0xE0, 0, 1, 0, 0xC0, 0, 0x80, 0))
                                + bytes(8) + r[20:])
                continue
            x = int.from_bytes(r[8:10], "little") + e.get("moved", {}).get((r[0], r[1], r[3]), 0)
            r[8:10] = x.to_bytes(2, "little")
            if r[0] == 0x4A:                      # a face
                r[10] += 0x10
                if "face" in pictures and r[3] == int(e["pac"][3:5], 16):   # the MAX character's own: another picture
                    r[0], r[1], r[3], r[14], r[26] = 0x49, 0x91, pictures["face"], r[10], r[24]
            if r[0] == 0x4B and r[1] == 0x1C and not r[14]:       # height it walks to
                r[14] = r[10]
            if row is not None:
                r[6] = row(r[24]) if callable(row) else row
            if r[0] == 0x4B:
                if r[31] in e["guests"]:
                    r[3] = e["guests"][r[31]].get(r[3], r[3])
                    for i in OTHER_ANIMATIONS.get(r[1], ()):
                        r[i] = e["guests"][r[31]].get(r[i], r[i])
                else:
                    r[31] = e["slot"]             # host
                if not g and r[24] < e.get("low_until", 0x100):         # first scene: the fight's camera is lower than the PSP's
                    r[10] += 0x18
                    r[14] += 0x18 if r[14] else 0
            r[3] = EFFECTS.get((r[0], r[1], r[3]), r[3])
            body += crossed(r)
        body += bytes((0, 0, 0xFF, 0xFF))[2:] + b"\0\0"
    return words(index) + body


def palettes(data):
    """The PSP ending's palettes as the arcade's: there the transparent colour is the first one, here the last."""
    out = []
    for at in range(0, len(data) - 31, 32):
        c = struct.unpack_from("<16H", data, at)
        out += [(v >> 1 & 15) << 8 | (v >> 6 & 15) << 4 | (v >> 11 & 15) for v in c[1:]] + [0]
    return words(out)


def texts(data):
    out = []
    for i in range(0, len(data) - 127, 128):
        line = data[i + 1:i + 128].rstrip(b"\0")
        if line:
            out.append(line + b"\0" + (b"" if b"\0" in line else b"p"))
    return out


def text_table(lines):
    table, body = [], b""
    for t in lines:
        table.append(2 * len(lines) + len(body))
        body += t + b"\0" * (len(t) & 1)
    return words(table) + crossed(body)


def apply(img, folder, graphics, tables):
    """img: program_fixes.Image; graphics: bytearray; tables: {file name: bytes}, ending_pictures
    changes it. Returns how many endings it put in (0 if there are no PSP files or it was already done)."""
    folder = Path(folder)
    todo = {k: e for k, e in ENDINGS.items() if (folder / e["pac"]).is_file()}
    if not todo or not (folder / "BOOT.BIN").is_file():
        return 0
    if img.read(TEXT_SITE, 2) == b"\x4e\xb9":
        return 0
    if img.read(TEXT_SITE, 14) != bytes.fromhex(TEXT_OLD) or any(img.read(AREA, AREA_END - AREA)):
        fail("unexpected code where the endings' texts are chosen")
    boot, free = (folder / "BOOT.BIN").read_bytes(), AREA + 0x70

    def put(data):
        nonlocal free
        where = free
        if where + len(data) > AREA_END:
            fail("the endings do not fit")
        img.put(where, data)
        free = (where + len(data) + 15) & ~15
        return where
    drawn = ending_pictures.Pictures()
    lines = []                                    # the texts of every ending go in one table
    for number, e in todo.items():
        parts = {kind: data for kind, data in pac((folder / e["pac"]).read_bytes())}
        first_text = FIRST_TEXT + len(lines)
        lines += texts(next(d for k, d in parts.items() if k >> 16 == 1))
        slot = 4 * e["slot"]
        pictures = drawn.add(parts, wanted_pictures(boot, e))
        if number == 0x29:                        # the only one whose own face speaks
            pictures["face"] = drawn.add_face(img, e["slot"], tables[ending_pictures.GAME_BANK])
        for base, data in ((ACTORS, actors(boot, e, pictures)), (SCRIPTS, script(parts[0x20000], e, first_text))):
            where = put(data)
            for region in (0, SECOND):
                img.put(base + region + slot, pointer(where))
        img.put(CHARACTER_COLOURS + 4 * e["colour_slot"], pointer(put(palettes(parts[0x04000019]))))
        sets = []
        for wanted in e["colours"]:
            if isinstance(wanted, tuple):         # as it is in an arcade ending
                where = img.read(COLOURS + 4 * wanted[0], 4)
                where = int.from_bytes(where[2:], "big") << 16 | int.from_bytes(where[:2], "big")
                where = where - 0x4000 if where < MIRROR else where - MIRROR
                sets.append(img.read(where + 4 * wanted[1], 4))
            else:
                pieces = [(0, 4 * e["colour_slot"], 32 * q[1], q[2]) if q[0] == "own" else q for q in wanted]
                sets.append(pointer(put(words(v for q in pieces for v in q))))
        listed, maps = put(b"".join(sets)), None
        if "blocks" in e:                         # the model's maps with some pictures changed (16 blocks of 256 x 256 dots)
            where = img.read(MAPS + 4 * e["model"], 4)
            where = int.from_bytes(where[2:] + where[:2], "big")
            data = bytearray(crossed(img.read(where - 0x4000 if where < MIRROR else where - MIRROR, 0x5C)))
            for i, block in e["blocks"].items():
                data[12 + i] = block
            maps = pointer(put(crossed(data)))
        for region in (0, SECOND):
            img.put(COLOURS + region + slot, pointer(listed))
            img.put(MAPS + region + slot, maps or img.read(MAPS + region + 4 * e["model"], 4))
        img.put(ANIMATIONS + slot, pointer(e["animations"]))
        img.put(TIMES + 6 * e["slot"], words(e["times"]))
    if img.read(TRAIL_SITE, 8) != bytes.fromhex(TRAIL_OLD):
        fail("unexpected code in the MAX endings' actors")
    img.put(TRAIL_SITE, bytes.fromhex(TRAIL))
    for site, empty, routine in BEHAVIOURS:
        if img.read(site, 6) != b"\x4e\xf9" + empty.to_bytes(4, "big"):
            fail("unexpected code where the MAX endings' behaviours are chosen")
        img.put(site + 2, routine.to_bytes(4, "big"))
    routines = img.read(PLANES[0], PLANES[1] - PLANES[0])
    for at in range(0, len(routines) - 5, 2):
        if routines[at:at + 6] == PLANE_OLD:
            img.put(PLANES[0] + at, PLANE)
    for site, before, after in YANG + [(YANG_FALL, YANG_FALL_OLD, "4ef9" + put(bytes.fromhex(YANG_FALL_CODE)).to_bytes(4, "big").hex() + "4e71" * 3),
                                       (YANG_STEP, YANG_STEP_OLD, "4eb9" + put(bytes.fromhex("4a83" + YANG_STEP_CODE)).to_bytes(4, "big").hex() + "4e71" * 4)]:
        if img.read(site, len(before) // 2) != bytes.fromhex(before):
            fail("unexpected code in Yun's last fight")
        img.put(site, bytes.fromhex(after))
    table = put(text_table(lines))
    drawn.install(img, [e["slot"] for e in todo.values()], graphics, tables, words, pointer)
    img.put(AREA, bytes.fromhex(TEXT_CODE.format(table=table + MIRROR)))
    img.put(GUEST, bytes.fromhex(GUEST_CODE))
    old = img.read(GUEST_SITE, 0x80)
    jump = old.find(b"\x4e\xf9\x00\x07\x91\x06")
    if jump < 0:
        fail("the endings' actors routine (program_fixes.endings) must go in first")
    img.put(GUEST_SITE + jump + 2, GUEST.to_bytes(4, "big"))
    img.put(TEXT_SITE, b"\x4e\xb9" + (AREA).to_bytes(4, "big") + b"\x4e\x71" * 4)
    return len(todo)
