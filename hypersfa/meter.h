// The frame meter: what each fighter does, a cell a step of the game, and what each move takes. The same one as in the
// author's other ports (KOF XI United), with this game's own states. It counts as Street Fighter 6's does:
//   - a hit stops both: the steps in which both are stopped, and a super's flash, are not counted;
//   - STARTUP includes the first frame that hits; TOTAL is the whole move;
//   - the advantage is how much before the other one the attacker can act.
// It is fed once for every step of the game, not for every picture: with TURBO there are pictures with two steps, and a
// move takes the same at any speed.
//
// What it reads of each fighter ($FF8400, $FF8800; docs/TECHNICAL.md):
//   +$04 what is happening to it: 0 nothing, 2 it was hit or guards, 4 it throws, 6 it is thrown
//   +$06 the step of that; +$07 what it does: 6 jump, $A normal attack, $E special, $10 super
//   +$1C its drawing (low word first); byte 8 of the drawing: the box that hits, 0 none
//   +$5E steps the hit still stops it; +$82 it guards; +$A8 it attacks; +$C8, $C9, $CB the boxes that can be hit
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include "native_game.h"

namespace hypersfa {

struct FrameMeter {
    enum Does : uint8_t { Nothing, Moves, Startup, Active, Recovery, Hit, Guard, kinds };
    static constexpr uint8_t does = 15, stopped = 16, shot = 32, safe = 64;   // of a cell; stopped: the hit stops only this one; safe: nothing can hit it
    static constexpr int cells = 76, parts = 12, quietAfter = 20;
    struct Move {
        bool there, thrown, cancelled, down, known, grab;   // thrown: what hits is a projectile; known: both are free again
        int startup, total, hits, active[parts], gap[parts], recovery, advantage;
        uint8_t contact;                                    // 0, Hit or Guard
    };

    int count = 0;
    uint8_t cell[2][cells]{};
    Move move[2]{};

private:
    static constexpr uint32_t fighter[2]{0xFF8400, 0xFF8800};
    struct Side { bool open, again, air, oldShot; uint8_t what, stage; int run; } at[2]{};
    struct Contact { bool waits; int free[2]; } contact[2]{};
    uint8_t was[2]{}, stepWas[2]{}, stop[2]{}, reaction[2]{};
    bool running = false;
    int quiet = 0, clock = 0, last = -1;

    // the move of a side, in a step that counts
    Does attack(int i, uint8_t step, uint8_t what, bool hits, bool shots) {
        Move& v = move[i];
        Side& s = at[i];
        // the step in which a cancel is waiting still belongs to the move before
        if (s.open && !step && what != 6) { s.again = true; ++v.total; if (s.stage == Active) ++v.active[v.hits - 1]; else if (s.stage == Recovery) ++v.recovery; return Does(s.stage); }
        if (s.open && (s.again || what != s.what)) { v.cancelled = true; s.open = false; }
        if (!s.open) {
            v = {};
            s = {};
            v.there = s.open = true;
            s.stage = Startup;
            s.what = what;
            s.oldShot = shots;                              // one from before is not of this move
            contact[i].waits = false;
        }
        if (!shots) s.oldShot = false;
        Does now = hits ? Active : s.stage == Startup ? Startup : Recovery;
        if (now == Startup && shots && !s.oldShot) { v.startup = s.run + 1; v.thrown = true; now = Recovery; }
        if (now != s.stage) {
            if (now == Active) {
                if (s.stage == Startup) v.startup = s.run + 1;
                else if (v.hits && v.hits < parts) v.gap[v.hits - 1] = v.recovery;
                v.recovery = 0;
                if (v.hits < parts) ++v.hits;
            }
            s.stage = now;
            s.run = 0;
        }
        ++s.run;
        ++v.total;
        if (now == Active) ++v.active[v.hits - 1];
        if (now == Recovery) ++v.recovery;
        return now;
    }

public:
    void restart() { *this = {}; }
    static bool fighting(cps2recomp::Machine& m) {
        return m.Read16(0xFF8000) == 2 && m.Read16(0xFF8004) == 4 && m.Read16(0xFF8008) == 6 && m.Read16(0xFF800C) == 6;
    }

    // number: the game's own count of steps; each one is seen once
    void step(cps2recomp::Machine& m, uint8_t number) {
        if (number == last) return;
        last = number;
        if (!fighting(m)) { if (m.Read16(0xFF8008) != 6 || m.Read16(0xFF800C) < 6) { restart(); last = number; } else running = false; return; }
        if (!m.Read8(fighter[0] + 1) || !m.Read8(fighter[1] + 1)) { restart(); last = number; return; }   // the fight against two
        const bool flash = m.Read8(0xFF8124);

        bool shots[2]{};
        for (uint32_t p = firstObject; p < lastObject; p += 0x100)
            if (projectile(m, p) && hitBox(m, p)) for (int i = 0; i < 2; ++i) shots[i] |= m.Read16(p + 0x36) == uint16_t(fighter[i]);

        Does now[2];
        bool held[2], hit[2]{}, safeNow[2];
        ++clock;
        for (int i = 0; i < 2; ++i) {
            const uint32_t p = fighter[i];
            const uint8_t state = m.Read8(p + 4), step = m.Read8(p + 6), what = m.Read8(p + 7), jumps = 6;
            held[i] = stop[i];
            stop[i] = m.Read8(p + 0x5E);
            const bool counts = !held[i] && !flash, attacks = m.Read8(p + 0xA8) || what == 0xA || what == 0xE || what == 0x10;
            safeNow[i] = !m.Read8(p + 0xC8) && !m.Read8(p + 0xC9) && !m.Read8(p + 0xCB);
            if (state == 2) {
                hit[i] = !step && !what && !(was[i] == 2 && !stepWas[i]);
                if (hit[i] || was[i] != 2) reaction[i] = m.Read8(p + 0x82) && !step ? Guard : Hit;
                if (stepWas[i] == 0 && step == 4 && !what) reaction[i] = Guard;
                if (step == 2 && !what) reaction[i] = Hit;
                now[i] = Does(reaction[i]);
                at[i].open = false;
            } else if (state == 6) {
                hit[i] = was[i] != 6;
                now[i] = Hit;
                reaction[i] = Hit;
                at[i].open = false;
            } else if (state == 4) {                        // a throw: it catches at once
                if (was[i] != 4) at[i].open = false;
                now[i] = counts || !at[i].open ? attack(i, 2, 4, !at[i].open, false) : Does(at[i].stage);
                move[i].grab = true;
            } else if (attacks) now[i] = counts || !at[i].open ? attack(i, step, what, hitBox(m, p), shots[i]) : Does(at[i].stage);
            else if (at[i].open) {                          // it lands, or the step after the last one: it cannot attack yet
                now[i] = Recovery;
                if (counts) {
                    at[i].stage = Recovery;
                    ++move[i].recovery;
                    ++move[i].total;
                    if (what != jumps) at[i].open = false;
                }
            } else now[i] = what == jumps ? Moves : Nothing;
            was[i] = state;
            stepWas[i] = step;
        }

        for (int i = 0; i < 2; ++i) {                       // i attacks
            const int to = !i;
            Move& v = move[i];
            Contact& c = contact[i];
            // It hit without a box: a special throw, that catches in this step; or, point-blank, a projectile that comes out and
            // hits in the same one, and is never seen
            if (hit[to] && at[i].open && at[i].stage == Startup && now[i] == Startup && at[i].what != 0xA) {
                const bool catches = m.Read8(fighter[to] + 4) == 6;
                v.startup = at[i].run;
                v.thrown = !catches;
                now[i] = catches ? Active : Recovery;
                at[i].stage = now[i];
                at[i].run = 1;
                if (catches) v.hits = v.active[0] = 1; else v.recovery = 1;
            }
            if (hit[to]) { v.contact = now[to]; v.known = v.down = false; c = {true, {0, 0}}; }
            else if (c.waits && (now[to] == Hit || now[to] == Guard)) v.contact = now[to];
            if (!c.waits) continue;
            if (now[to] == Hit && was[to] == 2 && stepWas[to] >= 6) v.down = true;
            if (!c.free[0] && now[i] <= Moves) c.free[0] = clock;
            if (!c.free[1] && now[to] != Hit && now[to] != Guard) c.free[1] = clock;
            if (now[i] == Hit || now[i] == Guard) c.waits = false;                       // it got one too
            else if (c.free[0] && c.free[1]) { c.waits = false; v.known = true; v.advantage = c.free[1] - c.free[0]; }
        }

        const bool busy = now[0] != Nothing || now[1] != Nothing || shots[0] || shots[1];
        if (!running) {
            if (!busy) return;
            running = true;
            quiet = count = 0;
            for (int i = 0; i < 2; ++i) if (!at[i].open) move[i].there = false;
        }
        if (flash || (held[0] && held[1])) return;
        if (count == cells) {
            for (auto& row : cell) std::memmove(row, row + 1, cells - 1);
            --count;
        }
        for (int i = 0; i < 2; ++i)
            cell[i][count] = uint8_t(now[i] | (held[i] ? stopped : 0) | (shots[i] ? shot : 0) | (safeNow[i] && now[i] >= Moves && now[i] <= Recovery ? safe : 0));
        ++count;
        if (busy) quiet = 0;
        else if (++quiet == quietAfter) { running = false; count = std::max(0, count - quietAfter); }
    }

    // What the fighters throw is among the game's objects: kind 8 ($+09), of the fighter in $+36
    static constexpr uint32_t firstObject = 0xFF9400, lastObject = 0xFFBC00;
    static bool projectile(cps2recomp::Machine& m, uint32_t p) { return m.Read8(p) == 1 && m.Read8(p + 1) && m.Read8(p + 9) == 8; }
    static uint8_t hitBox(cps2recomp::Machine& m, uint32_t p) {
        const uint32_t drawing = (uint32_t(m.Read16(p + 0x1E)) << 16 | m.Read16(p + 0x1C)) & 0xFFFFFE;
        return drawing && drawing < 0xF00000 ? uint8_t(m.Read16(drawing + 8) >> 8) : 0;
    }

    // STARTUP 4  ACTIVE 3(13)3  RECOVERY 12  TOTAL 25
    std::string text(int side) const {
        const Move& v = move[side];
        if (!v.there) return {};
        if (v.grab) return "THROW  TOTAL " + std::to_string(v.total);
        std::string s = "STARTUP " + (v.startup ? std::to_string(v.startup) : "-") + "  ACTIVE ";
        if (!v.hits) s += v.thrown ? "SHOT" : "-";
        for (int i = 0; i < v.hits; ++i) {
            s += std::to_string(v.active[i]);
            if (i + 1 < v.hits) s += "(" + std::to_string(v.gap[i]) + ")";
        }
        return s + (v.cancelled ? "  CANCELLED" : "  RECOVERY " + std::to_string(v.recovery) + "  TOTAL " + std::to_string(v.total));
    }
    std::string result(int side) const {                    // HIT +2
        const Move& v = move[side];
        if (!v.there || !v.contact) return {};
        std::string s = v.contact == Guard ? "GUARD" : v.down ? "DOWN" : "HIT";
        if (v.known) s += (v.advantage >= 0 ? " +" : " ") + std::to_string(v.advantage);
        return s;
    }
};

} // namespace hypersfa
