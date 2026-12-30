// REPLAYS: a fight in a file. It has the state of the game when the fight is about to begin, and what was pressed from there
// on: the game repeats itself exactly, so it is opened at once and what is seen is what happened.
//
// The file: "HSFAFGT1", the header (length u32, its CRC-32 u32, and what the list shows), and two packed blocks, the state and
// the inputs (length u32, packed length u32, CRC-32 u32, deflate data).
// replays\recent has the ones that are kept by themselves; replays, the ones the player has chosen to save.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>
#include "bundle.h"
#include "native_game.h"

namespace hypersfa {

struct ReplayFrame { uint64_t p1, p2; uint8_t flags; };   // flags: 1 = 16:9

// Deflate with the fixed codes and a short search: a state of 1.7 MB is left in about 70 KB. Inflate reads it back.
class Deflate {
public:
    static std::vector<uint8_t> run(const std::vector<uint8_t>& in) {
        Deflate it;
        it.put(1, 1); it.put(1, 2);
        std::vector<int32_t> head(1 << 15, -1), before(in.size(), -1);
        const auto hash = [&](size_t i) { return ((in[i] << 16 | in[i + 1] << 8 | in[i + 2]) * 2654435761u) >> 17; };
        const auto keep = [&](size_t i) { if (i + 2 < in.size()) { auto& h = head[hash(i)]; before[i] = h; h = int32_t(i); } };
        for (size_t i = 0; i < in.size();) {
            size_t best = 0, from = 0;
            if (i + 2 < in.size()) {
                const size_t most = std::min<size_t>(258, in.size() - i);
                int32_t at = head[hash(i)];
                for (int tries = 0; at >= 0 && i - size_t(at) <= 32768 && tries < 24 && best < most; ++tries, at = before[size_t(at)]) {
                    size_t n = 0;
                    while (n < most && in[size_t(at) + n] == in[i + n]) ++n;
                    if (n > best) { best = n; from = i - size_t(at); }
                }
            }
            if (best < 4) { it.literal(in[i]); keep(i++); continue; }
            it.copy(unsigned(best), unsigned(from));
            for (size_t n = 0; n < best; ++n) keep(i++);
        }
        it.literal(256);
        if (it.held) it.out.push_back(uint8_t(it.hold));
        return std::move(it.out);
    }
private:
    void put(unsigned v, unsigned n) { hold |= uint64_t(v) << held; held += n; while (held >= 8) { out.push_back(uint8_t(hold)); hold >>= 8; held -= 8; } }
    void code(unsigned v, unsigned n) { unsigned r = 0; for (unsigned i = 0; i < n; ++i) r |= (v >> i & 1) << (n - 1 - i); put(r, n); }
    void literal(unsigned s) {
        if (s < 144) code(0x30 + s, 8); else if (s < 256) code(0x190 + s - 144, 9); else if (s < 280) code(s - 256, 7); else code(0xC0 + s - 280, 8);
    }
    void copy(unsigned length, unsigned back) {
        static constexpr uint16_t lengths[29]{3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static constexpr uint16_t backs[30]{1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        const unsigned a = unsigned(std::upper_bound(lengths, lengths + 29, length) - lengths) - 1, b = unsigned(std::upper_bound(backs, backs + 30, back) - backs) - 1;
        literal(257 + a);
        put(length - lengths[a], a < 8 || a == 28 ? 0 : (a - 4) / 4);
        code(b, 5);
        put(back - backs[b], b < 4 ? 0 : (b - 2) / 2);
    }
    std::vector<uint8_t> out;
    uint64_t hold = 0;
    unsigned held = 0;
};

struct FightReplay {
    // Goes up when a new version of the program no longer repeats the fights of the one before.
    static constexpr uint32_t version = 1;
    std::string names[2], styles[2], when;   // when: 20261229_160112
    uint8_t winner = 0, humans = 1, arcade = 1;   // winner: 0 nobody, 1 or 2; humans: bit 0 the 1P, bit 1 the 2P
    uint32_t length = 0, rules = 0;          // length: of the fight, in frames
    std::array<int32_t, 4> themes{};
    std::array<int32_t, 3> scene{};
    std::vector<uint16_t> takes;             // Training's recordings
    std::vector<uint8_t> state, drawing;     // the game's, and what the drawing keeps
    std::vector<ReplayFrame> frames;

    void keep(const alpha::NativeGame& game) {
        alpha::NativeGame::Snapshot s;
        game.snapshot(s);
        state = std::move(s.bytes);
        const Rest rest{s.settings, s.hyper, s.ready, s.arena, s.request, s.exit};
        const auto* p = reinterpret_cast<const uint8_t*>(&rest);
        state.insert(state.end(), p, p + sizeof rest);
    }
    void restore(alpha::NativeGame& game) const {
        Rest rest;
        if (state.size() < sizeof rest) throw std::runtime_error("NO STATE");
        std::memcpy(&rest, state.data() + state.size() - sizeof rest, sizeof rest);
        alpha::NativeGame::Snapshot s;
        s.bytes.assign(state.begin(), state.end() - ptrdiff_t(sizeof rest));
        s.settings = rest.settings; s.hyper = rest.hyper; s.ready = rest.ready; s.arena = rest.arena; s.request = rest.request; s.exit = rest.exit;
        game.restore(s);
    }
    std::string title() const { return names[0] + " VS " + names[1]; }

    void write(const std::filesystem::path& file) const {
        Bytes h;
        h.number(version, 4); h.number(uint32_t(sizeof(Rest)), 4);
        for (const auto* t : {&when, &names[0], &names[1], &styles[0], &styles[1]}) h.text(*t);
        h.number(winner, 1); h.number(humans, 1); h.number(arcade, 1); h.number(length, 4); h.number(rules, 4);
        for (const auto t : themes) h.number(uint32_t(t), 4);
        for (const auto t : scene) h.number(uint32_t(t), 4);
        h.number(takes.size(), 4);
        for (const auto t : takes) h.number(t, 2);
        h.number(drawing.size(), 4);
        h.all.insert(h.all.end(), drawing.begin(), drawing.end());
        Bytes inputs;
        for (const auto& f : frames) { inputs.number(f.p1, 8); inputs.number(f.p2, 8); inputs.number(f.flags, 1); }
        Bytes out;
        out.all.assign(magic, magic + 8);
        out.number(h.all.size(), 4); out.number(crc32(h.all.data(), h.all.size()), 4);
        out.all.insert(out.all.end(), h.all.begin(), h.all.end());
        out.block(state); out.block(inputs.all);
        std::filesystem::create_directories(file.parent_path());
        auto part = file;
        part += ".part";
        {
            std::ofstream f(part, std::ios::binary | std::ios::trunc);
            f.write(reinterpret_cast<const char*>(out.all.data()), std::streamsize(out.all.size()));
            if (!f) throw std::runtime_error("NO ROOM ON THE DISK");
        }
        std::filesystem::rename(part, file);
    }
    static bool is(const std::filesystem::path& file) {
        char m[8]{};
        std::ifstream f(file, std::ios::binary);
        return f.read(m, 8) && std::equal(m, m + 8, magic);
    }
    // full: with the state and the inputs; otherwise only what the list shows
    static FightReplay read(const std::filesystem::path& file, bool full) {
        std::ifstream f(file, std::ios::binary);
        const auto take = [&](size_t n) {
            std::vector<uint8_t> v(n);
            if (n > (64u << 20) || !f.read(reinterpret_cast<char*>(v.data()), std::streamsize(n))) throw std::runtime_error("THE FILE IS CUT SHORT");
            return v;
        };
        const auto four = [&] { const auto v = take(4); return uint32_t(v[0] | v[1] << 8 | v[2] << 16) | uint32_t(v[3]) << 24; };
        if (const auto m = take(8); !std::equal(m.begin(), m.end(), magic)) throw std::runtime_error("NOT A FIGHT OF THIS GAME");
        const uint32_t n = four(), check = four();
        Bytes h{take(n)};
        if (crc32(h.all.data(), n) != check) throw std::runtime_error("THE FILE IS DAMAGED");
        FightReplay r;
        if (h.read(4) != version || h.read(4) != sizeof(Rest)) throw std::runtime_error("FROM ANOTHER VERSION OF THE GAME");
        for (auto* t : {&r.when, &r.names[0], &r.names[1], &r.styles[0], &r.styles[1]}) *t = h.readText();
        r.winner = uint8_t(h.read(1)); r.humans = uint8_t(h.read(1)); r.arcade = uint8_t(h.read(1)); r.length = uint32_t(h.read(4)); r.rules = uint32_t(h.read(4));
        for (auto& t : r.themes) t = int32_t(uint32_t(h.read(4)));
        for (auto& t : r.scene) t = int32_t(uint32_t(h.read(4)));
        if (!full) return r;
        const size_t takes = size_t(h.read(4));
        if (takes > 32768) throw std::runtime_error("THE FILE IS DAMAGED");
        for (size_t i = 0; i < takes; ++i) r.takes.push_back(uint16_t(h.read(2)));
        r.drawing = h.piece(size_t(h.read(4)));
        const auto block = [&] {
            const uint32_t size = four(), packed = four(), sum = four();
            if (size > (64u << 20)) throw std::runtime_error("THE FILE IS DAMAGED");
            auto v = Inflate::run(take(packed), size);
            if (crc32(v.data(), v.size()) != sum) throw std::runtime_error("THE FILE IS DAMAGED");
            return v;
        };
        r.state = block();
        Bytes inputs{block()};
        while (inputs.at + 17 <= inputs.all.size()) { ReplayFrame x{}; x.p1 = inputs.read(8); x.p2 = inputs.read(8); x.flags = uint8_t(inputs.read(1)); r.frames.push_back(x); }
        return r;
    }

private:
    static constexpr char magic[]{'H', 'S', 'F', 'A', 'F', 'G', 'T', '1'};
    struct Rest { decltype(alpha::NativeGame::Snapshot::settings) settings; decltype(alpha::NativeGame::Snapshot::hyper) hyper; uint8_t ready, arena, request, exit; };
    static_assert(std::is_trivially_copyable_v<Rest>);
    struct Bytes {
        std::vector<uint8_t> all;
        size_t at = 0;
        void number(uint64_t v, int n) { for (int i = 0; i < n; ++i) all.push_back(uint8_t(v >> (8 * i))); }
        void text(const std::string& s) { number(std::min<size_t>(s.size(), 60), 1); all.insert(all.end(), s.begin(), s.begin() + ptrdiff_t(std::min<size_t>(s.size(), 60))); }
        void block(const std::vector<uint8_t>& v) {
            const auto packed = Deflate::run(v);
            number(v.size(), 4); number(packed.size(), 4); number(crc32(v.data(), v.size()), 4);
            all.insert(all.end(), packed.begin(), packed.end());
        }
        std::vector<uint8_t> piece(size_t n) {
            if (n > all.size() - at) throw std::runtime_error("THE FILE IS DAMAGED");
            at += n;
            return {all.begin() + ptrdiff_t(at - n), all.begin() + ptrdiff_t(at)};
        }
        uint64_t read(int n) { const auto v = piece(size_t(n)); uint64_t x = 0; for (int i = 0; i < n; ++i) x |= uint64_t(v[size_t(i)]) << (8 * i); return x; }
        std::string readText() { const auto v = piece(size_t(read(1))); return {v.begin(), v.end()}; }
    };
};

// The fights there are, the newest first.
class FightList {
public:
    enum Keep : unsigned { None, Recent, All, ways };
    static constexpr const char* names[]{"OFF", "THE LAST 50", "ALL"};
    static constexpr size_t recent = 50;
    struct Item { std::filesystem::path file; FightReplay about; bool saved; };
    std::vector<Item> items;

    static std::filesystem::path recentFolder(const std::filesystem::path& folder) { return folder / "recent"; }
    void look(const std::filesystem::path& folder) {
        namespace fs = std::filesystem;
        items.clear();
        for (const bool saved : {true, false}) {
            std::error_code e;
            for (fs::directory_iterator it(saved ? folder : recentFolder(folder), e), end; !e && it != end; it.increment(e)) {
                if (it->path().extension() != ".hrep" || !FightReplay::is(it->path())) continue;
                try { items.push_back({it->path(), FightReplay::read(it->path(), false), saved}); } catch (const std::exception&) {}   // of another version, or damaged
            }
        }
        std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.about.when > b.about.when; });
    }
    static void trim(const std::filesystem::path& folder) {   // only the last ones stay
        namespace fs = std::filesystem;
        std::vector<fs::path> all;
        std::error_code e;
        for (fs::directory_iterator it(recentFolder(folder), e), end; !e && it != end; it.increment(e)) if (it->path().extension() == ".hrep") all.push_back(it->path());
        std::sort(all.begin(), all.end());                   // their names begin with the date
        for (size_t i = 0; i + recent < all.size(); ++i) fs::remove(all[i], e);
    }
};

} // namespace hypersfa
