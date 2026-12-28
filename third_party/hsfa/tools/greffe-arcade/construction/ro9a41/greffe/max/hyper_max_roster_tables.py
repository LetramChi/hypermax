"""Extend HYPER's 40-character Versus tables for two additional MAX IDs."""
from pathlib import Path
import json
import struct

YUN, INGRID = 0x2D, 0x2E
ROSTER_SIZE = 48
TAG = 0x01000000

# Source table, row size. The unmodified first 40 records are kept.
# Audited against docs/rapports/reviews/tables-max-ids.tsv and the HYPER map.
SIMPLE = {
    0x5B35D0: 1, 0x5B4190: 1, 0x5B5BB0: 1, 0x5B5DB0: 1,
    0x5B6FA0: 1, 0x5B7210: 4, 0x5BD170: 2, 0x5BE510: 4, 0x5BE5B0: 4,
    0x5C1550: 1, 0x5C1590: 1, 0x5C1750: 4, 0x5C17F0: 4, 0x5C1900: 4,
    0x5C19A0: 4, 0x5C2380: 1, 0x5C2510: 2,
    0x5C5380: 4, 0x5C5420: 4, 0x5C59A0: 1, 0x5C5BA0: 4,
    0x5C5DE0: 4, 0x5C5F90: 4, 0x5C6110: 4, 0x5C62F0: 1,
    0x5C6480: 1, 0x5C7110: 2, 0x5C7BD0: 2, 0x5C9510: 1,
    0x5C9A40: 2, 0x5C9A90: 2, 0x5D43F0: 4, 0x5F9E70: 128,
    0x63B084: 32, 0x63B0A4: 32, 0x63B5A4: 1, 0x63B5CC: 1,
    0x63B5F4: 1, 0x63B61C: 1, 0x63B644: 1, 0x63D7EC: 1,
    0x6A1F20: 8, 0x6A2070: 8, 0x6A21C0: 8, 0x6A2310: 8,
    0x6A5784: 2, 0x6A73D4: 4,
    0x6A8214: 8, 0x6A8354: 8, 0x6A8494: 8,
    0x6AA614: 64, 0x6AB014: 64, 0x6ABA14: 64,
    0x6AE014: 4, 0x6AE214: 4, 0x6AE414: 4,
    0x6AF5F0: 1, 0x6AF618: 1, 0x6AF640: 1, 0x6AF668: 1,
    0x6AF690: 1, 0x6AF6B8: 1,
}
MULTI = {0x5B9910: (2, 3), 0x5BFC80: (2, 2), 0x6A1D40: (2, 2),
         0x6A1DE0: (2, 2), 0x6A1E80: (2, 2)}
STRUCTURES = {0x62EBA0: 66, 0x697ED0: 28}

# Audited Upper MAX values for portable scalar entries. Fighter-specific
# animation, geometry and pointers are supplied by the normal MAX preparation.
SCALARS = {
    0x5B4190: (0x06, 0x06), 0x5B5BB0: (YUN, INGRID),
    0x5B5DB0: (YUN, INGRID), 0x5BD170: (0x0034, 0x0037),
    0x5BE510: (0x003AFFFE, 0x003AFFFD),
    0x5BE5B0: (0x003AFFFE, 0x003AFFFE),
    0x5C5BA0: (0x004C0021, 0), 0x5C5DE0: (0x00360000, 0x00360000),
    0x5C6110: (0x0044FFF0, 0x005A0000), 0x5C62F0: (0x3B, 0x3B),
    0x5C7110: (0x005E, 0x005E), 0x5C7BD0: (0x000B, 0),
    0x63B61C: (0xFD, 0xFF), 0x63B644: (3, 3),
    0x6AF640: (0, 1), 0x6AF668: (2, 2), 0x6AF6B8: (0x32, 0x32),
}


def swap_words(data):
    assert len(data) % 2 == 0
    result = bytearray(len(data))
    result[::2], result[1::2] = data[1::2], data[::2]
    return result


class RosterTables:
    def __init__(self, origin, blob):
        self.origin = origin
        self.blob = blob
        self.edits = {}
        self.redirects = {}

    def set(self, table, i, value, width):
        self.edits.setdefault((table, width), []).append((i, value))

    def install(self, image, translator, output, code_end, journal, portrait_cache=None):
        blocks = {
            int(p.stem.split('_')[1], 16): p.read_bytes()
            for p in Path(output).glob('ext_*.bin')
        }

        def read(address, size):
            if address < 0x400000 and address + size <= len(image):
                return bytes(image[address:address + size])
            if (self.origin & 0xFFFFFF) <= address < (self.origin & 0xFFFFFF) + len(self.blob):
                offset = address - (self.origin & 0xFFFFFF)
                assert offset + size <= len(self.blob)
                return bytes(self.blob[offset:offset + size])
            for start, block in blocks.items():
                if 0 <= address - start <= len(block) - size:
                    return block[address - start:address - start + size]
            raise ValueError('No translated data at %06x (%d bytes)' % (address, size))

        def native(address):
            return translator.addr_to_68k(address) & 0xFFFFFF

        def virtual_read(address, size):
            start = native(address)
            if size <= 2 or native(address + size - 2) == start + size - 2:
                return read(start, size)
            midpoint = (size // 2) & ~1
            return virtual_read(address, midpoint) + virtual_read(address + midpoint, size - midpoint)

        def data(address, size):
            return swap_words(virtual_read(address, size))

        def place(payload):
            self.blob.extend(bytes((-len(self.blob)) % 4))
            address = self.origin + len(self.blob)
            self.blob.extend(swap_words(payload))
            assert (self.origin & 0xFFFFFF) + len(self.blob) <= 0x800000
            return address

        def row(base, width):
            raw = data(base, 46 * width)
            extended = bytearray(raw[:45 * width] + raw[:width] * 2 + raw[39*width:40*width])
            # Several readers address a subfield (for example the long at +4
            # in the portrait record), with the same index stride.
            tags = [key for key in self.edits if key[1] == width and base <= key[0] < base + width]
            for key in tags:
                field = key[0] - base
                for i, b in self.edits.pop(key):
                    assert field + len(b) <= width
                    extended[i * width + field:i * width + field + len(b)] = b
            return extended

        for base, values in SCALARS.items():
            for i, value in zip((YUN, INGRID), values):
                self.set(base, i, value.to_bytes(SIMPLE[base], 'little'), SIMPLE[base])
        for base in (0x5C5380, 0x5C5420):
            for i in (YUN, INGRID):
                self.set(base, i, bytes((i, 0xff, 0xff, 0xff)), 4)

        for base, width in SIMPLE.items():
            extended = row(base, width)
            if base == 0x6A73D4:
                self.throw_tables(extended, virtual_read, place)
            self.redirects[native(base)] = place(extended)

        stride_patches = {}
        for base, (width, count) in MULTI.items():
            stride = 40 * width
            payload = b''.join(row(base + stride * i, width) for i in range(count))
            mapped = place(payload)
            for i in range(count):
                self.redirects[native(base + stride * i)] = mapped + ROSTER_SIZE * width * i
            stride_patches[native(base)] = (stride, count)

        for base, count in STRUCTURES.items():
            indices = struct.unpack('<%dH' % count, data(base, 2 * count))
            offsets = sorted(set(indices) - {0})
            rows = {a for a,b in zip(offsets, offsets[1:]) if b-a == 0x140}
            # The last ordinary portrait list is followed by shared, single records.
            payload = bytearray(data(base, (max(offsets) + 0x20 + 1) & ~1))
            if base == 0x697ED0 and portrait_cache:
                assert struct.unpack_from('<I', payload, 0x3C)[0] == 0x698F10
                icons = self.grid_icons(portrait_cache, data, place)
                struct.pack_into('<I', payload, 0x3C, icons)
            positions = {}
            for offset in sorted(rows):
                positions[offset] = len(payload)
                payload.extend(row(base + offset, 8))
            struct.pack_into('<%dH' % count, payload, 0, *(positions.get(i, i) for i in indices))
            self.redirects[native(base)] = place(payload)

        base = 0x791F1E
        addr = native(base)
        self.redirects[addr] = self.extend_rel16(base, virtual_read, place)
        assert not self.edits, 'Unconsumed expanded HYPER entries: %s' % sorted(self.edits)

        # Even the translated PC-relative indexing macros emit an absolute LEA
        # (usually after saving A0). Adjust the operand without moving code.
        rewritten = 0
        for old, new in self.redirects.items():
            old_bytes = old.to_bytes(3, 'big')
            at = 0x1000
            while (at := image.find(old_bytes, at, code_end)) >= 0:
                k = at
                at += 1
                if not k & 1 or image[k - 1] not in (0, 1):
                    continue
                op = struct.unpack_from('>H', image, k - 3)[0]
                if op & 0xF1FF not in (0x41F9, 0x203C, 0x207C):
                    continue
                struct.pack_into('>I', image, k - 1, new)
                rewritten += 1
                if old in stride_patches and op & 0xF1FF == 0x41F9:
                    stride, count = stride_patches[old]
                    reg = (op >> 9) & 7
                    # Restrictions to the row-selection prologue avoid changing
                    # later field offsets in the same drawing/fight routine.
                    for pos in range(k + 3, min(k + 21, code_end), 2):
                        word, displacement = struct.unpack_from('>HH', image, pos)
                        if word == 0x41E8 | (reg << 9) | reg and displacement in (stride, 2 * stride) and displacement < count*stride:
                            struct.pack_into('>H', image, pos + 2, displacement * ROSTER_SIZE // 40)
        journal('Expanded %d HYPER tables in T4; redirected %d native readers' % (len(self.redirects), rewritten))

    @staticmethod
    def grid_icons(cache, data, place):
        import plan_commun_max as layout

        folder = Path(cache)
        records = json.loads((folder.parent / 'converti/icones/icones.json').read_text(encoding='utf-8'))
        origin = 0x4DAAB + (folder / 'max_gfx.bin').stat().st_size // 128
        header = bytearray(data(0x698F10, 12))
        frame_type, size, last, reserved, positions = struct.unpack('<HHHHI', header)
        assert (frame_type, size, last, reserved, positions) == (16, 148, 36, 0, 0x69C1B4)
        original_positions = data(positions, size)
        tiles = bytearray(data(0x698F1C, size))
        additions = bytearray()
        for name, x, y in (('pl26', -88, -64), ('pl27', 56, -64),
                           ('pl28', -88, 32), ('pl29', 56, 32)):
            icon = records[name]
            code = layout.code(int(icon['code_global'][1:], 16), origin)
            tiles.extend(struct.pack('<HH', code, icon['attribut']))
            additions.extend(struct.pack('<hh', x, y))
        new_positions = place(original_positions + additions)
        struct.pack_into('<HHHHI', header, 0, frame_type, len(tiles), len(tiles) // 4 - 1,
                         reserved, new_positions)
        return place(header + tiles)

    @staticmethod
    def extend_rel16(address, read, place):
        head = list(struct.unpack('>40H', read(address, 80)))
        assert min(head) >= 80 and max(head) < 0x7BF0, (hex(address), head)
        end = (max(head) + 0x400 + 1) & ~1
        raw = swap_words(read(address + 80, end - 80))
        new = [value + 16 for value in head] + [head[0] + 16] * 7 + [head[39] + 16]
        return place(struct.pack('<48H', *new) + raw)

    def throw_tables(self, extended, read, place):
        # Some entries already point to converted MAX throws with 48-entry
        # defender headers. Expand original defender tables once each.
        targets = {}
        for i in range(ROSTER_SIZE):
            address, = struct.unpack_from('<I', extended, 4*i)
            if not address or address & TAG:
                continue
            if address not in targets:
                targets[address] = self.extend_rel16(address, read, place)
            struct.pack_into('<I', extended, 4*i, targets[address])
