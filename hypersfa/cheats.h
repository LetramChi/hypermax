// The options that came after the first ones: Training's (DUMMY RESPONSE, where to start again) and CHEATS'.
//
// They travel in bits 24-39 of controller 1, by turns: four bits say which word it is and twelve are the word. So replays
// (.hrep) store them and play back the same, and those from before, without any, leave everything as it was.
#pragma once
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>
#include "native_game.h"

namespace hypersfa {

struct MoreOptions {
    enum Reversal : unsigned { NoReversal, Throw, Jump, LowKick, DragonPunch, DragonKick, FireballPunch, FireballKick, BackPunch, BackKick, SuperPunch, SuperKick, Recording, reversals };
    enum Height : unsigned { AnyHeight, High, Low, RandomHeight };
    enum Place : unsigned { AtStart, LeftCorner, RightCorner, Saved };
    enum Event : unsigned { NoEvent, SavePlace };
    static constexpr const char* reversalNames[]{"OFF", "THROW", "JUMP", "LOW LK", "623+P", "623+K", "236+P", "236+K", "214+P", "214+K", "236236+P", "236236+K", "RECORDING"};
    static constexpr const char* heightNames[]{"ANY", "HIGH", "LOW", "RANDOM"};
    static constexpr const char* placeNames[]{"START", "LEFT CORNER", "RIGHT CORNER", "SAVED"};
    static constexpr unsigned slots = 4;

    // Training
    unsigned reversal = NoReversal, height = AnyHeight, place = AtStart, recordTo = 0, play = 0;   // play: slots = any of them
    bool onWakeUp = true, onGuard = true, onHit = false, counter = false;
    // CHEATS; in Training only the gauges, as it has its own life and no clock. [0] player 1, [1] player 2
    bool life[2]{}, super[2]{}, custom[2]{}, guard[2]{}, time = false;
    unsigned rival = 0;                  // the next one of the Arcade: 0 the game's, or ID + 1

    static constexpr int shift = 24, words = 4;
    static constexpr uint64_t mask = uint64_t(0xFFFF) << shift;
    unsigned word(int n) const {
        const auto two = [](const bool (&v)[2]) { return unsigned(v[0]) | unsigned(v[1]) << 1; };
        switch (n) {
        case 0: return reversal | unsigned(onWakeUp) << 4 | unsigned(onGuard) << 5 | unsigned(onHit) << 6 | height << 7 | unsigned(counter) << 9;
        case 1: return recordTo | play << 2 | place << 5;
        case 2: return two(life) | two(super) << 2 | two(custom) << 4 | two(guard) << 6 | unsigned(time) << 8;
        default: return rival;
        }
    }
    void take(int n, unsigned v) {
        const auto two = [](bool (&to)[2], unsigned from) { to[0] = from & 1; to[1] = from & 2; };
        switch (n) {
        case 0:
            reversal = std::min(v & 15, unsigned(Recording)); onWakeUp = v & 16; onGuard = v & 32; onHit = v & 64;
            height = v >> 7 & 3; counter = v & 512;
            break;
        case 1: recordTo = v & 3; play = std::min(v >> 2 & 7, slots); place = v >> 5 & 3; break;
        case 2: two(life, v); two(super, v >> 2); two(custom, v >> 4); two(guard, v >> 6); time = v & 256; break;
        case 3: rival = v & 63; break;
        }
    }
    // What is written on the picture while they are on: a won fight, or a video, does not hide them.
    std::string active() const {
        std::string text;
        const auto add = [&](const char* name, const bool (&v)[2]) {
            if (v[0] || v[1]) text += (text.empty() ? "" : " + ") + std::string(name) + (v[0] && v[1] ? "" : v[0] ? " P1" : " P2");
        };
        add("LIFE", life); add("SUPER", super); add("CUSTOM", custom); add("GUARD", guard);
        if (time) text += text.empty() ? "TIME" : " + TIME";
        return text.empty() ? text : "CHEATS: " + text;
    }
    uint64_t bits(uint64_t frame, Event event) const {
        const auto n = event ? 15u : unsigned(frame % words) + 1;
        return uint64_t(n << 12 | (event ? unsigned(event) : word(int(n) - 1))) << shift;
    }
    // What came with this frame; false if it is from before these options.
    bool receive(uint64_t p1, Event& event) {
        const unsigned v = unsigned(p1 >> shift) & 0xFFFF, n = v >> 12;
        event = n == 15 ? Event(v & 0xFFF) : NoEvent;
        if (n && n <= words) take(int(n) - 1, v & 0xFFF);
        return n;
    }
};

// ID of each character in the game
struct Rival { uint8_t id; const char* name; };
inline constexpr Rival rivals[]{
    {0x00, "RYU"}, {0x01, "KEN"}, {0x02, "AKUMA"}, {0x03, "CHARLIE"}, {0x04, "CHUN-LI"}, {0x05, "ADON"}, {0x06, "SODOM"}, {0x07, "GUY"},
    {0x08, "BIRDIE"}, {0x09, "ROSE"}, {0x0A, "M.BISON"}, {0x0B, "SAGAT"}, {0x0C, "DAN"}, {0x0D, "SAKURA"}, {0x0E, "ROLENTO"}, {0x0F, "DHALSIM"},
    {0x10, "ZANGIEF"}, {0x11, "GEN"}, {0x15, "BALROG"}, {0x16, "CAMMY"}, {0x18, "E.HONDA"}, {0x19, "BLANKA"}, {0x1A, "R.MIKA"}, {0x1B, "CODY"},
    {0x1C, "VEGA"}, {0x1D, "KARIN"}, {0x1E, "JULI"}, {0x1F, "JUNI"}, {0x20, "GUILE"}, {0x21, "FEI LONG"}, {0x22, "DEE JAY"}, {0x23, "T.HAWK"},
    {0x26, "EAGLE"}, {0x27, "MAKI"}, {0x2D, "YUN"}, {0x2E, "INGRID"}};
inline constexpr unsigned rivalCount = unsigned(std::size(rivals));
inline unsigned rivalPlace(unsigned option) {   // of MoreOptions::rival: 0 AUTO, or its line + 1
    for (unsigned i = 0; option && i < rivalCount; ++i) if (rivals[i].id + 1u == option) return i + 1;
    return 0;
}
inline const char* rivalName(unsigned option) { const unsigned n = rivalPlace(option); return n ? rivals[n - 1].name : "AUTO"; }

struct Cheats {
    static bool arcade(cps2recomp::Machine& m) { return m.Read16(0xFF8000) == 2 && m.Read16(0xFF8004) == 4 && m.Read8(0xFF4201) == 0; }
    // The Arcade's ten rivals are in $FF4B2E, one byte each, and $FF8114 is the fight in progress. When it is won the game takes
    // the first one that is not marked as beaten in $FF8540: its ID to $FF8903, its stage to $FF8174. It is loaded some seconds
    // later, and in between it can be another. The fifth, the ninth and the tenth belong to the story: they stay.
    static unsigned rivalAt(cps2recomp::Machine& m, unsigned n) { return m.Read8(0xFF4B2Eu + (n ^ 1)); }
    static unsigned table(cps2recomp::Machine& m, uint32_t at) { return m.Read8(at ^ 1); }
    static unsigned character(cps2recomp::Machine& m, unsigned version) { return table(m, 0xD61C0 + (version & 0x7F)); }   // the ID can be an older version of it
    static bool story(unsigned n) { return n == 4 || n >= 8; }
    static uint32_t mark(unsigned id) { return id >= 0x20 ? 0xFF8544 : id >= 0x10 ? 0xFF8542 : 0xFF8540; }
    static bool beaten(cps2recomp::Machine& m, unsigned id) { return m.Read16(mark(id)) >> (id & 15) & 1; }
    static bool pending(cps2recomp::Machine& m, unsigned id, unsigned from, bool ofStory) {
        for (unsigned n = from; n < 10; ++n) if (story(n) == ofStory && rivalAt(m, n) == id && !beaten(m, id)) return true;
        return false;
    }
    enum class Fits { Yes, NotNow, Later, Story, Here };
    static Fits fits(cps2recomp::Machine& m, unsigned id) {
        if (!arcade(m) || m.Read16(0xFF8008) != 6) return Fits::NotNow;
        const unsigned now = m.Read16(0xFF8114);
        if (id == character(m, m.Read8(0xFF8903))) return Fits::Here;
        if (pending(m, id, 0, true)) return Fits::Story;
        unsigned next = now;
        while (next < 9 && (beaten(m, rivalAt(m, next)) || rivalAt(m, next) == character(m, m.Read8(0xFF8903)))) ++next;
        return story(next) ? Fits::Later : Fits::Yes;
    }
    static void chooseRival(cps2recomp::Machine& m, unsigned id) {
        if (!arcade(m) || m.Read16(0xFF8008) != 8 || story(m.Read16(0xFF8114))) return;
        const unsigned was = character(m, m.Read8(0xFF8903));
        if (was == id || pending(m, id, 0, true)) return;
        // One who was waiting changes places with the one who was next. Otherwise the one who was next stays out: always ten fights.
        if (!pending(m, id, m.Read16(0xFF8114), false)) m.Write16(mark(was), uint16_t(m.Read16(mark(was)) | 1u << (was & 15)));
        // From here on, as the game's own $0BEE44: which version of the character, with a draw from $FF80AE, and in which style.
        static constexpr uint32_t p = 0xFF8800;
        const auto put = [&](uint32_t at, unsigned v) { m.Write8(p + at, uint8_t(v)); };
        const unsigned kind = table(m, 0x4D9000 + id * 64 + (m.Read8(0xFF80AE) >> 2));
        unsigned place = id;
        put(0x103, id);
        if (kind >= 0x80) {
            put(0x15B, table(m, 0x4DA108 + kind)); put(0x130, table(m, 0x4DA110 + kind));
            put(0x15F, table(m, 0x4DA118 + kind)); put(0x123, table(m, 0x4DA120 + kind));
            if (kind >= 0x83) put(0x133, table(m, 0x4DA100 + kind));
        } else {
            const unsigned style = table(m, 0x4DA080 + kind);
            put(0x103, kind); put(0x117, table(m, 0x4DA000 + kind)); put(0x116, style);
            if (kind != id) for (const unsigned at : {0x15Bu, 0x130u, 0x15Fu, 0x123u, 0x133u}) put(at, 0);   // the older ones have a single style
            place = style & 0x10 ? kind : table(m, 0x4DA000 + kind);
        }
        m.Write16(0xFF8174, uint16_t(table(m, 0x4D8000 + place)));
    }

    static constexpr unsigned comboHeld = 0x40;
    // CUSTOM COMBO: it lasts until a hit, a super or the end of the round. There are two, each with its time in its own place.
    static void holdCombo(cps2recomp::Machine& m, uint32_t p) {
        if (const unsigned left = m.Read16(p + 0xBA); left) {   // Alpha 3's: +$BA is the gauge left, +$E4 the same in frames, three for each
            if (left < 0x8F) { m.Write16(p + 0xBA, 0x8F); m.Write16(p + 0xE4, uint16_t(m.Read16(p + 0xE4) + 3 * (0x8F - left))); }
            return;
        }
        // Alpha 2's: +$B8 counts down, with +$FA and +$FB beside it, and goes with two positions in its record of the fighter
        // (+$FC, +$FE). All are held together near the end.
        const unsigned left = m.Read8(p + 0xB8);
        if (!m.Read8(p + 0xFA) || left >= comboHeld) return;
        for (const unsigned at : {0xB8u, 0xFAu, 0xFBu}) if (m.Read8(p + at)) m.Write8(p + at, uint8_t(comboHeld));
        for (const unsigned at : {0xFCu, 0xFEu}) {
            const unsigned position = m.Read16(p + at), back = 2 * (comboHeld - left);
            if (position >= back) m.Write16(p + at, uint16_t(position - back));
        }
    }
    static void apply(cps2recomp::Machine& m, const MoreOptions& o) {
        if (m.Read16(0xFF8000) != 2 || m.Read16(0xFF8004) != 4) return;
        const bool training = m.Read8(0xFF4201) == 4;
        if (o.time && !training) m.Write8(0xFF80A3, 4);   // GameOptions puts its own back in every frame
        if (o.rival && !training) chooseRival(m, o.rival - 1);
        if (m.Read16(0xFF8008) != 6 || m.Read16(0xFF800C) != 6) return;
        static constexpr uint32_t all[]{0xFF8400, 0xFF8800, 0xFF8C00, 0xFF9000};   // the last two, the rivals who come together
        for (const uint32_t p : all) {
            const int side = p != all[0];
            if (!m.Read8(p + 1)) continue;
            if (o.life[side] && !training && int16_t(m.Read16(p + 0x50)) >= 0) { m.Write16(p + 0x50, 0x90); m.Write16(p + 0x52, 0x90); }
            if (o.guard[side]) { m.Write8(p + 0x24C, 0); m.Write8(p + 0x24A, 0); }
            if (o.custom[side] && m.Read8(p + 0xB8)) holdCombo(m, p);
            if (m.Read8(p + 0xB8) ? o.custom[side] : o.super[side]) m.Write16(p + 0x11E, m.Read8(p + 0x119) ? 0x30 : 0x90);
        }
    }
};

}
