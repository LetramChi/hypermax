#!/usr/bin/env python3
"""Fixes to the Hyper MAX program that do not need the graft to be rebuilt (step 4 of hypermax.ps1).

1) Per-character tables left at 40 slots ($00-$27), which Yun ($2D) and Ingrid ($2E) read out of range.

How it showed (Dec 22): Yun lost 1 point per hit against Chun-Li. The life subtraction ($00DD18) uses a "defense" taken
from a table per victim; slot $2D fell on unrelated data and gave the maximum reduction. The 75 tables HSFA extends
(x2_tables.tsv) do not include these.

They are copied to the free area of T4 ($7F2000-$7F37FF) with 48 slots, and the instructions that read them are changed.
New slots: Ryu's value (entry 0), and $2F = $27; the same convention HSFA uses for anything without data of its own.

2) Victory icon (V, S...) that sometimes did not show (Maki vs Birdie, Dec 22). The game records it when the winner
starts the pose ($073FFC), and the pose waits for the loser to finish falling. If the last hit sends them far away, the
round closes first (~155 frames after the KO if the CPU wins, or when skipping the pose with a button) and the icon was
lost, with any character. Now, when the KO wait ends ($017ECC), it is recorded if still missing.

3) Eagle's eyes on the victory screen, 4) Zangief in the borrowed ending of the 4 MAX characters,
5) the prologue pages Eagle, Yun and Ingrid were missing, 6) the Versus RESULT screen, 7) voices and cries that were mute
or someone else's, 8) the MAX names on the select screen ribbons, 9) the pose and sign when the CPU wins, 10) the WINNER
text of the MAX characters, 11) the speed of the "?" slots, 12) the damage of blocked specials, 13) what the training
menu needs, 14) the tables per version, which broke the graphics of the Alpha 1 and 2 versions, 15) the endings of those
versions, and 16) longer closing pictures: see below.

Standalone use:  python program_fixes.py <data/hyper-max folder> [endings\\raw folder]   (safe to repeat: the second time nothing changes)
"""
import hashlib
import json
import sys
from pathlib import Path

import ending_pictures
import max_endings

EXTRA_BASE = 0x410000
AREA, AREA_END = 0x7F2000, 0x7F3800
OLD_SLOTS, NEW_SLOTS = 0x28, 0x30
ROW = 32                 # row = 16 damage/difficulty levels ($126) + 16 spare

# (table, kind, "lea table.l,An" instructions that read it, use)
TABLES = [
    (0x14BB74, "rows", [0x00E462], "defense against normal hits"),
    (0x14BC84, "rows", [0x00E1CE], "defense against hits of type $21 > 0 (the Yun vs Chun-Li case)"),
    (0x14BD54, "rows", [0x00E1DA], "same, when the victim is the CPU ($124)"),
    (0x14BDA4, "rows", [0x00E2AC], "defense against hits of type $21 < 0"),
    (0x14BE74, "rows", [0x00DF08], "guarded or reduced damage"),
    (0x1776C0, "block", [0x015A20], "random pick of 1 among several actions"),
    (0x0D46C0, "flat4", [0x0789E4, 0x078AE4, 0x078C22], "minimum and maximum distance in air combos"),
]
# Table $14BDA4 also cut the character down to 32 slots (& $1F): Eagle read Dan's, etc.
MASKS = [(0x00E2B6, "0240001f", "0240003f"),
            (0x00E568, "0244001f", "0244003f")]   # random with low life: the table already has 48 rows

# Victory icon: own routine and the place it is called from
ICON_ROUTINE = 0x7F2F00
ICON_SITE = (0x017ECC, "4a2d00b96608422d008e422d00bc")
ICON_CODE = (
    "48e78088"                    # movem.l d0/a0/a4,-(a7)
    "4a2d015b" "6638"             # tst.b $15b(a5) / bne end      (no winner)
    "4a2d010c" "6632"             # tst.b $10c(a5) / bne end      (draw)
    "4a6d0138" "662c"             # tst.w $138(a5) / bne end      (1 on 1 only)
    "386d013a"                    # movea.w $13a(a5),a4           winner
    "7000" "102c0127" "6720"      # rounds won -> d0 / beq end
    "41ec0129" "d0c0"             # lea $129(a4),a0 / adda.w d0,a0
    "2f08" "0a2f00010003" "205f"  # swapped bytes: address ^ 1
    "4a10" "660c"                 # already recorded? / bne end
    "102c00b5" "0200007f" "1080"  # victory type ($b5) without the $80 mark
    "4e71"
    "4cdf1101"                    # end: movem.l (a7)+,d0/a0/a4
    "4a2d00b9" "6608" "422d008e" "422d00bc" "4e75")   # what the original place had

# Borrowed ending of the MAX characters (Zangief and Honda): Zangief's graphics are only translated correctly if he is in a
# player slot. When his actor is created in the ending ($FF8004 = $A), the MAX slot becomes Zangief's: the MAX one is done.
ZANGIEF_ROUTINE = 0x7F2F80
ZANGIEF_SITES = [0x0B21F2, 0x0B738A, 0x0B73B6]     # jsr $79106: picks the graphics bank of actor d0
ZANGIEF_CODE = (
    "0c000010" "6628"             # cmpi.b #$10,d0 / bne on       (Zangief)
    "0c2d000a0005" "6620"         # cmpi.b #$a,$5(a5) / bne on    (ending)
    "0c2d00260503" "6508"         # cmpi.b #$26,$503(a5) / bcs    (is player 1 a MAX character?)
    "1b400503" "1b400517"         # move.b d0,$503(a5) / move.b d0,$517(a5)
    "0c2d00260903" "6508"         # the same with player 2
    "1b400903" "1b400917"
    "4ef900079106")               # on: jmp $79106

ENDING_COMPANIONS = 0x35EFFC

# Versus RESULT screen: the list has 40 rows ($00-$27) and none belongs to the MAX characters. Their matches were added to
# other rows (Yun on Adon, Ingrid on Sodom) and the highlight read random texts. Now they are not recorded per character
# (the totals per player are) nor highlighted.
RESULT_ROUTINES = [
    (0x7F3700, "7000102a01170c0000266502588f4e75", 0x0185C2, "7000102a0117"),           # record
    (0x7F3720, "1010206f00042e9f0c00002664064ef900008cd44e75", 0x0089F4, "1010205f610002da"),    # highlight player 1
    (0x7F3740, "1010206f00042e9f0c000026640a060000284ef900008cd44e75", 0x008A32, "1010205f0600002861000298")]   # highlight player 2

# Prologues: the game's page number only goes up to 127 and the 4 MAX characters were 3 short (Eagle, Yun and Ingrid
# lost a page). They get their own numbering: new lists and a separate page index.
PROLOGUE_LISTS, PROLOGUE_PAGES = 0x4B6480, 0x7E8000
PROLOGUE_ROUTINE, PROLOGUE_AREA = 0x7F2FC0, 0x7F3000
LISTS_SITE = (0x0BA7D0, "47f9014b6480")               # lea lists,a3
PAGE_SITE = (0x0BA826, "0240007f5340d040")           # and #$7f / -1 / x2
MISSING_PAGES = {                                   # character: (position, page)
    0x26: (1, b"\x19He craves to experience all\0\x2eof the fighting arts.\0"),
    0x2D: (2, b"\x12\"He's mixed up with some drug\0\x19dealers!\" If that's true...\0"),
    0x2E: (2, b"\x0bShe is dashing towards the dark\0\x0bominious clouds covering Earth.\0")}


def prologues(img):
    """Builds the new lists and index. If this build already has all 14 pages (or lacks the 4 MAX), it does nothing."""
    def byte(a):
        return img.read(a ^ 1, 1)[0]

    def listed(i):
        a, out = PROLOGUE_LISTS + img.w(PROLOGUE_LISTS + 2 * i), []
        while len(out) < 8:
            out.append(byte(a))
            if out[-1] & 0x80:
                return out
            a += 1
        return None
    lists = [listed(i) for i in range(NEW_SLOTS)]
    if [len(lists[i] or []) for i in (0x26, 0x27, 0x2D, 0x2E)] != [2, 3, 3, 3]:
        return False
    if img.read(LISTS_SITE[0], 6).hex() != LISTS_SITE[1] or img.read(PAGE_SITE[0], 8).hex() != PAGE_SITE[1]:
        raise SystemExit("ERROR: unexpected code in the prologue reader")
    pages = []                          # text of each page, own numbering from 1
    for i in (0x26, 0x27, 0x2D, 0x2E):
        texts = []
        for n in lists[i]:
            a, t = PROLOGUE_PAGES + img.w(PROLOGUE_PAGES + 2 * ((n & 0x7F) - 1)), bytearray()
            while t.count(0) < 2:         # two lines, each ending in 0
                t.append(byte(a))
                a += 1
            texts.append(bytes(t))
        if i in MISSING_PAGES:
            texts.insert(*MISSING_PAGES[i])
        lists[i] = [len(pages) + k + 1 for k in range(len(texts))]
        lists[i][-1] |= 0x80
        pages += texts

    def block(parts, start):           # index of relative words + parts in a row, bytes swapped
        body, pos = b"", []
        for q in parts:
            pos.append(start + len(body))
            body += q
        body += b"\0" * (len(body) & 1)
        swapped = bytes(body[k ^ 1] for k in range(len(body)))
        return b"".join(v.to_bytes(2, "big") for v in pos) + swapped
    a = block([bytes(x if x else lists[0]) + b"\0" for x in lists], 2 * NEW_SLOTS)
    pages_at = PROLOGUE_AREA + (len(a) + 15 & ~15)
    b = block(pages, 2 * len(pages))
    if pages_at + len(b) > RESULT_ROUTINES[0][0]:
        raise SystemExit("ERROR: the prologues do not fit in the reserved area")
    img.put(PROLOGUE_AREA, a)
    img.put(pages_at, b)
    img.put(PROLOGUE_ROUTINE, bytes.fromhex(
        "0c2d00260147" "6506"             # cmpi.b #$26,$147(a5) / bcs   (is it a MAX character?)
        "43f9" + (0x1000000 | pages_at).to_bytes(4, "big").hex() +   # lea own pages,a1
        PAGE_SITE[1] + "4e75"))
    img.put(LISTS_SITE[0] + 2, (0x1000000 | PROLOGUE_AREA).to_bytes(4, "big"))
    img.put(PAGE_SITE[0], bytes.fromhex("4eb9") + PROLOGUE_ROUTINE.to_bytes(4, "big") + bytes.fromhex("4e71"))
    return True


# Eagle's eyes on the victory screen: the conversion lost their layer, and 39 pixels of the portrait showed the background.
# These are the shades of the PSP's drawing (2 black ... f white). The portrait's skin palette does not use color 0 in its 6
# variants: it is set to near white; the darker shades take the nearest color it already has.
EYE_PALETTE = 0x779010 + 0x20             # variant v: + $100*v
EYES = {0xBBE47: {12: (4, "523"), 13: (3, "cd624"), 14: (3, "9fa225"), 15: (3, "69ca9")},                 # tile: row: (x, shades)
        0xBBE66: {0: (4, "556")},
        0xBBE67: {0: (1, "bda225"), 1: (1, "9de86c6"), 2: (2, "68ab")}}
EYE_SHADES = {2: 1, 3: 2, 4: 3, 5: 5, 6: 7, 7: 8, 8: 9, 9: 10}                                           # the rest: color 0


def eagle_eyes(graphics, extra):
    """graphics and extra: bytearray. Returns True if it painted, False if already done or if the portrait is not there."""
    pal = [EYE_PALETTE + 0x100 * v - EXTRA_BASE for v in range(6)]
    if any(bytes(extra[a:a + 2]) != b"\x00\xf0" for a in pal):
        return False
    points = [(t * 128 + y * 8 + (x + i) // 8 * 4, 0x80 >> (x + i) % 8, EYE_SHADES.get(int(shade, 16), 0))
              for t, rows in EYES.items() for y, (x, shades) in rows.items() for i, shade in enumerate(shades)]
    if any(not graphics[a + k] & b for a, b, _ in points for k in range(4)):
        return False                       # those pixels are not transparent: it is not the same portrait
    for a, b, color in points:
        for k in range(4):
            if not color >> k & 1:
                graphics[a + k] &= ~b & 0xFF
    for a in pal:
        extra[a:a + 2] = b"\x0e\xee"
    return True


class Image:
    def __init__(self, program, extra):
        self.p, self.x = bytearray(program), bytearray(extra)

    def _place(self, a):
        return (self.p, a) if a < len(self.p) else (self.x, a - EXTRA_BASE)

    def read(self, a, n):
        b, i = self._place(a)
        return bytes(b[i:i + n])

    def put(self, a, data):
        b, i = self._place(a)
        b[i:i + len(data)] = data

    def w(self, a):
        return int.from_bytes(self.read(a, 2), "big")


def source_slot(i):
    return i if i < OLD_SLOTS else (OLD_SLOTS - 1 if i == NEW_SLOTS - 1 else 0)


def signed16(v):
    return v - 0x10000 if v & 0x8000 else v


def build(img, table, kind):
    if kind == "flat4":
        return b"".join(img.read(table + 4 * source_slot(i), 4) for i in range(NEW_SLOTS))
    if kind == "block":
        # every slot points to the same block: 32 draws + 8-byte actions
        start = {img.w(table + 2 * i) for i in range(OLD_SLOTS)}
        if len(start) != 1:
            raise SystemExit(f"ERROR: table ${table:06X} does not have a single block; check it")
        d = table + signed16(start.pop())
        draws = img.read(d, 32)
        length = 32 + 8 * (max(draws) + 1)
        return (2 * NEW_SLOTS).to_bytes(2, "big") * NEW_SLOTS + img.read(d, length)
    rows, order = {}, []
    for i in range(OLD_SLOTS):
        o = signed16(img.w(table + 2 * i))
        if o not in rows:
            rows[o] = 2 * NEW_SLOTS + ROW * len(order)
            order.append(o)
    head = b"".join(rows[signed16(img.w(table + 2 * source_slot(i)))].to_bytes(2, "big") for i in range(NEW_SLOTS))
    return head + b"".join(img.read(table + o, ROW) for o in order)


# 7) Voices and cries. HSFA sends new sound commands for the Alpha 1 and 2 versions (ids $30-$7F): $2000+c and
# $3000+c are recordings from those games and $4000+8v+n is cry n of version v. The native audio uses the
# Alpha 3 bank, which lacks them, so they were mute. They go back to the same character's Alpha 3 voice, copied from its
# original table, still in the program. Eagle, Maki, Yun and Ingrid had Ryu's cries and KO ($0300): now they
# ask for their own with that same per-version code, and the exe turns it into their voice (hypersfaMaxCry, hypersfa_main.cpp).
CRIES, GUARD_VOICE = 0xC56510, 0xC56610          # one word per version (128)
VOICES, VOICES_END, VOICES_LOGICAL = 0xC56710, 0xC5B010, 0xE70200     # 80 x 4 word tables of the old versions
VOICE_POINTERS, VERSION_BASE = 0x1BF4D4, 0x0D61C0
TO_ORIGINAL = -0x4EF140                            # PS2 address of the original table -> address in program.bin
MAX_IDS = (0x26, 0x27, 0x2D, 0x2E)


def sounds(program, extra):
    """Changes `extra` in place; returns how many words changed (0 if already done)."""
    img, n = Image(program, extra), 0
    pointer = lambda v: img.w(VOICE_POINTERS + 4 * v) | img.w(VOICE_POINTERS + 4 * v + 2) << 16
    base = lambda v: img.read((VERSION_BASE + v) ^ 1, 1)[0]

    def change(a, value):
        nonlocal n
        if img.w(a) != value:
            img.put(a, value.to_bytes(2, "big"))
            n += 1

    for table, rest in ((CRIES, 0), (GUARD_VOICE, 5)):
        if img.w(table) != 0x300 + rest:
            raise SystemExit(f"ERROR: the cry table ${table:06X} changed")
        for v in range(0x30, 0x80):
            if 0x2000 <= img.w(table + 2 * v) < 0x4800:
                change(table + 2 * v, img.w(table + 2 * base(v)))
        for v in MAX_IDS:
            own = 0x4000 + 8 * v + rest
            if img.w(table + 2 * v) not in (0x300 + rest, own):
                raise SystemExit(f"ERROR: unexpected cry in version ${v:02X}")
            change(table + 2 * v, own)
    for v in range(0x30, 0x80):
        t = pointer(v) - VOICES_LOGICAL + VOICES
        if not VOICES <= t < VOICES_END:
            continue
        # Zangief... ($78) uses its own from row 26 on; the rest, their character's whole table
        original = pointer(base(v)) + TO_ORIGINAL + (0xD0 if v == 0x78 else 0)
        fresh = {}
        for i in range(320):
            x, y = img.w(t + 2 * i), img.w(original + 2 * i)
            if x != y and 0x2000 <= x < 0x4000:           # the end of the table holds other data, equal in both
                if not 0x200 <= y < 0x800:
                    raise SystemExit(f"ERROR: unexpected original voice (version ${v:02X}, word {i})")
                fresh[t + 2 * i] = y
        for a, y in fresh.items():
            change(a, y)
    extra[:] = img.x
    return n


# 8) Name ribbons on the select screen ("1P RYU 1P RYU...": at the top, and sideways when picking the ISM). They are 8 lists
# of 48 slots {mark, period, record}: horizontal and vertical x P1 and P2 x Japanese and American names. In HSFA, Eagle,
# Yun and Ingrid still used RYU's record and Maki JULI&JUNI's (defect noted in INTEGRATION-MAX-UPPER.md, 7).
# The horizontal names are already drawn in HSFA's graphics; the vertical ribbon is text, letter by letter.
RIBBONS, RIBBON_AREA, RIBBON_AREA_END = 0x7C8B18, 0x7F3800, 0x7F3C00
RECORD_1P, RECORD_2P, FROM_PS2 = 0x1AACAC, 0x1AB4C0, 0x4EF140
MAX_RIBBONS = (   # id, name, first tile - $1000, tiles wide
    (0x26, "EAGLE", 0xC83E, 4), (0x27, "MAKI", 0xC84E, 3), (0x2D, "YUN", 0xC85E, 2), (0x2E, "INGRID", 0xC86E, 4))
RIBBON_WIDE = {2: (14, 0x15, 0x69C330, 0x40), 3: (12, 0x18, 0x69C368, 0x50), 4: (10, 0x19, 0x69C398, 0x60)}   # records, pieces, positions, period
RIBBON_TALL = {3: ("1PYUN" * 4, 0x69C438, 0x4C), 4: ("MAKI1P" * 3 + "MAKI", 0x69C4E4, 0x58),                 # text, positions, period
               5: ("LE1PEAGLE1PEAGLE1PEAGLE", 0x69C488, 0x64), 6: ("1PINGRID" * 3, 0x69C5A8, 0x70)}


def ribbons(program, extra):
    """Changes `extra` in place; returns how many words changed (0 if already done)."""
    img = Image(program, extra)
    words = lambda *v: b"".join(x.to_bytes(2, "big") for x in v)
    pointer = lambda p: (p & 0xFFFF, p >> 16)
    area, a = [], RIBBON_AREA
    slots = []                                  # (address, period, new record)
    for listed in range(8):
        vertical, player = listed >= 4, listed % 4 // 2
        for ident, name, tile, width in MAX_RIBBONS:
            if listed % 2 == 0:                    # Japanese and American share the record
                if vertical:
                    text, positions, period = RIBBON_TALL[len(name)]
                    if player:
                        text = text.replace("1P", "2P")
                    pieces = [0x80 + ord(c) for c in text]
                    data = words(10, len(pieces), len(pieces) - 1, 0x1C, *pointer(positions), *pieces)
                else:
                    n, total, positions, period = RIBBON_WIDE[width]
                    color = 0x1D + player
                    data = words(12, total, n - 1, 0, *pointer(positions),
                                     *((0x694 + player, color, tile, (width - 1) << 8 | color) * (n // 2)))
                a = (a + 3) & ~3
                area.append((a, data))
                new = (period, a | 0x1000000)
                a += len(data)
                slots.append((RIBBONS + listed * 0x180 + ident * 8, *new))
                slots.append((RIBBONS + (listed + 1) * 0x180 + ident * 8, *new))
    if a > RIBBON_AREA_END:
        raise SystemExit("ERROR: the ribbons do not fit in their area")
    # check the lists are the expected ones: Ryu in slot 0 of each
    if img.read(RIBBONS + 4, 4) != words(*pointer(RECORD_1P + FROM_PS2)) or \
            img.read(RIBBONS + 2 * 0x180 + 4, 4) != words(*pointer(RECORD_2P + FROM_PS2)):
        raise SystemExit("ERROR: the select screen ribbon lists moved")
    n = 0
    for where, data in area + [(d + 2, words(period, *pointer(record))) for d, period, record in slots]:
        if img.read(where, len(data)) != data:
            img.put(where, data)
            n += len(data) // 2
    extra[:] = img.x
    return n


# 10) Vertical "WINNER: EAGLE" on the victory screen (Eagle, Maki, Yun, Ingrid): their records kept Upper data. The list of
# positions ($967ADA / $967AB2) is $014FEDFA / $014FEDD2 in Hyper, those of AKUMA and RYU; and the name ($9290-$9293, here
# Japanese letters) is drawn in HSFA's graphics at tiles $BC67E-$BC681 (code $C87E-$C881).
WINNER = ((0x742618, 0x967ADA, 0x14FEDFA), (0x742654, 0x967ADA, 0x14FEDFA),
           (0x742690, 0x967AB2, 0x14FEDD2), (0x7426CC, 0x967ADA, 0x14FEDFA))


def winner_text(program, extra):
    """Changes `extra` in place; returns how many words changed (0 if already done)."""
    img, n = Image(program, extra), 0
    parts = lambda p: ((p & 0xFFFF), p >> 16)
    for k, (a, before, after) in enumerate(WINNER):
        changes = [(a + 2 * i, v, w) for i, (v, w) in enumerate(zip(parts(before), parts(after)))]
        changes += [(a + 8 + 8 * i, 0x9290 + k, 0xC87E + k) for i in range(5)]
        for where, old, new in changes:
            if img.w(where) not in (old, new):
                raise SystemExit(f"ERROR: unexpected WINNER record at ${where:06X}")
            if img.w(where) != new:
                img.put(where, new.to_bytes(2, "big"))
                n += 1
    extra[:] = img.x
    return n


# 9) Round lost to the CPU. HSFA's Arcade part (RESULTAT_CPU, $0BE81C) skipped the result phase (ff800c = $A)
# when the winner is the CPU as player 2: no pose or sign, straight to the next round. With the CPU as player 1
# it does not skip it, and neither does the PS2 Hyper. The last BEQ of the condition becomes BRA: it is never skipped.
LOSS_SITE = (0x0BE82C, "0c6d8800013a66104a2d0924", "670a", "600a")


def lost_round(program):
    """Changes `program` (bytearray) in place; returns how many words changed (0 if already done)."""
    a, context, before, after = LOSS_SITE
    b = a + len(context) // 2
    if program[a:b].hex() != context or program[b:b + 2].hex() not in (before, after):
        raise SystemExit(f"ERROR: unexpected code at ${a:06X} (round result)")
    if program[b:b + 2].hex() == after:
        return 0
    program[b:b + 2] = bytes.fromhex(after)
    return 1


# 11) "?" slots on the select screen: they drew a character per frame (60 per second) and none could be made out.
# Now it changes every 4 frames. The original block at $080B5C moves to its own routine.
RANDOM_SITE = (0x080B5C, "4a2e003e670c610002621d40010361001360")
RANDOM_ROUTINE = 0x7F3770
RANDOM_CODE = (
    "4a2e003e" "671a"             # tst.b $3e(a6) / beq end       (is the cursor on "?"?)
    "102d0081" "02000003" "6610"  # frame clock & 3 / bne end
    "4eb900080dc6"                # jsr draw
    "1d400103"                    # move.b d0,$103(a6)
    "4ef900081ecc"                # jmp update character
    "4e75")


def random_slots(program, extra):
    """Changes both in place; returns how many words changed (0 if already done)."""
    img = Image(program, extra)
    site, before = RANDOM_SITE
    code = bytes.fromhex(RANDOM_CODE)
    after = bytes.fromhex("4eb9") + RANDOM_ROUTINE.to_bytes(4, "big") + bytes.fromhex("4e71" * 6)
    current = img.read(site, len(after))
    if current == after and img.read(RANDOM_ROUTINE, len(code)) == code:
        return 0
    if current.hex() != before or any(img.read(RANDOM_ROUTINE, len(code))):
        raise SystemExit(f"ERROR: unexpected code at ${site:06X} (random slots): {current.hex()}")
    img.put(RANDOM_ROUTINE, code)
    img.put(site, after)
    program[:], extra[:] = img.p, img.x
    return 1


# 11b) START on the character grid started the roulette (a random character). On PS2 the roulette is on SELECT and HSFA
# moves it to the Coin button inside its emulator core; here it read START again. It is taken out: random characters
# come only from the "?" slots, and START keeps its other uses (EX versions, S-ISM).
ROULETTE_SITE = (0x080A8E, "4a2e00d3670000a6", "600000aa4e714e71")   # tst.b $d3(a6) / beq.w -> bra.w

# 11c) A second player could not join while a round was being fought. Routine $008802, called on every frame of the round,
# marks "no challenger" ($8e) when the only player is on his own side, as on PS2. In Arcade (title cursor 0) it is
# skipped, so START on the other side brings HERE COMES A NEW CHALLENGER at any moment, as in the arcade.
JOIN_SITE = (0x008802, "4a2d008b662e")
JOIN_ROUTINE = 0x7F3C60
JOIN_CODE = (
    "4a2dc201" "670c"             # tst.b -$3dff(a5) / beq end    (Arcade: nothing to mark)
    "4a2d008b" "6606"             # tst.b $8b(a5) / bne end       (what the original place had)
    "4ef900008808"                # jmp back
    "4e75")
# When he joins on the select screen he is given Ken ($103), but not the character the cursor starts from ($117), which
# the entrance from the title ($016988) does convert: his cursor appeared on Ryu. Two routines do it: $0BAB60, with both
# players already in when the screen opens, and $0A1A6C, for whoever presses START while the other one is choosing.
KEN_SITE = (0x0BABC6, "1b7c00010903")   # move.b #1,$903(a5)
KEN_ROUTINE = 0x7F3CA0
KEN_CODE = "1b7c00010903" "1b7c00010917" "4e75"
OWN_SITE = (0x0A1ACE, "1d6e01610103")   # move.b $161(a6),$103(a6)    ($161: his own character, Ryu or Ken)
OWN_ROUTINE = 0x7F3CC0
OWN_CODE = "1d6e01610103" "1d6e01610117" "4e75"


def second_player(program, extra):
    """Changes both in place; returns how many sites changed (0 if already done)."""
    img = Image(program, extra)
    n = 0
    site, before, after = ROULETTE_SITE
    current = img.read(site, len(after) // 2).hex()
    if current not in (before, after):
        raise SystemExit(f"ERROR: unexpected code at ${site:06X} (roulette on START): {current}")
    if current == before:
        img.put(site, bytes.fromhex(after)); n += 1
    for (site, before), jump, routine, code in ((JOIN_SITE, "4ef9", JOIN_ROUTINE, bytes.fromhex(JOIN_CODE)),
                                                (KEN_SITE, "4eb9", KEN_ROUTINE, bytes.fromhex(KEN_CODE)),
                                                (OWN_SITE, "4eb9", OWN_ROUTINE, bytes.fromhex(OWN_CODE))):
        after = bytes.fromhex(jump) + routine.to_bytes(4, "big")
        current = img.read(site, len(after))
        if current == after and img.read(routine, len(code)) == code:
            continue
        if current.hex() != before or any(img.read(routine, len(code))):
            raise SystemExit(f"ERROR: unexpected code at ${site:06X} (second player): {current.hex()}")
        img.put(routine, code); img.put(site, after); n += 1
    program[:], extra[:] = img.p, img.x
    return n


# 11d) Round that never ended. The winner's pose can be skipped with a button: the WIN sign then leaves early and marks
# "finished" (7 in $12d). If the KO band ended on that very frame, it wrote its 4 over the 7 and the result phase waited
# forever. The bands now write it only if no later step has begun, so they also leave the screen when they should.
BAND_SITES, BAND_BEFORE = (0x09159E, 0x091612, 0x091664, 0x09167C, 0x09CC68), "1b7c0004012d"   # move.b #4,$12d(a5)
BAND_ROUTINE = 0x7F3C80
BAND_CODE = "0c2d0005012d" "6406" + BAND_BEFORE + "4e75"      # cmpi.b #5,$12d(a5) / bcc end / move.b #4,$12d(a5) / rts


def ko_band(program, extra):
    """Changes both in place; returns how many sites changed (0 if already done)."""
    img = Image(program, extra)
    n = 0
    code, after = bytes.fromhex(BAND_CODE), bytes.fromhex("4eb9") + BAND_ROUTINE.to_bytes(4, "big")
    if img.read(BAND_ROUTINE, len(code)) != code:
        if any(img.read(BAND_ROUTINE, len(code))):
            raise SystemExit(f"ERROR: ${BAND_ROUTINE:06X} is in use (KO band)")
        img.put(BAND_ROUTINE, code)
    for site in BAND_SITES:
        current = img.read(site, 6)
        if current == after:
            continue
        if current.hex() != BAND_BEFORE:
            raise SystemExit(f"ERROR: unexpected code at ${site:06X} (KO band): {current.hex()}")
        img.put(site, after); n += 1
    program[:], extra[:] = img.p, img.x
    return n


# 12) Damage of blocked specials and supers. Routine $0E6FC must cut it to 1/4, 1/8 or 1/16 depending on both ISMs.
# The three reductions exist ($0E7E6, $0E7F8 and $0E80A), but the table that picks one ($0C4E70 and $0C4E90) kept PS2
# addresses and HSFA left out the jump: a blocked special took as much as an unblocked one, from any character.
GUARD_SITE = (0x00E7A0, "d04048e7000840e73f2d87e03f2d87e2285f44df")
GUARD_ROUTINE = 0x7F37A0
GUARD_CODE = (
    "024000ff"                    # andi.w #$ff,d0                 d0 = ISM + ISM + 2 (0 to 4)
    "0c6d4e9087e0" "670e"         # cmpi.w #$4e90,-$7820(a5) / beq second table
    "0c400002" "650e"             # cmpi.w #2,d0 / bcs a quarter
    "6712"                        # beq an eighth
    "4ef90000e80a"                # jmp a sixteenth
    "0c400003" "6406"             # second: cmpi.w #3,d0 / bcc an eighth
    "4ef90000e7e6"                # a quarter
    "4ef90000e7f8")               # an eighth


def blocked_damage(program, extra):
    """Changes both in place; returns how many words changed (0 if already done)."""
    img = Image(program, extra)
    site, before = GUARD_SITE
    code = bytes.fromhex(GUARD_CODE)
    after = bytes.fromhex("4eb9") + GUARD_ROUTINE.to_bytes(4, "big") + bytes.fromhex("4e75" + "4e71" * 6)   # jsr / rts
    current = img.read(site, len(after))
    if current == after and img.read(GUARD_ROUTINE, len(code)) == code:
        return 0
    if current.hex() != before or any(img.read(GUARD_ROUTINE, len(code))):
        raise SystemExit(f"ERROR: unexpected code at ${site:06X} (blocked damage): {current.hex()}")
    img.put(GUARD_ROUTINE, code)
    img.put(site, after)
    program[:], extra[:] = img.p, img.x
    return 1


# 13) Training. HSFA lost the PS2 menu and part of what it controlled; the port's own (hypersfa/training.h) needs a few
# things from the program, each with its switch in free RAM (0 = everything as before):
# $FF7E30: the dummy (player 2) guards at any height, like AUTO mode's automatic guard but without its shorter
# super gauge. Asked at the two places that check $119: normal hits ($00D952) and specials ($00C686).
# (the dummy's defensive roll is also repaired, $0999F8)
# $FF7E31: the program stops refilling life every frame ($0998B2); the port refills it when the combo ends.
DUMMY_GUARD_ROUTINE, LIFE_ROUTINE = 0x7F3C00, 0x7F3C20
TRAINING_PATCHES = [   # (address, before, after)
    (DUMMY_GUARD_ROUTINE, "00" * 28, "4a290119660e4a3900ff7e30670a4a290058670470014e7570004e75"),
    (LIFE_ROUTINE, "00" * 22, "4a3900ff7e31660c3d7c009000524ef9000998b84e75"),
    (0x00D952, "4a29011966f6", "4ef9007f3c00"),
    (0x00C686, "4a290119660000e6600000de4e75", "4eb9007f3c00660000e4600000dc"),
    (0x0998B2, "3d7c00900052", "4ef9007f3c20"),
    # DEFENSIVE ROLL: bit 2 of $FF432D asked for the roll, but HSFA lost the answer for versions other than
    # ALPHA3 and did not tell whose fall it was. Now it answers yes only for the dummy.
    (0x0999F8, "082e000400d2", "4a2e00584e75")]


def training(program, extra):
    """Changes both in place; returns how many patches it applied (0 if already done)."""
    img = Image(program, extra)
    read = lambda a, h: img.read(a, len(h) // 2).hex()
    if all(read(a, after) == after for a, _, after in TRAINING_PATCHES):
        return 0
    for a, before, after in TRAINING_PATCHES:
        if read(a, before) != before and read(a, after) != after:
            raise SystemExit(f"ERROR: unexpected code at ${a:06X} (training): {read(a, before)}")
    for a, _, after in TRAINING_PATCHES:
        img.put(a, bytes.fromhex(after))
    program[:], extra[:] = img.p, img.x
    return len(TRAINING_PATCHES)


# 14) Tables per version. A fighter has a character ($117, below $30) and a version ($103, up to $7F: $30-$3F Alpha 1,
# $40-$5F Alpha 2, $60-$7F Alpha 2 Gold). HSFA moved these tables to make room for the MAX characters, but copied only 48
# slots: older versions read whatever came next. The worst one ($793480) tells which player's graphics a fighter uses: an
# Alpha 2 Gold rival was drawn in pieces, with player 1's graphics (seen on Dec 24, Ryu vs Birdie $68).
#   - the original 128-slot tables are still in the program: they are copied, adding the MAX characters
#   - the CPU's own tables only had 40 slots in the PS2 game too: each version uses its character's value
VERSIONS, VERSION_AREA, VERSION_AREA_END = 128, 0x7F4000, 0x7F4700
VERSION_TABLES = [   # (HSFA's table, original table or None, instructions "lea table.l,A0" that read it)
    (0x793480, 0x0C02E0, [0x0089E0, 0x008A1E, 0x008D86, 0x0185CA, 0x079118, 0x079138, 0x079160, 0x079188, 0x0791B0]),
    (0x7934B0, 0x0C6C70, [0x018640, 0x018660, 0x018680, 0x0186A0]),
    (0x7C3E68, None, [0x071798]), (0x7C3E98, None, [0x0718A6]), (0x7C3EF8, None, [0x07217E])]
HIDDEN_VERSIONS = 0x793C60                        # choosing with START held: 4 per character (Alpha 1, 2, 2 Gold, 3)
NO_DATA = {(0x0A, 1): (0x58, 0x4A), (0x0B, 1): (0x59, 0x4B)}   # M. Bison and Sagat: listed, but the PS2 game has no
                                                               # animations for them; their normal Alpha 2 version is used
RANDOM_ACTION = 0x015A20                          # reader of the last table of TABLES indexed by version ($1776C0)


def version_tables(program, extra):
    """Changes both in place; returns how many tables it extended (0 if already done)."""
    img = Image(program, extra)
    byte = lambda a: img.read(a ^ 1, 1)[0]
    target_of = lambda reader: int.from_bytes(img.read(reader + 2, 4), "big") & 0xFFFFFF
    if target_of(VERSION_TABLES[0][2][0]) == VERSION_AREA:
        return 0
    if any(img.read(VERSION_AREA, VERSION_AREA_END - VERSION_AREA)):
        raise SystemExit(f"ERROR: area ${VERSION_AREA:06X} is not free")
    at, moves = VERSION_AREA, []
    for table, original, readers in VERSION_TABLES:
        short = [byte(table + i) for i in range(NEW_SLOTS)]
        if original:
            values = [byte(original + i) for i in range(VERSIONS)]
            if values[:0x26] != short[:0x26]:
                raise SystemExit(f"ERROR: ${original:06X} is not the original of ${table:06X}")
            values[0x26:NEW_SLOTS] = short[0x26:]
        else:
            values = short + [short[byte(VERSION_BASE + i)] for i in range(NEW_SLOTS, VERSIONS)]
        for reader in readers:
            if img.w(reader) != 0x41F9 or target_of(reader) != table:
                raise SystemExit(f"ERROR: ${reader:06X} does not read ${table:06X}")
        moves.append((at, bytes(values[i ^ 1] for i in range(VERSIONS)), readers))
        at += VERSIONS
    # random action of the CPU: every slot points to the same block, which follows the table
    table = target_of(RANDOM_ACTION)
    if img.w(RANDOM_ACTION) != 0x43F9 or img.w(table) != 2 * NEW_SLOTS:
        raise SystemExit("ERROR: unexpected code in the CPU's random action")
    start = table + 2 * NEW_SLOTS
    content = img.read(start, 32 + 8 * (max(img.read(start, 32)) + 1))
    moves.append((at, (2 * VERSIONS).to_bytes(2, "big") * VERSIONS + content, [RANDOM_ACTION]))
    if at + len(moves[-1][1]) > VERSION_AREA_END:
        raise SystemExit("ERROR: the version tables do not fit in their area")
    for where, data, readers in moves:
        img.put(where, data)
        for reader in readers:
            img.put(reader + 2, (0x1000000 | where).to_bytes(4, "big") if readers is not moves[-1][2] else where.to_bytes(4, "big"))
    for (character, column), (missing, instead) in NO_DATA.items():
        a = HIDDEN_VERSIONS + 4 * character + column
        if byte(a) != missing:
            raise SystemExit(f"ERROR: unexpected version at ${a:06X}")
        img.put(a ^ 1, bytes([instead]))
    program[:], extra[:] = img.p, img.x
    return len(moves)


# 15) Endings of the Alpha 1 and 2 versions. The first scene shows the fighter as they won, in their version; then the ending
# creates its own actor, always with Alpha 3 drawings, while the player's slot still holds the older version's graphics
# (Sagat $6B and Birdie $68 fell to pieces until the next scene). When the character's own actor is created, the slot goes
# to Alpha 3. Some actors start by copying the player's winning pose, which does need the older graphics, and only later take
# an Alpha 3 animation (Birdie walking away): for those the slot changes in $B52E4, the routine that sets the endings'
# animations. The first routine replaces fix 2's Zangief routine, which it includes, now limited to the MAX characters ($26-$2F).
# Characters are compared by family, with the game's own table (Gen's two styles, $11 and $13, share graphics).
ENDING_ROUTINE = 0x7F4700
ENDING_CODE = (
    "0c2d000a0005" "6642"                                     # cmpi.b #$a,$5(a5) / bne on         (ending)
    "2f01" "7200" "1200" "61000076" "221f"                    # d1 = actor's character / bsr switch / restore d1
    "0c000010" "6630"                                         # cmpi.b #$10,d0 / bne on            (Zangief)
    "0c2d00260503" "6510" "0c2d00300503" "6408" "1b400503" "1b400517"      # player 1 is a MAX character
    "0c2d00260903" "6510" "0c2d00300903" "6408" "1b400903" "1b400917"      # player 2 is a MAX character
    "4ef900079106")                                           # on: jmp $79106
ENDING_ANIMATION, ENDING_ANIMATION_CODE = 0x0B5308, "7200" "122e007e"      # moveq #0,d1 / move.b $7e(a6),d1  (character)
ENDING_SWITCH = 0x7F4780
ENDING_SWITCH_CODE = (
    "7200" "122e007e"                                         # what the call in $B52E4 replaced
    "0c2d000a0005" "6654"                                     # switch: cmpi.b #$a,$5(a5) / bne out
    "48e7a080" "41f9017f4000"                                 # movem.l d0/d2/a0,-(a7) / lea families,a0
    "3001" "0a400001" "14300000"                              # d2 = the actor's family
    "0c2d00300503" "6516" "7000" "102d0517" "0a400001" "b4300000" "6606" "1b6d05170503"      # player 1, older version of
    "0c2d00300903" "6516" "7000" "102d0917" "0a400001" "b4300000" "6606" "1b6d09170903"      # that family: $503 = $517
    "4cdf0105" "4e75")                                        # movem.l (a7)+,d0/d2/a0 / out: rts


def endings(program, extra):
    """Changes both in place; returns how many places it changed (0 if already done)."""
    img = Image(program, extra)
    code, switch = bytes.fromhex(ENDING_CODE), bytes.fromhex(ENDING_SWITCH_CODE)
    call = b"\x4e\xb9" + ENDING_SWITCH.to_bytes(4, "big")
    current = {int.from_bytes(img.read(a + 2, 4), "big") for a in ZANGIEF_SITES}
    if current == {ENDING_ROUTINE} and img.read(ENDING_ROUTINE, len(code) - 4) == code[:-4] and img.read(ENDING_ANIMATION, 6) == call:
        return 0
    if current != {ZANGIEF_ROUTINE} or any(img.read(ENDING_ROUTINE, 0x100)) \
            or img.read(ENDING_ANIMATION, 6) != bytes.fromhex(ENDING_ANIMATION_CODE):
        raise SystemExit("ERROR: unexpected code in the ending's actors")
    img.put(ENDING_ROUTINE, code)
    img.put(ENDING_SWITCH, switch)
    img.put(ENDING_ANIMATION, call)
    for a in ZANGIEF_SITES:
        img.put(a + 2, ENDING_ROUTINE.to_bytes(4, "big"))
    program[:], extra[:] = img.p, img.x
    return len(ZANGIEF_SITES) + 1


# 16) Colors of the scenes where someone cuts in before Bison (Balrog; Juni and Juli). Two mistakes until the round began:
# the MAX characters are not in the table of palettes per version ($14A54B0), so they wore Ryu's; and only the newcomer's
# family was written ($103), not the version ($117) this loader looks at, so they wore the colors of the rival before.
PALETTES = 0x7FBF00
PALETTES_CODE = (
    "0c41004c" "6520" "0c410060" "641a"                       # cmpi.w #$26*2,d1 / bcs old / cmpi.w #$30*2,d1 / bcc old
    "d241" "41f9001561a0" "20701000"                          # the MAX characters': the table per character, of pointers
    "c188" "4840" "c188" "4eb80400" "d0c0" "4e75"             # (as in $FC40)
    "41f9014a54b0" "d0701000" "d0c0" "4e75")                  # old: what was there
CUT_IN = {0x7FBF40: ("1b7c001e0d03" "1b7c001e0d17" "1b7c001f1103" "1b7c001f1117" "4e75", (0x0BB4C8, 0x0BB81E),
                     "1b7c001e0d03" "1b7c001f1103"),          # Juni and Juli
          0x7FBF60: ("137c00150103" "137c00150117" "42290133" "4e75", (0x0BB5AA,), "137c00150103" "42290133"),        # Balrog
          PALETTES: (PALETTES_CODE, (0x002A82, 0x002C94), "41f9014a54b0" "d0701000" "d0c0")}


def cut_ins(program, extra):
    """Changes both in place; returns how many places it changed (0 if already done)."""
    img, count = Image(program, extra), 0
    if img.read(0x002C94, 2) == b"\x4e\xb9":
        return 0
    for target, (code, sites, before) in CUT_IN.items():
        if any(img.read(target, len(code) // 2)):
            raise SystemExit(f"ERROR: ${target:06X} is not free")
        img.put(target, bytes.fromhex(code))
        for a in sites:
            if img.read(a, len(before) // 2).hex() != before:
                raise SystemExit(f"ERROR: unexpected code at ${a:06X}")
            img.put(a, bytes.fromhex("4eb9") + target.to_bytes(4, "big") + bytes.fromhex("4e71" * (len(before) // 4 - 3)))
            count += 1
    program[:], extra[:] = img.p, img.x
    return count


# 16) The closing picture of the arcade's endings. The port writes a message below it when the credits have left that band
# (hypersfa/closing_message.h); there it would be seen for less than two seconds, and in T.Hawk's for a third of one. The last
# wait of those scripts gets longer, so that in all of them it is seen for 190 frames, as in the MAX characters'.
# Per character: the wait it had and how many frames more. The Alpha 1 and 2 versions use the same scripts.
CLOSING_WAITS = {
    0x00: (0x12C, 94), 0x01: (0x12C, 95), 0x02: (0xC0, 132), 0x03: (0x12C, 90), 0x04: (0x12C, 94), 0x05: (0x12C, 94),
    0x06: (0xB4, 76), 0x07: (0xC0, 76), 0x08: (0xC0, 75), 0x09: (0x12C, 95), 0x0A: (0x12C, 93), 0x0B: (0xC0, 75), 0x0C:
    (0xC0, 75), 0x0D: (0xB4, 80), 0x0E: (0xB4, 71), 0x0F: (0xB4, 78), 0x10: (0x12C, 79), 0x11: (0xB4, 135), 0x16: (0xC0,
    77), 0x18: (0xC0, 72), 0x19: (0xD0, 75), 0x1A: (0xB4, 79), 0x1B: (0xC0, 75), 0x1C: (0x12C, 92), 0x1D: (0xC0, 76),
    0x20: (0x180, 43), 0x22: (0x180, 44), 0x23: (0x180, 169)}


def closing_waits(program, extra):
    img, count = Image(program, extra), 0
    for slot, (wait, more) in CLOSING_WAITS.items():
        at = img.read(max_endings.SCRIPTS + 4 * slot, 4)
        at = int.from_bytes(at[2:] + at[:2], "big")
        at -= 0x4000 if at < max_endings.MIRROR else max_endings.MIRROR
        last = {}                                 # waits after the last picture: {how long: where}
        for _ in range(400):
            command = img.w(at + 2)
            if command in (0x0904, 0x0401, 0x0505):
                last = {}
            else:
                last.setdefault(img.w(at), at)
            if not command:
                break
            at += 4 + 2 * (command & 15)
        longest = max(last)
        if longest == wait + more:                # already done
            continue
        if longest != wait:
            raise SystemExit(f"ERROR: the script of ending ${slot:02X} is not the one expected")
        img.put(last[longest], (wait + more).to_bytes(2, "big"))
        count += 1
    program[:], extra[:] = img.p, img.x
    return count


def apply(program, extra):
    """Returns (program, extension, number of tables changed)."""
    img = Image(program, extra)
    first = TABLES[0]
    if int.from_bytes(img.read(first[2][0] + 2, 4), "big") == AREA:
        return bytes(program), bytes(extra), 0
    if any(img.read(AREA, AREA_END - AREA)):
        raise SystemExit(f"ERROR: area ${AREA:06X}-${AREA_END - 1:06X} is not free")
    pos = AREA
    for table, kind, readers, _use in TABLES:
        data = build(img, table, kind)
        if pos + len(data) > AREA_END:
            raise SystemExit("ERROR: the tables do not fit in the reserved area")
        for a in readers:
            op = img.w(a)
            if op & 0xF1FF != 0x41F9 or int.from_bytes(img.read(a + 2, 4), "big") != table:
                raise SystemExit(f"ERROR: ${a:06X} does not read ${table:06X}; the program changed")
        img.put(pos, data)
        for a in readers:
            img.put(a + 2, pos.to_bytes(4, "big"))
        pos = (pos + len(data) + 15) & ~15
    for a, before, after in MASKS:
        if img.read(a, 4).hex() != before:
            raise SystemExit(f"ERROR: unexpected mask at ${a:06X}")
        img.put(a, bytes.fromhex(after))
    site, before = ICON_SITE
    if pos > ICON_ROUTINE or img.read(site, len(before) // 2).hex() != before:
        raise SystemExit(f"ERROR: unexpected code at ${site:06X}")
    img.put(ICON_ROUTINE, bytes.fromhex(ICON_CODE))
    img.put(site, bytes.fromhex("4eb9") + ICON_ROUTINE.to_bytes(4, "big") + bytes.fromhex("4e71" * 4))
    img.put(ZANGIEF_ROUTINE, bytes.fromhex(ZANGIEF_CODE))
    for a in ZANGIEF_SITES:
        if img.read(a, 6).hex() != "4eb900079106":
            raise SystemExit(f"ERROR: unexpected code at ${a:06X}")
        img.put(a + 2, ZANGIEF_ROUTINE.to_bytes(4, "big"))
    # Borrowed ending: animations of the companions (Honda...). Maki had those of another ending; Yun and Ingrid, none (left over
    # from the last fight). Eagle already uses Zangief's: now the other three do too.
    zangief = img.read(ENDING_COMPANIONS + 4 * 0x10, 4)
    if img.read(ENDING_COMPANIONS + 4 * 0x26, 4) != zangief:
        raise SystemExit("ERROR: the ending's companion table changed")
    for i in (0x27, 0x2D, 0x2E):
        img.put(ENDING_COMPANIONS + 4 * i, zangief)
    for target, code, site, before in RESULT_ROUTINES:
        if img.read(site, len(before) // 2).hex() != before:
            raise SystemExit(f"ERROR: unexpected code at ${site:06X}")
        img.put(target, bytes.fromhex(code))
        img.put(site, bytes.fromhex("4eb9") + target.to_bytes(4, "big") + bytes.fromhex("4e71" * (len(before) // 4 - 3)))
    prologues(img)
    return bytes(img.p), bytes(img.x), len(TABLES)


def apply_all(program, extra, graphics, disc=None, tables=None):
    """Every fix, on bytearrays and in place. tables: {file name: bytes} of the tables folder. Returns {name: amount changed}; zeros mean it was already done."""
    done = {}
    new_program, new_extra, done["tables with 48 characters"] = apply(program, extra)
    program[:], extra[:] = new_program, new_extra
    done["lost round"] = lost_round(program)
    done["random slots"] = random_slots(program, extra)
    done["roulette and second player"] = second_player(program, extra)
    done["KO band"] = ko_band(program, extra)
    done["blocked damage"] = blocked_damage(program, extra)
    done["training"] = training(program, extra)
    done["voices and cries"] = sounds(program, extra)
    done["name ribbons"] = ribbons(program, extra)
    done["WINNER text"] = winner_text(program, extra)
    done["tables per version"] = version_tables(program, extra)
    done["endings of older versions"] = endings(program, extra)
    done["scenes before Bison"] = cut_ins(program, extra)
    if disc is not None:
        img = Image(program, extra)
        done["MAX characters' own endings"] = max_endings.apply(img, disc, graphics, tables)
        program[:], extra[:] = img.p, img.x
    done["closing pictures"] = closing_waits(program, extra)
    done["Eagle's eyes"] = int(eagle_eyes(graphics, extra))
    return done


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    folder = Path(sys.argv[1])
    paths = [folder / name for name in ("program.bin", "program_extra.bin", "graphics.bin")]
    data = [bytearray(path.read_bytes()) for path in paths]
    tables = {path.name: path.read_bytes() for path in (folder / "tables").iterdir()}
    before = dict(tables)
    done = {name: n for name, n in apply_all(*data, *(sys.argv[2:] or [None]), tables).items() if n}
    if not done:
        print("Already applied.")
        return
    for path, content in zip(paths, data):
        path.write_bytes(content)
    for name, content in tables.items():
        if content != before.get(name):
            (folder / "tables" / name).write_bytes(content)
    manifest = folder / "manifest.json"
    if manifest.is_file():
        report = json.loads(manifest.read_text(encoding="utf-8"))
        for name, content in zip(("program_sha256", "program_extra_sha256", "graphics_sha256"), data):
            report[name] = hashlib.sha256(content).hexdigest()
        manifest.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("Fixed: " + ", ".join(f"{name} ({n})" for name, n in done.items()))


if __name__ == "__main__":
    main()
