// GAME OPTION (exe menu, every mode) and Hyper's training mode.
//
// Training: the game keeps almost all of the PS2 training engine ($0996EC), but not its menu, which was
// console code. This is what that menu did: choose what the dummy does, guard, gauges, and start over.
// Everything travels in the high bits of the two controllers (24-63), so replays (.hrep) store it and play back the same.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <vector>
#include "cheats.h"
#include "native_game.h"
#include "meter.h"

namespace hypersfa {

// PS2 GAME OPTION: applies to the whole game and is saved in config.ini. The game reads these bytes where the arcade board had
// those of its EEPROM; at startup it loads the factory ones, which are the same values used here.
struct GameOptions {
    unsigned difficulty = 4, damage = 1, timer = 1, speed = 2, rounds = 1, com1 = 0, com2 = 0;
    static constexpr const char* timerNames[]{"SPEED 1", "SPEED 2", "SPEED 3", "SPEED 4", "INFINITY"};
    static constexpr const char* speedNames[]{"NORMAL", "TURBO1", "TURBO2", "FREE1", "FREE2"};
    static constexpr const char* roundNames[]{"1", "3", "5"};
    static constexpr int shift = 48;     // in the high bits of controller 1
    static constexpr unsigned ready = 0x10000;

    uint64_t bits() const {
        return uint64_t(1u | difficulty << 1 | damage << 4 | timer << 6 | speed << 9 | rounds << 12 | com1 << 14 | com2 << 15) << shift;
    }
    static void apply(cps2recomp::Machine& m, uint64_t pads, unsigned& before) {
        const unsigned v = unsigned(pads >> shift);
        if (!(v & 1)) return;                                 // replay older than this option
        const unsigned difficulty = v >> 1 & 7, damage = v >> 4 & 3, timer = std::min(v >> 6 & 7u, 4u),
                       speed = std::min(v >> 9 & 7u, 4u), rounds = std::min(v >> 12 & 3u, 2u);
        const unsigned task = m.Read16(0xFF8000);
        const bool title = task == 4 || task == 6, playing = task == 2;
        if (title) before |= ready;
        if (!(before & ready)) return;                        // RAM is not touched during the self-test
        m.Write8(0xFF80A1, uint8_t(difficulty)); m.Write8(0xFF80A0, uint8_t(damage)); m.Write8(0xFF80A2, uint8_t(speed));
        m.Write8(0xFF80DF, uint8_t(rounds)); m.Write8(0xFF80DE, uint8_t(rounds));
        m.Write8(0xFF4311, uint8_t(v >> 14 & 1)); m.Write8(0xFF4310, uint8_t(v >> 15 & 1));
        if (title || m.Read8(0xFF4201) != 4 || !playing) m.Write8(0xFF80A3, uint8_t(timer));   // Training always uses INFINITY
        if (playing && (before & 1) && v != (before & 0xFFFF)) {   // changed mid-game: the copies used by the fight
            static constexpr uint8_t speeds[]{0, 6, 8};
            if ((v ^ before) >> 1 & 7) m.Write8(0xFF80BF, uint8_t(difficulty));
            if ((v ^ before) >> 9 & 7 && speed < 3) m.Write8(0xFF8117, speeds[speed]);
        }
        before = v | ready;
    }
};

// PS2 EXTRA OPTION (fight rules), Training only. Each bit set to 1 is the second value. VITALITY NORMAL / RECOVER is
// left out: in Training life always comes back.
struct ExtraOption { const char* label; const char* off; const char* on; unsigned bit; int page; };
inline constexpr ExtraOption extraOptions[]{
    {"SP GAUGE 1P", "NORMAL", "RECOVER", 2, 0}, {"SP GAUGE 2P", "NORMAL", "RECOVER", 3, 0},
    {"SP GAUGE START", "LV3", "LV0", 4, 0}, {"GUARD GAUGE", "ON", "OFF", 5, 0},
    {"GUARD DAMAGE", "ON", "OFF", 6, 1}, {"COUNTER DAMAGE", "ON", "OFF", 7, 1}, {"GROUND GUARD", "ON", "OFF", 8, 1},
    {"MID-AIR GUARD", "ON", "OFF", 9, 1}, {"THROW", "ON", "OFF", 10, 1}, {"THROW ESCAPE", "ON", "OFF", 11, 1},
    {"BREAK FALL", "ON", "OFF", 12, 2}, {"DEFENSIVE ROLL", "ON", "OFF", 13, 2}, {"COMMAND TIMER", "ARCADE", "LONG", 14, 2},
    {"FRIENDSHIP", "NORMAL", "INFINITY", 15, 2}, {"ALPHA COUNTER", "ON", "OFF", 16, 2}};

// The options of the PS2 pause menu in Training, with the names and order of the original.
struct TrainingOptions {
    enum Dummy : unsigned { Human, Stand, Crouch, Jump, Com, Record, Playback };
    enum Guard : unsigned { Never, Auto, AfterHit, Random };
    enum Stun : unsigned { StunNormal, StunOff, StunFixed };
    enum Action : unsigned { None, Positions, Select, Title };
    unsigned dummy = Human, guard = Never, stun = StunNormal;
    bool super = true, custom = false, guardGauge = false;
    bool roll = false, escape = false, fall = false;
    unsigned extra = 0;                  // extraOptions, one bit per rule
    static constexpr const char* dummyNames[]{"HUMAN", "STAND", "CROUCH", "JUMP", "COM", "RECORD", "PLAYBACK"};
    static constexpr const char* guardNames[]{"NONE", "AUTO", "AFTER HIT", "RANDOM"};
    static constexpr const char* stunNames[]{"NORMAL", "OFF", "FIXED"};

    static constexpr uint64_t keep = (uint64_t(1) << 24) - 1;   // what really is buttons
    void put(uint64_t& p2, Action action) const {
        p2 = (p2 & keep) | uint64_t(extra) << 24 | uint64_t(1u | dummy << 1 | guard << 4 | unsigned(super) << 6 | unsigned(custom) << 7 |
                                    unsigned(guardGauge) << 8 | unsigned(action) << 9 | stun << 11 | unsigned(roll) << 13 |
                                    unsigned(escape) << 14 | unsigned(fall) << 15) << 48;
    }
    static TrainingOptions from(uint64_t p2, Action& action) {
        const unsigned v = unsigned(p2 >> 48);
        TrainingOptions o;
        o.dummy = std::min(v >> 1 & 7u, unsigned(Playback));
        o.guard = v >> 4 & 3u;
        o.super = v & 0x40; o.custom = v & 0x80; o.guardGauge = v & 0x100;
        action = Action(v >> 9 & 3u);
        o.stun = std::min(v >> 11 & 3u, unsigned(StunFixed));
        o.roll = v & 0x2000; o.escape = v & 0x4000; o.fall = v & 0x8000;
        o.extra = unsigned(p2 >> 24) & 0x1FFFF;
        return o;
    }
};

class Training {
    static constexpr uint32_t p1 = 0xFF8400, p2 = 0xFF8800;
    static constexpr uint32_t modeCursor = 0xFF4201, guardSwitch = 0xFF7E30, lifeSwitch = 0xFF7E31;
    static constexpr int fullLife = 0x90, floorLife = 0x48;   // below half it stops going down: the combo never ends in a KO
    int startX[2]{}, hurt = 0, rest = 0, lifeBefore = fullLife;
    bool started = false, extraWritten = false;
    // RECORD / PLAYBACK: up to one minute each, with directions stored as forward/back so they work on both sides
    static constexpr size_t recordLimit = 3600;
    using Take = std::vector<uint16_t>;
    std::shared_ptr<const Take> takes[MoreOptions::slots]{};   // shared: REWIND keeps a copy of this for every point
    std::shared_ptr<Take> taking;
    unsigned takingTo = 0;
    void newTake() { taking = std::make_shared<Take>(); takingTo = more.recordTo; }
    size_t replayAt = 0;
    unsigned slot = 0, lastPlay = 0;     // the one that is played
    // DUMMY RESPONSE
    MoreOptions more;
    bool knows = false;                  // the inputs carry these options
    enum class After : uint8_t { Nothing, Hit, Guard, Fall } after_ = After::Nothing;
    int answer = -1;                     // frames since the dummy could move and answers; -1: it does not
    bool lowNow = false, countered = false;
    uint8_t window = 0xFF;
    int hold = 0;
    // RESTART in another place
    int savedX[2]{}, slide = 0, still = 0, slideX = 0;
    unsigned lastDummy = TrainingOptions::Human, dice = 0xACE1;
    bool lucky = false, wasDanger = false;
    static uint64_t flip(uint64_t pad) { return (pad & ~uint64_t(3)) | (pad & 1) << 1 | (pad >> 1 & 1); }

    const Take& played() {
        static const Take none;
        return takes[slot] ? *takes[slot] : none;
    }
    void chooseSlot() {
        replayAt = 0;
        slot = std::min(more.play, MoreOptions::slots - 1);
        if (more.play < MoreOptions::slots) return;
        unsigned full[MoreOptions::slots], n = 0;
        for (unsigned i = 0; i < MoreOptions::slots; ++i) if (takes[i] && !takes[i]->empty()) full[n++] = i;
        dice = dice >> 1 ^ (dice & 1 ? 0xB400u : 0u);
        if (n) slot = full[dice % n];
    }
    // The dummy's answer: its directions, one a frame, and the button that goes with the last one.
    // 1 forward, 2 back, 4 down, 8 up, as in the recordings.
    struct Motion { uint8_t steps[6]; int count; uint16_t button; };
    static Motion motion(unsigned what) {
        constexpr uint8_t F = 1, B = 2, D = 4, U = 8;
        constexpr uint16_t mp = 0x20, hp = 0x40, lk = 0x80, hk = 0x200;
        using M = MoreOptions;
        switch (what) {
        case M::Throw: return {{F}, 1, mp | hp};
        case M::Jump: return {{U}, 1, 0};
        case M::LowKick: return {{D}, 1, lk};
        case M::DragonPunch: return {{F, D, D | F}, 3, hp};
        case M::DragonKick: return {{F, D, D | F}, 3, hk};
        case M::FireballPunch: return {{D, D | F, F}, 3, hp};
        case M::FireballKick: return {{D, D | F, F}, 3, hk};
        case M::BackPunch: return {{D, D | B, B}, 3, hp};
        case M::BackKick: return {{D, D | B, B}, 3, hk};
        case M::SuperPunch: return {{D, D | F, F, D, D | F, F}, 6, hp};
        case M::SuperKick: return {{D, D | F, F, D, D | F, F}, 6, hk};
        default: return {{0}, 1, 0};
        }
    }
    // How far each command of a fighter has got, eight bytes each: +$180 and, those that do not fit, +$300. Nobody knows when
    // the dummy will be able to move, so its motion is done once and kept as it is until then: only the button is missing.
    static constexpr int commandBytes = 0x80 + 0x40;
    static uint32_t command(int i) { return p2 + (i < 0x80 ? 0x180 : 0x280) + uint32_t(i); }
    std::array<uint8_t, commandBytes> commands{};

public:
    const MoreOptions& options() const { return more; }
    size_t recorded() const { return taking ? taking->size() : 0; }
    // The recordings, to keep them: how many runs, and each one's length and keys
    std::vector<uint16_t> pack() const {
        std::vector<uint16_t> out;
        for (const auto& t : takes) {
            const size_t at = out.size();
            out.push_back(0);
            if (t) for (size_t i = 0; i < t->size();) {
                size_t n = i;
                while (n < t->size() && (*t)[n] == (*t)[i]) ++n;
                out.push_back(uint16_t(n - i)); out.push_back((*t)[i]);
                ++out[at];
                i = n;
            }
        }
        return out.size() == MoreOptions::slots ? std::vector<uint16_t>{} : out;
    }
    void unpack(const std::vector<uint16_t>& in) {
        size_t at = 0;
        for (auto& t : takes) {
            if (at >= in.size()) return;
            auto to = std::make_shared<Take>();
            for (size_t runs = in[at++]; runs-- && at + 1 < in.size(); at += 2) to->insert(to->end(), std::min(size_t(in[at]), recordLimit - to->size()), in[at + 1]);
            if (!to->empty()) t = std::move(to);
        }
    }
    bool has(unsigned n) const { return n < MoreOptions::slots ? takes[n] && !takes[n]->empty() : has(0) || has(1) || has(2) || has(3); }
    int damage = 0, combo = 0, best = 0;   // last combo on the dummy, and the one that did the most damage

    static bool active(cps2recomp::Machine& m) {   // Training fight on screen
        return m.Read16(0xFF8000) == 2 && m.Read16(0xFF8004) == 4 && m.Read16(0xFF8008) == 6 && m.Read8(modeCursor) == 4;
    }
    static bool onScreen(cps2recomp::Machine& m) { return m.Read16(0xFF8000) == 2 && m.Read16(0xFF8004) == 4 && m.Read16(0xFF8008) == 6 && m.Read16(0xFF800C) >= 4; }   // a fight, in any mode
    static bool fighting(cps2recomp::Machine& m) { return active(m) && m.Read16(0xFF800C) == 6; }

    // Before the frame: returns the inputs the game receives.
    rhk::net::Pads before(cps2recomp::Machine& m, rhk::net::Pads pads) {
        MoreOptions::Event event;
        knows |= more.receive(pads.p1, event);
        Cheats::apply(m, more);
        TrainingOptions::Action action;
        const bool on = pads.p2 >> 48 & 1;
        const auto o = TrainingOptions::from(pads.p2, action);
        pads.p1 &= TrainingOptions::keep;
        pads.p2 &= TrainingOptions::keep;
        const bool practising = on && m.Read16(0xFF8000) == 2 && m.Read8(modeCursor) == 4;
        if (practising || extraWritten) {
            const unsigned e = practising ? o.extra : 0;
            m.Write8(0xFF43BB, uint8_t(e & 0x3F)); m.Write8(0xFF43BA, uint8_t(e >> 6 & 0x3F)); m.Write8(0xFF43BD, uint8_t(e >> 12 & 0x1F));
            extraWritten = practising;
        }
        if (!on || !active(m)) {
            if (on || started) { m.Write8(guardSwitch, 0); m.Write8(lifeSwitch, 0); }
            started = false;
            keep();
            return pads;
        }
        if (action == TrainingOptions::Title) {          // the game's normal exit: back to the title
            m.Write16(0xFF8004, 0xC); m.Write16(0xFF8008, 0); m.Write16(0xFF800C, 0);
            m.Write8(guardSwitch, 0); m.Write8(lifeSwitch, 0);
            started = false;
            return pads;
        }
        if (action == TrainingOptions::Select) {         // same as what the title writes when TRAINING is chosen
            for (uint32_t a = 0xFF8000; a < 0xFF8012; a += 2) m.Write16(a, 0);
            m.Write8(0xFF8017, 0); m.Write8(0xFF8082, 0); m.Write8(0xFF80A6, 1); m.Write8(0xFF8183, 0);
            m.Write8(0xFF8501, 2); m.Write8(0xFF8900, 1);
            m.Write8(guardSwitch, 0); m.Write8(lifeSwitch, 0);
            started = false;
            return pads;
        }
        if (!started) { started = true; hurt = rest = damage = combo = best = 0; startX[0] = startX[1] = savedX[0] = savedX[1] = slide = 0; lifeBefore = fullLife; after_ = After::Nothing; answer = -1; }
        m.Write8(0xFF4325, o.dummy == TrainingOptions::Com ? 4 : 0);
        m.Write8(0xFF4326, o.super);
        // CUSTOM GAUGE INFINITY: the game's own ($FF4328) ends V-ISM's combo in the next frame, so it is done as in CHEATS.
        m.Write8(0xFF4328, 0);
        if (o.custom) { MoreOptions both; both.custom[0] = both.custom[1] = true; Cheats::apply(m, both); }
        m.Write8(0xFF4329, o.guardGauge);
        m.Write8(0xFF4371, uint8_t(o.stun));
        m.Write8(lifeSwitch, 1);
        m.Write8(guardSwitch, 0);
        if (!fighting(m)) { if (o.dummy != TrainingOptions::Human) pads.p2 = 0; return pads; }

        const int x1 = int16_t(m.Read16(p1 + 0x12)), x2 = int16_t(m.Read16(p2 + 0x12));
        if (!startX[0]) { startX[0] = x1; startX[1] = x2; }
        const bool reacting = m.Read8(p2 + 4) == 2;
        hurt = reacting ? 40 : std::max(0, hurt - 1);
        if (event == MoreOptions::SavePlace) { savedX[0] = x1; savedX[1] = x2; }
        if (action == TrainingOptions::Positions) {
            if (!more.place || (more.place == MoreOptions::Saved && !savedX[0]))
                for (int side = 0; side < 2; ++side) {
                    const uint32_t p = side ? p2 : p1;
                    m.Write16(p + 0x10, 0); m.Write16(p + 0x12, uint16_t(startX[side]));
                }
            else { slide = 120; still = 0; slideX = x2; }
            after_ = After::Nothing; answer = -1;
            damage = combo = 0;
            for (const uint32_t p : {p1, p2}) {           // RESTART: also full life, no stun and no wear
                m.Write16(p + 0x50, fullLife); m.Write16(p + 0x52, fullLife);
                m.Write8(p + 0x2CD, 0); m.Write8(p + 0x24C, 0);
                if (!o.super) m.Write16(p + 0x11E, o.extra >> 4 & 1 ? 0 : m.Read8(p + 0x119) ? 0x30 : 0x90);
            }
            lifeBefore = fullLife; rest = 0; replayAt = 0;
        }
        if (slide) { move(m, x1, x2); return {}; }
        // Roll when falling: the program decides it, with this flag.
        const bool flying = reacting && m.Read8(p2 + 0x30);
        const uint8_t asks = m.Read8(0xFF432D);
        m.Write8(0xFF432D, uint8_t(o.roll && flying ? asks | 4 : asks & ~4));

        if (o.dummy != lastDummy) {
            keep();
            if (o.dummy == TrainingOptions::Record) newTake();
            chooseSlot();
            lastDummy = o.dummy;
        }
        if (more.play != lastPlay) { lastPlay = more.play; chooseSlot(); }
        const bool onLeft = x2 < x1;                      // the dummy faces right
        switch (o.dummy) {
        case TrainingOptions::Human: break;
        case TrainingOptions::Com: pads.p2 = 0; return pads;
        case TrainingOptions::Record:                     // player 1 drives the dummy
            pads.p2 = pads.p1;
            pads.p1 = 0;
            if (taking && takingTo != more.recordTo) keep();
            if (!taking || (action == TrainingOptions::Positions && knows)) newTake();
            else if (taking.use_count() > 1) taking = std::make_shared<Take>(*taking);
            // it starts with the first key: the time it takes to let go of the menu is not part of it
            if (taking->size() < recordLimit && !(knows && taking->empty() && !(pads.p2 & 0x3FF))) taking->push_back(uint16_t(onLeft ? pads.p2 : flip(pads.p2)));
            return pads;
        case TrainingOptions::Playback:
            pads.p2 = 0;
            if (!played().empty()) {
                const auto keys = played()[std::min(replayAt, played().size() - 1)];
                pads.p2 = onLeft ? keys : flip(keys);
                if (++replayAt >= played().size()) chooseSlot();
            }
            return pads;
        default:
            pads.p2 = o.dummy == TrainingOptions::Crouch ? cps2recomp::kDown : o.dummy == TrainingOptions::Jump ? cps2recomp::kUp : 0;
        }
        if (respond(m, reacting, onLeft, pads.p2)) return pads;
        // Throw escape and air recovery: presses the buttons for the dummy, at the right time.
        const bool tap = ++replayAt & 2;
        if (o.escape && m.Read8(p2 + 4) == 6) { pads.p2 = tap ? cps2recomp::kRight | 0x60 : cps2recomp::kRight; return pads; }
        if (o.fall && flying) { pads.p2 = tap ? cps2recomp::kRight | 0x30 : cps2recomp::kRight; return pads; }   // with a direction it can be done from lower down
        if (o.dummy == TrainingOptions::Human) return pads;

        const bool danger = [&] {
            if (reacting || m.Read8(p1 + 0xA8)) return true;
            for (uint32_t shot = FrameMeter::firstObject; shot < FrameMeter::lastObject; shot += 0x100) if (FrameMeter::projectile(m, shot)) return true;
            return false;
        }();
        if (danger && !wasDanger) {
            dice = dice >> 1 ^ (dice & 1 ? 0xB400u : 0u);
            lucky = (dice ^ m.Read8(0xFF80AF)) & 1;
            lowNow = more.height == MoreOptions::Low || (more.height == MoreOptions::RandomHeight && (dice >> 3 ^ m.Read8(0xFF80AF)) & 1);
        }
        wasDanger = danger;
        if (o.guard == TrainingOptions::Auto || (o.guard == TrainingOptions::AfterHit && hurt) || (o.guard == TrainingOptions::Random && lucky)) {
            m.Write8(guardSwitch, more.height == MoreOptions::AnyHeight);
            if (danger || o.dummy == TrainingOptions::Crouch) {   // standing, back only if attacked: otherwise it would walk
                pads.p2 &= ~uint64_t(cps2recomp::kUp);
                pads.p2 |= x2 >= x1 ? cps2recomp::kRight : cps2recomp::kLeft;
                if (danger && more.height) pads.p2 = (pads.p2 & ~uint64_t(cps2recomp::kDown)) | (lowNow ? cps2recomp::kDown : 0);
            }
        }
        else if (more.counter && !reacting && !m.Read8(p2 + 4) && !m.Read8(p2 + 0xA8)) {   // COUNTER HIT: as if it were attacking
            // +$C6 is negative once an attack is past its active frames, and while standing.
            window = m.Read8(p2 + 0xC6);
            // The next drawing of its animation would bring that value back in the middle of the frame:
            // it is held while player 1 attacks, and a second more for the projectiles.
            if (m.Read8(p1 + 0xA8)) hold = 60; else if (hold) hold--;
            const int left = m.Read8(p2 + 0x33);
            if (hold && left && left < 5) m.Write8(p2 + 0x33, 5);
            m.Write8(p2 + 0xA8, 1);
            m.Write8(p2 + 0xC6, 0);
            countered = true;
        }
        return pads;
    }
    void keep() {   // what was being recorded stays in its slot
        if (taking && !taking->empty()) takes[takingTo] = taking;
        taking.reset();
    }

private:
    // DUMMY RESPONSE: true if the dummy is answering, and with what.
    bool respond(cps2recomp::Machine& m, bool reacting, bool onLeft, uint64_t& keys) {
        if (!more.reversal) { after_ = After::Nothing; answer = -1; return false; }
        const auto send = [&](uint64_t k) { keys = onLeft ? k : flip(k); };
        if (reacting) {
            const uint8_t step = m.Read8(p2 + 6), what = m.Read8(p2 + 7);
            if (step >= 6) after_ = After::Fall;
            else if (!step && !what) after_ = m.Read8(p2 + 0x82) ? After::Guard : After::Hit;
            else if (step == 4 && !what && after_ != After::Fall) after_ = After::Guard;
            answer = -1;
            // Guarding, it goes on holding back until nothing is stopped.
            if (!wanted() || more.reversal == MoreOptions::Recording || (after_ == After::Guard && (m.Read8(p2 + 0x5E) || step == 4))) { ahead = 0; return false; }
            prepare(m, send);
            return true;
        }
        if (after_ != After::Nothing) {
            const bool now = m.Read8(p2 + 4) == 0 && wanted();
            after_ = After::Nothing;
            if (now) { answer = 0; if (more.reversal == MoreOptions::Recording) { chooseSlot(); ahead = 0; } }
        }
        if (answer < 0) { ahead = 0; return false; }
        if (more.reversal == MoreOptions::Recording) {
            if (replayAt >= played().size()) { answer = -1; return false; }
            send(played()[replayAt++]);
            return true;
        }
        const auto what = motion(more.reversal);
        if (ahead < what.count - 1 + (what.count > 1)) { prepare(m, send); return true; }   // it was free too soon: the rest, now
        if (!answer && what.count > 1) thaw(m);
        send(answer < 3 ? what.steps[what.count - 1] | what.button : 0);
        if (++answer >= 6) answer = -1;
        return true;
    }
    bool wanted() const { return after_ == After::Fall ? more.onWakeUp : after_ == After::Guard ? more.onGuard : after_ == After::Hit && more.onHit; }
    template <class Send> void prepare(cps2recomp::Machine& m, const Send& send) {
        const auto what = motion(more.reversal);
        if (what.count == 1) return send(0);
        if (!ahead) for (int i = 0; i < commandBytes; ++i) m.Write8(command(i), 0);   // nothing half done from before
        if (ahead < what.count) return send(what.steps[ahead++]);
        if (ahead == what.count) { for (int i = 0; i < commandBytes; ++i) commands[size_t(i)] = m.Read8(command(i)); ++ahead; }
        thaw(m);
        send(what.steps[what.count - 1]);
    }
    void thaw(cps2recomp::Machine& m) const { if (ahead > motion(more.reversal).count) for (int i = 0; i < commandBytes; ++i) m.Write8(command(i), commands[size_t(i)]); }
    int ahead = 0;                       // how much of the motion is done; one more: and kept
    // RESTART AT: a few steps a frame, for the camera to follow. The dummy ends against the wall, or both where they were saved.
    void move(cps2recomp::Machine& m, int x1, int x2) {
        constexpr int stride = 12, apart = 64;
        const auto put = [&](uint32_t p, int x) { m.Write16(p + 0x10, 0); m.Write16(p + 0x12, uint16_t(x)); };
        --slide;
        if (more.place == MoreOptions::Saved) {
            const auto toward = [=](int from, int to) { return from + std::clamp(to - from, -stride, stride); };
            if (x1 == savedX[0] && x2 == savedX[1]) { slide = 0; return; }
            put(p1, toward(x1, savedX[0])); put(p2, toward(x2, savedX[1]));
            return;
        }
        const int way = more.place == MoreOptions::LeftCorner ? -1 : 1;
        still = std::abs(x2 - slideX) < 2 ? still + 1 : 0;   // the stage does not let it go further
        slideX = x2;
        if (still > 6) { slide = 0; put(p1, x2 - way * apart); return; }
        put(p2, x2 + way * stride);
        put(p1, x2 - way * (apart - stride));
    }

public:

    // After the frame: counts the damage and refills life once the combo has ended.
    void after(cps2recomp::Machine& m) {
        if (countered && m.Read8(p2 + 4) != 2 && m.Read8(p2 + 0xA8) == 1) {
            m.Write8(p2 + 0xA8, 0);
            if (!m.Read8(p2 + 0xC6)) m.Write8(p2 + 0xC6, window);
        }
        countered = false;
        if (!started || !fighting(m)) return;
        const int life = int16_t(m.Read16(p2 + 0x50));
        const bool reacting = m.Read8(p2 + 4) == 2 || m.Read8(p2 + 4) == 6;
        const int hits = m.Read8(p2 + 0x5F);
        if (life < lifeBefore) {
            if (!rest) { damage = 0; combo = 0; }
            damage += lifeBefore - life;
            best = std::max(best, damage);
            rest = 60;
        }
        if (rest) combo = std::max(combo, hits);
        if (rest && !reacting) --rest;
        const auto refill = [&m](uint32_t p, int value) { m.Write16(p + 0x50, uint16_t(value)); m.Write16(p + 0x52, uint16_t(value)); };
        if (!rest && life < fullLife) refill(p2, fullLife);
        else if (life < floorLife) refill(p2, floorLife);
        lifeBefore = int16_t(m.Read16(p2 + 0x50));
        if (int16_t(m.Read16(p1 + 0x50)) < fullLife && m.Read8(p1 + 4) != 2) refill(p1, fullLife);
        else if (int16_t(m.Read16(p1 + 0x50)) < floorLife) refill(p1, floorLife);
    }
};
}
