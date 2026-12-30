// HITBOXES: the boxes in use of the fighters and of what they throw, as in the author's other ports.
//
// Each one has the number of its boxes at +$C9 (head), +$C8 (body), +$CB (legs) and +$CA (the one that pushes), and the
// one that hits in byte 8 of its drawing; the tables they are of, at +$90, +$94, +$98, +$9C and +$A0 (low word first).
// A box: middle x and y from where the fighter stands, half its width and half its height. 0: it has none.
#pragma once
#include <array>
#include <vector>
#include "meter.h"

namespace hypersfa {

struct Hitboxes {
    enum Kind : uint8_t { Push, Hurt, Hits, Stands };   // Stands: the cross where it is
    struct Box { Kind kind; float left, top, right, bottom; };   // over the game's 4:3 picture, 384 x 224
    using Boxes = std::vector<Box>;

    // The picture shows the fighters as they were `late` pictures before.
    static constexpr size_t late = 1;
    const Boxes& shown() const { return kept[0]; }
    void clear() { for (auto& k : kept) k.clear(); }
    void note(cps2recomp::Machine& m) {
        for (size_t i = 0; i < late; ++i) kept[i].swap(kept[i + 1]);
        read(m, kept[late]);
    }

private:
    std::array<Boxes, late + 1> kept;

    static void read(cps2recomp::Machine& m, Boxes& out) {
        out.clear();
        if (m.Read16(0xFF8000) != 2 || m.Read16(0xFF8004) != 4 || m.Read16(0xFF8008) != 6 || m.Read16(0xFF800C) < 4) return;
        const int cameraX = int16_t(m.Read16(0xFF82A2)), cameraY = int16_t(m.Read16(0xFF82A6));
        const auto one = [&](uint32_t p, bool fighter) {
            const float x = float(int16_t(m.Read16(p + 0x12)) - cameraX), y = float(239 - int16_t(m.Read16(p + 0x16)) + cameraY);
            const int side = m.Read8(p + 0x0A) & 1 ? -1 : 1;              // it looks to the right
            const auto add = [&](uint32_t table, unsigned number, unsigned size, Kind kind) {
                const uint32_t at = ((uint32_t(m.Read16(p + table + 2)) << 16 | m.Read16(p + table)) & 0xFFFFFE) + number * size;
                if (!number || at < 0x1000 || at >= 0xF00000) return;
                const float cx = x + side * int16_t(m.Read16(at)), cy = y - int16_t(m.Read16(at + 2)), hw = float(int16_t(m.Read16(at + 4))), hh = float(int16_t(m.Read16(at + 6)));
                if (hw > 0 && hh > 0) out.push_back({kind, cx - hw, cy - hh, cx + hw, cy + hh});
            };
            if (fighter) add(0x9C, m.Read8(p + 0xCA), 8, Push);
            add(0x90, m.Read8(p + 0xC9), 8, Hurt);
            add(0x94, m.Read8(p + 0xC8), 8, Hurt);
            add(0x98, m.Read8(p + 0xCB), 8, Hurt);
            add(0xA0, FrameMeter::hitBox(m, p), 40, Hits);
            if (fighter) out.push_back({Stands, x, y, x, y});
        };
        for (uint32_t p = 0xFF8400; p < 0xFF9400; p += 0x400) if (m.Read8(p + 1)) one(p, true);
        for (uint32_t p = FrameMeter::firstObject; p < FrameMeter::lastObject; p += 0x100) if (FrameMeter::projectile(m, p)) one(p, false);
    }
};

} // namespace hypersfa
