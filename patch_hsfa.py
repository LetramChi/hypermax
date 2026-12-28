#!/usr/bin/env python3
"""Adjusts HSFA's MAX graft so Eagle, Maki, Yun and Ingrid all have Arcade mode (step 2 of hypermax.ps1).

HSFA's grafted Arcade was written for a single MAX character (Eagle). With all four (MAX_PERSOS=26,27,2d,2e,
MAX_FULL_ROSTER, MAX_CPU) this script:
  - limits the Arcade writes of integre_max_ro9.py to the characters listed in X2_VALEURS,
  - completes in x2_tables.tsv the 15 tables that only had Eagle's values (MAX_VALUES),
  - lays out the Arcade areas in T4 again (AREAS, BIO_T4), so they do not run into the MAX data.

  python patch_hsfa.py <HSFA folder>            applies it (keeping a copy of the originals)
  python patch_hsfa.py <HSFA folder> --undo     puts the originals back

HSFA is by Rickow (MIT license, see licenses/HSFA/LICENSE).
"""
import re
import shutil
import sys
from pathlib import Path

GRAFT = "tools/greffe-arcade/construction/ro9a41/greffe"
# Arcade of the 4 MAX characters: more room per area; $7F2000-$7FBFFF stays free (used by program_fixes.py)
AREAS = {"7c0000": "7d0000",          # dialogues  $7D0000-$7E7FFF ($18000)
         "7e8000": "7e8000",          # prologue   $7E8000-$7EDFFF ($6000)
         "7d0000": "7ee000",          # stages     $7EE000-$7EFFFF ($2000)
         "7ec000": "7f0000"}          # WINNER     $7F0000-$7F1FFF ($2000)

# Values of Maki ($27), Yun ($2D) and Ingrid ($2E) in the Arcade tables that only had Eagle's ($26):
# 616850 number of the "WINNER:<name>" animation = 48 + order (Upper MAX, integre_max.py 2b12: 30/31/32/33)
# 60b2xx-60b9c0 ending: provisional, that of model $10 (Zangief), same as Eagle without MAX_FINS
# 61b510 condition mask ($13E = $A): 00, like Eagle
# 61b540 secret fight mask: 01 if 61b680 gives them a secret fight (Yun $1E), otherwise 00
# 61b650 / 61b580 / 61b600 dialogue stages: @dlg (they come from the converter's dialogues_upper_max.s)
MAX_VALUES = {
    "616850": ("31", "32", "33"),
    "60b220": ("=10", "=10", "=10"), "60b2d0": ("=10", "=10", "=10"), "60b5a0": ("=10", "=10", "=10"),
    "60b650": ("=10", "=10", "=10"), "60b700": ("=10", "=10", "=10"), "60b7b0": ("=10", "=10", "=10"),
    "60b860": ("=10", "=10", "=10"), "60b910": ("=10", "=10", "=10"), "60b9c0": ("=10", "=10", "=10"),
    "61b510": ("00", "00", "00"),
    "61b540": ("00", "01", "00"),
    "61b650": ("@dlg", "@dlg", "@dlg"), "61b580": ("@dlg", "@dlg", "@dlg"), "61b600": ("@dlg", "@dlg", "@dlg"),
}
DATA_END = "org + len(bytes(B).rstrip(b'\\0'))"

INTEGRE = [
    ("MAX_ARCADE = os.environ.get('MAX_ARCADE', '0') == '1'\n",
     "MAX_ARCADE = os.environ.get('MAX_ARCADE', '0') == '1'\n"
     "X2_IDS = {int(x, 16) for x in os.environ.get('X2_VALEURS', '').split(',') if x}   # HyperSFAMax: Arcade only for these\n"),
    ("    if MAX_ARCADE:                                    # (L3, pas 2) mêmes noms",
     "    if MAX_ARCADE and i in X2_IDS:                    # (L3, pas 2) mêmes noms"),
    ("    if MAX_ARCADE and 'MAXCARTE_%s' % p.upper() in P['SYM']:",
     "    if MAX_ARCADE and i in X2_IDS and 'MAXCARTE_%s' % p.upper() in P['SYM']:"),
    ("            if MAX_ARCADE: pose_copie(0x674C00, i,",
     "            if MAX_ARCADE and i in X2_IDS: pose_copie(0x674C00, i,"),
    ("    if MAX_ARCADE: pose_copie(0x72BDF0, i,",
     "    if MAX_ARCADE and i in X2_IDS: pose_copie(0x72BDF0, i,"),
    # HyperSFAMax: the messages say how far the MAX data reaches
    ("'T4 : place de la table $%x occupée' % a",
     "'T4 : place de la table $%x occupée (MAX data up to $%x)' % (a, " + DATA_END + ")"),
    ("'T4 : place de l\\'anim %d ($%x) occupée' % (n, a)",
     "'T4 : place de l\\'anim %d ($%x) occupée (MAX data up to $%x)' % (n, a, " + DATA_END + ")"),
    # Arcade selection: the full roster stub leaves $26+ as "?" in Arcade (HSFA had no MAX Arcade there)
    # and the grafted copy of Upper's selection (continue) keeps $26. Here all 4 MAX can be picked in both.
    ("        t = z.prend([0x4A2D, 0xC201, 0x6712,\n",
     "        t = z.prend([0x4A2D, 0xC201, 0x4E71 if MAX_ARCADE else 0x6712,   # HyperSFAMax: same rule in Arcade\n"),
    # The stub of the copy goes at the END of the code area (after the timer's): this way it does not
    # move the stubs the native player expects at fixed addresses ($3B71EE, $3B71FA).
    ("    if MAX_FULL_ROSTER: install_timeout(img, z)\n",
     "    if MAX_FULL_ROSTER: install_timeout(img, z)\n"
     "    if MAX_FULL_ROSTER and MAX_ARCADE:                    # HyperSFAMax: grafted copy (Upper's Arcade, continue)\n"
     "        g = SITES['seuil_g']; dg = img[g + 5]; assert dg not in (0, 0xFF), 'seuil greffe : BLT.S attendu en $%x' % (g + 4)\n"
     "        dg -= 0x100 if dg & 0x80 else 0\n"
     "        bg = g + 6 + dg\n"
     "        tg = z.prend([0x0C00, 0x002D, 0x670E, 0x0C00, 0x002E, 0x6708, 0x0C00, 0x002A, 0x6D02, 0x4E75, 0x588F,\n"
     "                      0x4EF9, bg >> 16, bg & 0xFFFF], 'four-fighter selection (Arcade copy)')\n"
     "        jsr(img, g, tg, 6)\n"
     "        journal('HyperSFAMax : Arcade, 4 MAX can be picked (copy $%x -> $%x)' % (g, tg))\n"),
    ("    J = json.load(open(os.path.join(d, 'greffe.json'), encoding='utf-8')).get('x2_zone', {})\n",
     "    J = json.load(open(os.path.join(d, 'greffe.json'), encoding='utf-8')).get('x2_zone', {})\n"
     "    journal('batch F: MAX data up to $%x' % (" + DATA_END + "))   # HyperSFAMax\n"),
]
# Column with Eagle's name on the MAP ("Japanese" green letters below): the MAXCARTE_<id> frame built by
# carte_noms_max.py copies from Upper's model the pointer to its position table (0x9696BE/DE/F6, PS2 address in
# Upper). In the graft that table ended in the same copied region as T_967f2a, so it is relocated by the same
# offset as the table (greffe.json: x2 "table" and regions). Without this the name is drawn at garbage positions.
# Maki ($27) takes a slot of Upper's own (entry 39, with Upper/Hyper data), not a copy of entry 0 like
# $26/$2D/$2E: pose_copie's "avant" check rejected it (T_674c00 [$27]). For $27 the previous value is
# accepted and noted in the log.
INTEGRE += [
    ("    assert avant in ok, 'copie de T_%x [$%x] : avant %s (attendu %s)' % (u, i, avant.hex(), ' / '.join(x.hex() for x in ok))\n",
     "    if i == 0x27 and avant not in ok:              # HyperSFAMax : slot of Upper's own ($27, Maki)\n"
     "        journal('HyperSFAMax: copy of T_%x [$27]: %s (Upper slot) replaced' % (u, avant.hex())); ok += (avant,)\n"
     "    assert avant in ok, 'copie de T_%x [$%x] : avant %s (attendu %s)' % (u, i, avant.hex(), ' / '.join(x.hex() for x in ok))\n"),
]
INTEGRE += [
    ("def habillage(p, i, pose):\n",
     "def reloge_carte(p):   # HyperSFAMax: positions of the MAXCARTE_<p> frame (Upper address -> copied region)\n"
     "    lab = 'MAXCARTE_%s' % p.upper(); o = S(lab) - P['ORG']; B = P['BLOB']\n"
     "    if P.get('reloge_' + lab): return\n"
     "    P['reloge_' + lab] = 1\n"
     "    if struct.unpack_from('>H', B, o)[0] != 0x000A:\n"
     "        journal('HyperSFAMax : %s without frame $0A at $%x, not relocated' % (lab, S(lab))); return\n"
     "    # tile codes: carte_noms_max.py computes them with Upper's layout ($1C00 + PB1); in Hyper the\n"
     "    # map column uses emplacement 1 (plan_commun_max.code : P2_BASE + g - G0 - $1000), tested Dec 17\n"
     "    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import plan_commun_max as PC\n"
     "    FORK = os.environ.get('MAX_CACHE', '')\n"
     "    cn = os.path.join(os.path.dirname(FORK.rstrip('/\\\\')), 'converti', 'carte_noms', 'carte_noms.json')\n"
     "    if FORK and os.path.isfile(cn) and os.path.isfile(os.path.join(FORK, 'max_gfx.bin')):\n"
     "        G0 = 0x4DAAB + os.path.getsize(os.path.join(FORK, 'max_gfx.bin')) // 128\n"
     "        e = [v for v in json.load(open(cn, encoding='utf-8')).values()\n"
     "             if int(v['id'], 16) == int(p, 16) and (v['nom'] == '?') == lab.endswith('_INCONNU')]\n"
     "        n = struct.unpack_from('>H', B, o + 4)[0] + 1\n"
     "        if len(e) == 1:\n"
     "            c = PC.code(int(e[0]['code_global'][1:], 16), G0); old = struct.unpack_from('>H', B, o + 12)[0]\n"
     "            struct.pack_into('>%dH' % n, B, o + 12, *([c & 0xFFFF] * n))\n"
     "            journal('HyperSFAMax : %s code $%x -> $%x (emplacement 1, G0 $%x)' % (lab, old, c, G0))\n"
     "    else:\n"
     "        journal('HyperSFAMax : %s codes not recomputed (no MAX_CACHE / carte_noms.json)' % lab)\n"
     "    sw = lambda v: ((v & 0xFFFF) << 16) | (v >> 16)\n"
     "    pos = sw(struct.unpack_from('>I', B, o + 8)[0])\n"
     "    J = json.load(open(os.path.join(os.path.dirname(os.environ['HSFA_GREFFE_PTRS']), 'greffe.json'), encoding='utf-8'))\n"
     "    R = [[int(x, 16) for x in r] for r in J['regions']]\n"
     "    t = [x for x in J['x2'] if int(x['upper'], 16) == 0x967F2A]\n"
     "    ra = [r for r in R if r[0] <= 0x967F2A < r[1]]; rb = [r for r in R if r[0] <= pos < r[1]]\n"
     "    if len(t) != 1 or pos >= 0x1000000 or not ra or ra != rb:\n"
     "        journal('HyperSFAMax : %s positions $%x left as they are' % (lab, pos)); return\n"
     "    nv = int(t[0]['table'], 16) + (pos - 0x967F2A)\n"
     "    struct.pack_into('>I', B, o + 8, sw(nv))\n"
     "    journal('HyperSFAMax : %s positions Upper $%x -> $%x (region of T_967f2a)' % (lab, pos, nv))\n"
     "\n"
     "def habillage(p, i, pose):\n"),
    ("        # +$292 / +$3D2, listes {attr, frame} ;",
     "        reloge_carte(p)                              # HyperSFAMax\n"
     "        # +$292 / +$3D2, listes {attr, frame} ;"),
]
CONVERTER_ID = "{0x2D: 0x28, 0x2E: 0x29}.get(p_, p_)"   # converter folder / label: Yun pl28, Ingrid pl29 (PSP ids)
GREFFE3 = [("BIO_T4 = 0x7F0000 ", "BIO_T4 = 0x7FC000 "),   # 4 bios of $1000: $7FC000-$7FFFFF
           ('PROLOGUE_MAX_%02x:[^\\n]*\\n\\s*dc\\.b\\s+([^\\n;]+)" % p_, t_)',
            'PROLOGUE_MAX_%02x:[^\\n]*\\n\\s*dc\\.b\\s+([^\\n;]+)" % ' + CONVERTER_ID + ", t_)"),
           # prologue: the page number takes 7 bits (127 at most = 11 pages for the MAX characters) and the four add up to 14.
           # One page of Eagle, Yun and Ingrid is left out here; program_fixes.py puts them back.
           ("        l_ = [int(x_.strip()[1:], 16) for x_ in m_.group(1).split(',')]\n",
            "        l_ = [int(x_.strip()[1:], 16) for x_ in m_.group(1).split(',')]\n"
            "        if len(X2_VALEURS) > 3 and p_ in (0x26, 0x2D, 0x2E) and len(l_) > 2:   # HyperSFAMax\n"
            "            del l_[{0x26: 1, 0x2D: 2, 0x2E: 2}[p_]]\n"),
           ("    d_ = os.path.join(cv_, 'pl%02x' % p_)\n", "    d_ = os.path.join(cv_, 'pl%02x' % " + CONVERTER_ID + ")\n"),
           ("os.path.join(cv_, 'pl%02x' % p_, 'citations_upper.bin')", "os.path.join(cv_, 'pl%02x' % " + CONVERTER_ID + ", 'citations_upper.bin')"),
           # PSP rival route with a MAX character (Yun against Eagle): the graft only takes originals -> replaced by
           # the first original in Ryu's route not already there (nor in fixed slots 5 and 9, nor Bison $0A)
           ("        rel_ = [int(x_, 16) for x_ in d_['releve_psp'] if int(x_, 16) != sec_][:10]\n",
            "        rel_ = [int(x_, 16) for x_ in d_['releve_psp'] if int(x_, 16) != sec_][:10]\n"
            "        for k_, x_ in enumerate(rel_):              # HyperSFAMax: MAX rival of the PSP -> original from Ryu's route\n"
            "            if x_ in (0x26, 0x27, 0x2D, 0x2E):\n"
            "                rel_[k_] = next(y_ for y_ in ry_[0] if y_ not in rel_ and y_ not in (r5_, r9_, 0x0A))\n"
            "                print('HyperSFAMax: route $%x: MAX rival $%x -> $%x' % (p_, x_, rel_[k_]))\n")]


def targets(root):
    graft = Path(root) / GRAFT
    return {"integre": graft / "max/integre_max_ro9.py", "greffe3": graft / "etape3/greffe3.py",
            "tsv": graft / "etape3/x2_tables.tsv"}


def backup(path):
    return path.with_name(path.name + ".orig_l3")


def edit(text, changes, name):
    for old, new in changes:
        if text.count(old) != 1:
            sys.exit("ERROR: %s does not have the expected text (another HSFA version): %s" % (name, old.strip()[:70]))
        text = text.replace(old, new)
    return text


def edit_tsv(text):
    lines = text.split("\n")
    done = set()
    for k, line in enumerate(lines):
        c = line.split("\t")
        if len(c) > 4 and c[0] == "F":
            m = re.match(r"zone:([0-9a-fA-F]{6}):", c[4])
            if m and m.group(1).lower() in AREAS:
                old = m.group(1).lower()
                c[4] = "zone:%s:%s" % (AREAS[old], c[4][len(m.group(0)):])
                lines[k] = "\t".join(c)
                done.add(old)
    missing = set(AREAS) - done
    if missing:
        sys.exit("ERROR: x2_tables.tsv lacks the expected areas of batch F: " + ", ".join(sorted(missing)))
    # values of Maki, Yun and Ingrid (empty cells only; whatever is already there is kept)
    header = lines[0].split("\t")
    try:
        upper, columns = header.index("upper"), [header.index(k) for k in ("v27", "v2D", "v2E")]
    except ValueError:
        sys.exit("ERROR: x2_tables.tsv lacks the columns upper / v27 / v2D / v2E (another HSFA version)")
    filled = set()
    for k, line in enumerate(lines[1:], 1):
        c = line.split("\t")
        if len(c) <= upper or c[upper].strip().lower() not in MAX_VALUES:
            continue
        c += [""] * (max(columns) + 1 - len(c))
        for column, value in zip(columns, MAX_VALUES[c[upper].strip().lower()]):
            if not c[column].strip():
                c[column] = value
        lines[k] = "\t".join(c)
        filled.add(c[upper].strip().lower())
    missing = set(MAX_VALUES) - filled
    if missing:
        sys.exit("ERROR: x2_tables.tsv lacks the expected tables: " + ", ".join(sorted(missing)))
    return "\n".join(lines)


def main():
    args = sys.argv[1:]
    if not args or args[0].startswith("--"):
        sys.exit(__doc__)
    files = targets(args[0])
    for path in files.values():
        if not path.exists():
            sys.exit("Not found: " + str(path))
    if "--undo" in args:
        for path in files.values():
            if backup(path).exists():
                shutil.copyfile(backup(path), path)
                backup(path).unlink()
                print("Restored:", path)
        return
    new = {}
    for key, path in files.items():
        # always from the original (the backup, if one was left by an earlier run)
        text = (backup(path) if backup(path).exists() else path).read_text(encoding="utf-8")
        if key == "tsv":
            new[path] = edit_tsv(text)
        else:
            new[path] = edit(text, INTEGRE if key == "integre" else GREFFE3, path.name)
    for path, text in new.items():
        if not backup(path).exists():
            shutil.copyfile(path, backup(path))
        path.write_text(text, encoding="utf-8")
        print("Adjusted:", path)


if __name__ == "__main__":
    main()
