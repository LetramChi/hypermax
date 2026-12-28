# Calculations in the Hyper MAX program that use the 4:3 edge and that the Anthology's table does not cover: fighters touching
# the wall or showing up from one side, attacks coming from off screen, and objects deleted when they leave it. In 16:9
# they acted 64 pixels before the visible edge. generate_hypermax_native.py adds them to wide_hyper_max_sites.h.
#   origin   sub.w $12(a3),dN            x - camera, counted from the new left edge
#   right    same, to compare with the right edge ($180)
#   edge     move.w $12(a3),dN           the new left edge
#   out      add.w $12(a3),dN            relative position: if it falls on the edge or beyond, it moves outwards
#   place    add.w dN,$12(a6)            same, directly on the object's position
#   cmp/add  cmpi.w / addi.w #width,dN   the width, plus 128
#   left, screen, sub, lower             limits of a single edge, 64 further out
EDGE_SITES = [
    # deleted when leaving the screen
    (0x09C17A, "origin"), (0x09C182, "add"), (0x09D71E, "origin"), (0x09D726, "cmp"), (0x0B267C, "stage"), (0x0B2684, "cmp"),
    (0x0BDBB0, "origin"), (0x0BDBB8, "cmp"), (0x0AB344, "origin"), (0x0AB34C, "cmp"), (0x0AB38A, "origin"), (0x0AB392, "cmp"),
    (0x0B0A7E, "origin"), (0x0B0A86, "cmp"), (0x0ACB20, "origin"), (0x0ACB28, "cmp"),
    # letters of the staff roll and other texts, not drawn beyond the right edge
    (0x0BF4AA, "cmp"),
    # long effects drawn by columns, such as the trail of Bison's Final Psycho Crusher: first and last column on screen
    (0x095CEA, "left"), (0x095D38, "screen"), (0x095D4C, "sub"), (0x095D94, "lower"),
    # sprites that belong to a background layer (house, posts, trees...): they move with it, which in 16:9 is adjusted
    (0x0965C2, "layer"), (0x0965E2, "screen actor"),
    # Dhalsim's stage: a palette shared by the stone on the left and the plants on the right, changed as the camera passes
    (0x09E702, "camera"),
    # reaching the wall, or starting from it
    (0x051986, "right"), (0x05199A, "origin"), (0x0519FA, "out"),
    (0x037046, "edge"), (0x037064, "add"), (0x037440, "edge"), (0x03744E, "add"), (0x0BD1C0, "edge"), (0x0BD1DE, "add"),
    (0x05494A, "edge"), (0x054954, "add"), (0x054D20, "edge"), (0x054D2A, "add"),
    (0x05A72E, "origin"), (0x05A736, "cmp"), (0x05A77E, "origin"), (0x05A786, "cmp"), (0x05A818, "origin"), (0x05A820, "cmp"),
    (0x04A43E, "origin"), (0x04A446, "cmp"),
    # entering or leaving the screen
    (0x019EDC, "out"), (0x020238, "out"), (0x0203FA, "out"), (0x058CC2, "out"), (0x05A4A6, "out"), (0x05A6D6, "out"),
    (0x02FF12, "out"), (0x03A9C6, "out"), (0x03AA78, "out"), (0x03AAB8, "out"), (0x03AB24, "out"), (0x054904, "out"),
    (0x0549D0, "out"), (0x054DFE, "out"), (0x088154, "out"), (0x0AA4D6, "out"), (0x08BE84, "out"), (0x0ACA1C, "out"),
    (0x08FE3E, "out"), (0x056EC6, "place"), (0x088D5A, "place"), (0x088E80, "place"), (0x088FDC, "place"), (0x089070, "place"),
    (0x089128, "place"), (0x0892C8, "place"), (0x0AA748, "place"), (0x0AA864, "place"), (0x0AA8F8, "place"),
    (0x0AA9D0, "place"), (0x0AAB1E, "place")]

FORMS = {   # kind: (opcode without the register, mask, second word or None)
    "origin": (0x906B, 0xF1FF, 0x12), "right": (0x906B, 0xF1FF, 0x12), "stage": (0x906D, 0xF1FF, 0x292),
    "edge": (0x302B, 0xF1FF, 0x12), "out": (0xD06B, 0xF1FF, 0x12), "place": (0xD16E, 0xF1FF, 0x12),
    "cmp": (0x0C40, 0xFFF8, None), "add": (0x0640, 0xFFF8, None),
    "left": (0x0440, 0xFFF8, 0x31), "screen": (0x0C40, 0xFFF8, 0x1BF), "sub": (0x0440, 0xFFF8, 0x1D0), "lower": (0x0C40, 0xFFF8, 0x30),
    "layer": (0x9068, 0xF1FF, 0x12), "screen actor": (0x302E, 0xF1FF, 0x12), "camera": (0x0C6D, 0xFFFF, 0x1C0)}
OPS = {"origin": "SubtractOrigin", "right": "SubtractRight", "stage": "SubtractStageOrigin", "edge": "LeftEdge", "out": "AddOutward",
       "place": "PlaceOutward", "cmp": "Compare", "add": "Add", "left": "Subtract", "screen": "CompareScreen", "sub": "Subtract", "lower": "Compare",
       "layer": "SubtractLayer", "screen actor": "ScreenActor", "camera": "CompareCamera"}
IMMEDIATE = {"cmp": 128, "add": 128, "left": -64, "screen": 64, "sub": 64, "lower": -64, "camera": 16}     # what the limit changes by


def rows(image, fail):
    """Rows for hyperMaxSites. Checks that every instruction is the expected one."""
    out = []
    for at, kind in EDGE_SITES:
        word, value = int.from_bytes(image[at:at + 2], "big"), int.from_bytes(image[at + 2:at + 4], "big")
        form, mask, second = FORMS[kind]
        if word & mask != form or (second is not None and value != second):
            fail(f"unexpected instruction at ${at:06X} ({kind}): {word:04X} {value:04X}")
        register = 0 if kind == "camera" else word & 7 if kind in IMMEDIATE else word >> 9 & 7
        operand = value + IMMEDIATE.get(kind, 0) & 0xFFFF
        cycles = 8 if kind in IMMEDIATE else 12
        out.append((at, f"    {{0x{at:06X},0x{word:04X}{value:04X},Op::{OPS[kind]},{register},{operand},{cycles}}},"))
    return out


def extend(folder, image, fail):
    """Adds the sites to wide_hyper_max_sites.h and their hooks to hooks.txt."""
    header = folder / "wide_hyper_max_sites.h"
    text = header.read_text(encoding="utf-8")
    new = [(at, row) for at, row in rows(image, fail) if f"0x{at:06X}," not in text]
    if new:
        end = text.index("};")
        text = text[:end] + "\n".join(row for _, row in new) + "\n" + text[end:]
        header.write_text(text, encoding="utf-8")
    hooks = folder / "hooks.txt"
    have = {int(x, 16) for x in hooks.read_text(encoding="utf-8").split()}
    have |= {at + step for at, _ in EDGE_SITES for step in (0, 4)}
    have |= {at + 6 for at, kind in EDGE_SITES if kind == "camera"}
    hooks.write_text("".join(f"{v:06x}\n" for v in sorted(have)), encoding="utf-8")
    return len(EDGE_SITES)
