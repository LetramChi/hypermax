"""Link the existing MAX AI data into HYPER's shared Versus CPU interpreter."""
from pathlib import Path
import struct


SCRIPT_ORIGIN = 0xD68000
TABLES = (0x6AD814, 0x6ADA14, 0x6ADC14, 0x6ADE14)
ID_OFFSET = 0x103
CONDITION = 0x50


def install_tables(blob, origin, prep, symbols, slots, pose):
    raw = (Path(prep) / "blocs/ext_d68000.bin").read_bytes()
    if len(blob) & 1:
        blob.append(0)
    bank = origin + len(blob)
    if (bank & 0xFFFFFF) + len(raw) > 0x800000:
        raise ValueError("HYPER MAX AI bank does not fit its data window")

    rows = []
    for slot in slots:
        for index, table in enumerate(TABLES):
            offset = symbols[f"IA_T{index}_{slot:02X}"] - SCRIPT_ORIGIN
            if offset < 0 or offset >= len(raw) or offset & 1:
                raise ValueError("HYPER MAX AI script is outside the assembled bank")
            rows.append((table, slot, bank + offset))

    blob.extend(raw)
    for table, slot, pointer in rows:
        pose(table, slot, struct.pack("<I", pointer), 4)
    return bank, len(raw), len(rows)


def _table_target(image, table, index):
    return table + struct.unpack_from(">h", image, table + 2 * index)[0]


def _absolute(opcode, address):
    return [opcode, address >> 16, address & 0xFFFF]


def _branch(code, index, dest, opcode):
    displacement = 2 * (dest - index - 1)
    if not -128 <= displacement <= 126 or not displacement:
        raise ValueError("HYPER MAX AI short branch is outside its range")
    code[index] = opcode | (displacement & 0xFF)


def _match_actor(code, slots):
    branches = []
    for slot in slots:
        code.extend((0x0C2E, slot, ID_OFFSET))  # cmpi.b #slot,$103(a6)
        branches.append(len(code))
        code.append(0)
    return branches


def install_condition(image, reserve, site, slots):
    gate = site(image, 0x07CE38, "30183d40020a323b00064efb1002", "MAX CPU condition dispatch")
    table = gate + 14
    same = _table_target(image, table, 0)
    compare_rng = _table_target(image, table, 2)
    trampoline = _table_target(image, table, 40)
    if image[same:same + 16] != bytes.fromhex("3d58020c322e021cb26e020c65026606"):
        raise ValueError("Unexpected HYPER CPU condition 0")
    if image[compare_rng:compare_rng + 2] != b"\x4e\xb9":
        raise ValueError("Unexpected HYPER CPU RNG entry")
    if image[trampoline:trampoline + 2] != b"\x4e\xf9":
        raise ValueError("Missing HYPER CPU condition 40 trampoline")

    def relative_subroutine(address):
        opcode, relative = struct.unpack_from(">Hh", image, address)
        if opcode != 0x6100:
            raise ValueError("Unexpected HYPER CPU interpreter callback")
        return address + 2 + relative

    resume = relative_subroutine(same + 16)
    skip = relative_subroutine(same + 22)
    rng = struct.unpack_from(">I", image, compare_rng + 2)[0]
    original_trampoline = struct.unpack_from(">I", image, trampoline + 2)[0]
    code = []
    matches = _match_actor(code, slots)
    code.extend(_absolute(0x4EF9, original_trampoline))
    for match in matches:
        _branch(code, match, len(code), 0x6700)
    code.extend((0x3218, 0x3F01))  # move.w (a0)+,d1 / move.w d1,-(sp)
    code.extend(_absolute(0x4EB9, rng))
    code.extend((0x321F, 0x0240, 0x001F, 0xB240, 0x6506))
    code.extend(_absolute(0x4EF9, resume) + _absolute(0x4EF9, skip))
    new_condition = reserve.prend(code, "MAX CPU condition 40")
    struct.pack_into(">HI", image, trampoline, 0x4EF9, new_condition)

    scan = site(image, 0x08BE04, "323b000a4ebb10066000", "MAX CPU skipped condition") - 2
    if image[scan:scan + 2] != b"\x30\x18":
        raise ValueError("Unexpected HYPER CPU skip operand fetch")
    scan_table = scan + 14
    code = [0x3018, 0x0C40, CONDITION, 0]  # move.w (a0)+,d0 / cmpi.w #$50,d0
    matches = _match_actor(code, slots)
    _branch(code, 3, len(code), 0x6600)
    # Replay displaced PC-relative lookup, preserving A1 and the original JSR.
    code.append(0x2F09)
    code.extend(_absolute(0x43F9, scan_table))
    code.extend((0x3231, 0x0000, 0x225F))
    code.extend(_absolute(0x4EF9, scan + 6))
    for match in matches:
        _branch(code, match, len(code), 0x6700)
    code.append(0x5448)  # addq.w #2,a0
    code.extend(_absolute(0x4EF9, scan + 10))
    new_scan = reserve.prend(code, "MAX CPU skip condition 40")
    struct.pack_into(">HI", image, scan, 0x4EF9, new_scan)
    return new_condition, new_scan
