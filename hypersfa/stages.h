// CHEATS > STAGE: fights in the chosen stage, in every mode, whoever fights.
// (the classic ones, only in Versus and Training).
//
// The game has two sets of stages. Alpha 3's: one per fighter, number = fighter ID (12 and 14 are left out: no fighter uses
// them; same maps as 04 and 06). And the classic ones, which Versus uses when player 2 is an Alpha 1 or Alpha 2 version.
// $FF8100 = stage x 2, $FF8174 = the same for the next load, $FF7E11 = the fight chooses the set, $FF7E10 = 1 Alpha 3, 0 classic.
// The choice travels in bits 40-47 of controller 1, so replays (.hrep) store it.
#pragma once
#include <cctype>
#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <iterator>
#include <memory>
#include <string>
#include "native_game.h"

namespace hypersfa {

struct StageCheat {
    struct Stage { const char* code; uint8_t number; bool classic; const char* name; };
    static constexpr Stage list[]{
        {"00", 0x00, false, "RYU"}, {"01", 0x01, false, "KEN"}, {"02", 0x02, false, "AKUMA"}, {"03", 0x03, false, "CHARLIE"},
        {"04", 0x04, false, "CHUN-LI"}, {"05", 0x05, false, "ADON"}, {"06", 0x06, false, "SODOM"}, {"07", 0x07, false, "GUY"},
        {"08", 0x08, false, "BIRDIE"}, {"09", 0x09, false, "ROSE"}, {"0a", 0x0A, false, "M.BISON"}, {"0b", 0x0B, false, "SAGAT"},
        {"0c", 0x0C, false, "DAN"}, {"0d", 0x0D, false, "SAKURA"}, {"0e", 0x0E, false, "ROLENTO"}, {"0f", 0x0F, false, "DHALSIM"},
        {"10", 0x10, false, "ZANGIEF"}, {"11", 0x11, false, "GEN"}, {"13", 0x13, false, "GEN (CRANE)"}, {"15", 0x15, false, "BALROG (FIELD)"},
        {"16", 0x16, false, "CAMMY"}, {"17", 0x17, false, "EVIL RYU"}, {"18", 0x18, false, "E.HONDA"}, {"19", 0x19, false, "BLANKA"},
        {"1a", 0x1A, false, "R.MIKA"}, {"1b", 0x1B, false, "CODY"}, {"1c", 0x1C, false, "VEGA"}, {"1d", 0x1D, false, "KARIN"},
        {"1e", 0x1E, false, "JULI"}, {"1f", 0x1F, false, "JUNI"}, {"20", 0x20, false, "GUILE"}, {"21", 0x21, false, "FEI LONG"},
        {"22", 0x22, false, "DEE JAY"}, {"23", 0x23, false, "T.HAWK"}, {"24", 0x24, false, "SHIN AKUMA"}, {"25", 0x25, false, "BALROG (LAS VEGAS)"},
        {"c1", 0, true, "GREAT WALL"}, {"c2", 1, true, "WATERFALL"}, {"c3", 2, true, "ROCKS (NIGHT)"}, {"c4", 3, true, "ROCKS (DAY)"}};
    static constexpr unsigned count = unsigned(std::size(list));
    static constexpr int shift = 40;
    static constexpr uint64_t mask = uint64_t(0xFF) << shift;

    unsigned choice = 0;      // 0 = AUTO, the one the game would use; 1-40 = list
    bool loadNow = false;     // for one frame: starts the match again, to load it
    bool swapNow = false;     // for one frame: changes it under the fight in progress (StageSwap)

    uint64_t bits() const { return uint64_t(choice | unsigned(loadNow) << 6 | unsigned(swapNow) << 7) << shift; }
    static unsigned find(std::string code) {   // --stage; 0 if there is none
        for (char& c : code) c = char(std::tolower((unsigned char)c));
        for (unsigned i = 0; i < count; ++i) if (code == list[i].code) return i + 1;
        return 0;
    }
    std::string label() const {
        if (!choice) return "AUTO";
        const auto& s = list[choice - 1];
        return std::to_string(choice) + "/" + std::to_string(count) + " " + s.name + (s.classic ? " (VS/TRAINING)" : "");
    }
    // the stage asked for in this frame for the fight in progress; none if it is AUTO or a classic one in the Arcade
    static const Stage* asked(cps2recomp::Machine& m, uint64_t p1) {
        const unsigned v = unsigned(p1 >> shift) & 0xFF, wanted = v & 0x3F;
        return v & 0x80 && playable(m, wanted) ? &list[wanted - 1] : nullptr;
    }
    static bool playable(cps2recomp::Machine& m, unsigned wanted) {
        if (!wanted || wanted > count) return false;
        const unsigned mode = m.Read8(0xFF4201);
        return mode == 1 || mode == 4 || !list[wanted - 1].classic;
    }
    // The stage is on screen: from the curtain that opens after the VS screen until the last pose of the match.
    static bool showing(cps2recomp::Machine& m) {
        if (m.Read16(0xFF8000) != 2 || m.Read16(0xFF8004) != 4) return false;
        return m.Read16(0xFF8008) == 6 || (m.Read16(0xFF8008) == 4 && m.Read16(0xFF800C) == 4);
    }
    static bool fighting(cps2recomp::Machine& m) { return m.Read16(0xFF8000) == 2 && m.Read16(0xFF8004) == 4 && m.Read16(0xFF8008) == 6 && m.Read16(0xFF800C) == 6; }
    static void apply(cps2recomp::Machine& m, uint64_t p1) {
        const unsigned v = unsigned(p1 >> shift) & 0x7F, wanted = v & 0x3F;
        if (v & 0x40 && fighting(m)) { m.Write16(0xFF8008, 0); m.Write16(0xFF800C, 0); }
        if (!wanted || wanted > count || m.Read16(0xFF8000) != 2 || m.Read16(0xFF8004) != 4) return;
        const unsigned phase = m.Read16(0xFF8008);
        if ((phase != 2 && phase != 4) || showing(m)) return;  // map and VS: the stage is loaded there, before the curtain opens
        const auto& s = list[wanted - 1];
        const unsigned mode = m.Read8(0xFF4201);
        const bool story = mode != 1 && mode != 4;             // neither Versus nor Training: only the Alpha 3 set is loaded there
        if (story && s.classic) return;
        m.Write16(0xFF8100, uint16_t(s.number * 2)); m.Write16(0xFF8174, uint16_t(s.number * 2));
        if (!story) m.Write8(0xFF7E11, 1);
        m.Write8(0xFF7E10, uint8_t(!s.classic));
    }
};

// CHEATS > CHANGE STAGE NOW: another stage under the fight in progress, which goes on where it was.
//
// The game only knows how to build a stage before a fight. So a copy of it starts a match in the new stage, out of sight,
// takes its camera to where the fight is, and hands over the scenery: the background maps, their colors, the scenery's
// objects (a pool of their own, $FFC000-$FFC7FF) and the scroll of each layer. The fight itself is not touched.
// It depends on nothing outside the game's state, so replays repeat it.
struct StageSwap {
    struct Range { uint32_t from, to; };
    static constexpr Range scenery[]{
        {0xFF31C0, 0xFF3350},                          // color animations and tables of the layers
        {0xFF3CAC, 0xFF3CBA}, {0xFF4174, 0xFF4178},
        {0xFF4130, 0xFF413C}, {0xFF4144, 0xFF4150},    // the page of each map, asked for and in use (Cammy's windmill has two)
        {0xFF8020, 0xFF8056},                          // video registers
        {0xFF8100, 0xFF8102}, {0xFF8174, 0xFF8176},    // the stage
        {0xFF8200, 0xFF83A0},                          // the three layers, the camera and what moves by itself (clouds, trains)
        {0xFFC000, 0xFFC800},                          // the objects of the scenery, and their list of free ones
        {0xFFEE8C, 0xFFEE8E}, {0xFFEEBB, 0xFFEEBC}, {0xFFEF50, 0xFFEF70},
        {0xFFFAC4, 0xFFFB1C}};                         // the 11 lights of Las Vegas ($09D5A8), each with its own color animation
    static constexpr Range colors[]{{0x90C1E0, 0x90C2A0}, {0x90C400, 0x90D000}};   // scenery objects, the three layers

    // The woman who watches Dhalsim in his own stage ($043D54) is his, an effect (pool $FFB000) and not scenery: she is
    // freed as routine $094D5A does, and her shadow goes with her.
    static void sendHome(cps2recomp::Machine& m) {
        for (uint32_t a = 0xFFB000; a < 0xFFC000; a += 0x80) {
            if (!m.Read8(a + 1) || m.Read16(a + 2) != 0x4F46) continue;
            for (uint32_t k = 0; k < 0x10; k += 2) m.Write16(a + k, 0);
            for (uint32_t k = 0x26; k < 0x30; k += 2) m.Write16(a + k, 0);
            m.Write8(a + 9, 0x10); m.Write8(a + 0x31, 0);
            const auto top = uint16_t(m.Read16(0xFFEE8A) - 2);
            m.Write16(0xFF0000 + top, uint16_t(a)); m.Write16(0xFFEE8A, top);
            m.Write8(0xFFEEB8, uint8_t(m.Read8(0xFFEEB8) + 1));
        }
    }

    // Returns the hidden frames it took; 0 if the stage could not be built, with the fight untouched.
    static int run(alpha::NativeGame& game, std::shared_ptr<const alpha::Assets> assets, const StageCheat::Stage& stage, uint64_t options) {
        auto& m = game.machine();
        if (!StageCheat::showing(m)) return 0;
        alpha::NativeGame hidden(std::move(assets));
        // Cammy's stage and a few others change the graphics bank of the layers; a new match starts from the usual ones
        uint16_t banks[3];
        for (uint32_t k = 0; k < 3; ++k) banks[k] = hidden.machine().Read16(0x804200 + 2 * k);
        hidden.load(game.save());
        hidden.wideGameplay(game.wideGameplay());
        auto& other = hidden.machine();
        other.drawing = false;
        for (uint32_t k = 0; k < 3; ++k) other.Write16(0x804200 + 2 * k, banks[k]);
        const auto phase = [&] { return other.Read16(0xFF8008); };
        const auto sub = [&] { return other.Read16(0xFF800C); };
        const auto number = uint16_t(stage.number * 2);
        rhk::net::Pads idle;
        idle.p1 = options; idle.p2 = 0;
        int frames = 0;
        // a new match, from the VS screen on: there the stage is loaded
        other.Write16(0xFF8008, 4); other.Write16(0xFF800C, 0); other.Write16(0xFF8010, 0);
        for (; frames < 600 && !(phase() == 6 && sub() >= 4); ++frames) {
            if (phase() == 4) {
                other.Write16(0xFF8100, number); other.Write16(0xFF8174, number);
                other.Write8(0xFF7E11, 1); other.Write8(0xFF7E10, uint8_t(!stage.classic));
            }
            hidden.step(idle);
        }
        if (phase() != 6 || sub() < 4) return 0;
        // Its camera goes to where the fight's is, followed by all the layers. The game itself takes it there: it keeps both
        // fighters between $60 and $120 of the picture, and the highest one at $60 above the ground line.
        for (uint32_t at : {0xFF8201u, 0xFF8281u, 0xFF8301u}) other.Write8(at, 1);   // the layers move, as in the round
        for (int n = 0, still = 0, stuck = 0, wasX = 0, wasY = 0; n < 240 && still < 8 && stuck < 24; ++n, ++frames) {
            const int x = int16_t(m.Read16(0xFF82A2)), y = int16_t(m.Read16(0xFF82A6));
            int now = int16_t(other.Read16(0xFF82A2));
            const int up = int16_t(other.Read16(0xFF82A6));
            stuck = now == wasX && up == wasY ? stuck + 1 : 0;          // Vega's stage and Las Vegas are narrower than the rest
            wasX = now; wasY = up;
            if (now != x || up != y) still = 0;
            if (std::abs(now - x) <= 8 && std::abs(up - y) <= 8) {   // it goes 8 dots at a time: the last step, exact
                for (uint32_t at : {0xFF8292u, 0xFF82A2u, 0xFF82AAu}) { other.Write16(at, uint16_t(x)); other.Write16(at + 4, uint16_t(y)); }
                now = x;
            }
            for (uint32_t fighter : {0xFF8400u, 0xFF8800u, 0xFF8C00u, 0xFF9000u}) {   // the last two: Juni and Juli's
                other.Write16(fighter + 0x12, uint16_t(x + (now > x ? 0x60 : now < x ? 0x120 : 0xC0)));
                other.Write16(fighter + 0x16, uint16_t(y + 0x60));
            }
            other.Write16(0xFF800C, 6); other.Write8(0xFF810F, 0);   // in the round, no longer held by the ROUND letters
            hidden.step(idle);
            still = now == x && int16_t(other.Read16(0xFF82A6)) == y ? still + 1 : 0;
        }
        const bool lights = m.Read8(0xFF7E10) && m.Read16(0xFF8100) == 0x25 * 2;
        for (const auto& r : scenery) for (uint32_t a = r.from; a < r.to; ++a) m.Write8(a, other.Read8(a));
        const unsigned mode = m.Read8(0xFF4201);
        if (mode == 1 || mode == 4) m.Write8(0xFF7E11, 1);   // Versus and Training: this fight chooses the set
        m.Write8(0xFF7E10, uint8_t(!stage.classic));
        if (stage.classic || stage.number != 0x0F) sendHome(m);
        // graphics bank of each layer, then the maps and the line scroll tables; $90C000-$90CFFF are the colors, the fight's
        // but for those of the scenery
        for (uint32_t a = 0x804200; a < 0x804206; a += 2) m.Write16(a, other.Read16(a));
        const auto end = 0x900000 + uint32_t(m.videoRam.size());
        for (uint32_t a = 0x900000; a < end; a += 2) if (a < 0x90C000 || a >= 0x90D000) m.Write16(a, other.Read16(a));
        for (const auto& r : colors) for (uint32_t a = r.from; a < r.to; a += 2) m.Write16(a, other.Read16(a));
        // the lights of Las Vegas tint the fighters, and nobody would give them their colors back
        if (lights) for (uint32_t a = 0x90C000; a < 0x90C1E0; a += 2) m.Write16(a, other.Read16(a));
        std::copy(other.scrollFromExtra.begin(), other.scrollFromExtra.end(), m.scrollFromExtra.begin());
        return frames;
    }
};

}
