// The closing message of the endings: THANK YOU for playing.
//
// Every ending finishes with an illustration on top and an empty band below, where the credits go by. When the last names
// have left the band, the message comes in there. It is written with the game's own alphabets (the wide capitals, at double
// size, and the credits' letters) and in the board's 16 levels of colour.
// Picture and message then fade out together. On the board, the scene is taken apart in view: for a few frames there are
// loose pieces of the stage, or half of the picture is already gone.
// It is only drawn on the finished picture: the game's state is not touched.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>
#include "native_game.h"

namespace hypersfa {

class ClosingMessage {
public:
    void draw(const alpha::NativeGame& game, cps2recomp::Machine& m, uint64_t frame, std::vector<uint32_t>& picture, int width, int height) {
        const bool ending = m.Read16(0xFF8000) == 2 && m.Read16(0xFF8004) == 0x0A;
        const bool leaving = stage == Stage::Leaving && frame >= start && frame - start < fadeOut + 1;   // up to the GAME OVER screen
        if ((!ending && !leaving) || height < bottom || picture.size() < size_t(width) * height) { stage = Stage::Waiting; start = 0; return; }
        if (frame < start) { stage = Stage::Waiting; start = 0; }       // it went back in a replay
        const auto plain = [&](int from, int to, uint32_t color) {
            return std::all_of(picture.begin() + from * width, picture.begin() + to * width, [&](uint32_t c) { return (c & 0xFFFFFF) == color; });
        };
        if (stage == Stage::Waiting) {
            if (!closing(m) || !plain(top, bottom, band)) return;
            stage = Stage::Shown;
            start = frame;
        }
        if (stage == Stage::Shown && (m.Read16(0xFF8008) != 2 || !closing(m) || !plain(top, bottom, band) || plain(0, top, 0))) {
            stage = Stage::Leaving;
            start = frame;
        }
        if (stage == Stage::Leaving) {                                  // the last good picture, on its way to black
            const int left = fadeOut - 1 - int(std::min<uint64_t>(fadeOut - 1, frame - start));
            if (last.size() != picture.size()) { std::fill(picture.begin(), picture.end(), 0xFF000000u); return; }
            for (size_t i = 0; i < picture.size(); ++i) picture[i] = mix(0, last[i], left, fadeOut, 1);
            return;
        }
        if (dots.empty()) write(game.data().rom.graphics);
        const int in = int(std::min<uint64_t>(fadeIn, frame - start + 1));
        for (const auto& d : dots) picture[size_t(d.y) * width + width / 2 + d.x] = mix(band, colors[d.color], in, fadeIn);
        last = picture;
    }

    // For the rewind: where it is. The rest is worked out again.
    struct State { int stage; uint64_t start; };
    State state() const { return {int(stage), start}; }
    void state(const State& s) { stage = Stage(s.stage); start = s.start; }

private:
    struct Dot { int16_t x, y; uint8_t color; };                        // x from the middle of the picture
    static constexpr int top = 128, bottom = 224, fadeIn = 16, fadeOut = 6;
    static constexpr uint32_t band = 0x111144;                          // blue, green, red, as in the picture
    static constexpr uint32_t wideLetters = 0x6915A, creditsLetters = 0x69080;   // tiles of A and of character 0
    // outline; eight steps of gold; three steps for each of the two lines below
    static constexpr uint32_t colors[]{0x000000, 0xFFFFFF, 0xBBFFFF, 0x77EEFF, 0x44DDFF, 0x11BBFF, 0x0099FF, 0x0066EE, 0x0044DD,
                                       0x00EEFF, 0x00BBFF, 0x0077FF, 0xBBFFCC, 0x77DD77, 0x449922};
    std::vector<Dot> dots;
    enum class Stage { Waiting, Shown, Leaving } stage = Stage::Waiting;
    uint64_t start = 0;
    std::vector<uint32_t> last;

    static uint32_t mix(uint32_t from, uint32_t to, int part, int whole, int step = 17) {   // 17: the board's levels
        uint32_t out = 0xFF000000;
        for (int k = 0; k < 24; k += 8) {
            const int a = from >> k & 255, b = to >> k & 255;
            out |= uint32_t((a + (b - a) * part / whole + step / 2) / step * step) << k;
        }
        return out;
    }

    // Is the ending in its last picture? The script of the ending ($FF0034: the next command) has no more texts, stages,
    // actors nor illustrations ahead. Words: delay, command, arguments; the command's last digit is how many of them.
    static bool closing(cps2recomp::Machine& m) {
        uint32_t at = uint32_t(m.Read16(0xFF0036) << 16 | m.Read16(0xFF0034)) & 0xFFFFFF;
        if (at < 0x400000 || at & 1) return false;
        for (int n = 0; n < 12 && at < 0xF00000; ++n) {
            const unsigned command = m.Read16(at + 2);
            if (!command) return true;
            if ((command & 0xFF) == 0x34 || (command & 0xFF) == 0x05 || command == 0x0904 || command == 0x0401 || command == 0x1401 || command == 0xF501) return false;
            at += 4 + 2 * (command & 15);
        }
        return false;
    }

    using Rows = std::vector<std::vector<uint8_t>>;
    static Rows letter(const std::vector<uint8_t>& graphics, uint32_t tile) {   // 16 x 16; colour 15 is the transparent one
        Rows out(16, std::vector<uint8_t>(16));
        for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x) {
            const uint8_t* p = graphics.data() + tile * 128 + y * 8 + (x >> 3) * 4;
            out[y][x] = !((p[0] & p[1] & p[2] & p[3]) >> (7 - (x & 7)) & 1);
        }
        return out;
    }
    static Rows doubled(const Rows& in) {                               // with the corners rounded (Scale2x)
        const int h = int(in.size()), w = int(in[0].size());
        const auto dot = [&](int y, int x) { return y >= 0 && y < h && x >= 0 && x < w && in[y][x]; };
        Rows out(2 * h, std::vector<uint8_t>(2 * w));
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const bool here = dot(y, x), up = dot(y - 1, x), down = dot(y + 1, x), left = dot(y, x - 1), right = dot(y, x + 1);
            const bool plain = up == down || left == right;
            out[2 * y][2 * x] = !plain && left == up ? up : here;
            out[2 * y][2 * x + 1] = !plain && right == up ? up : here;
            out[2 * y + 1][2 * x] = !plain && left == down ? down : here;
            out[2 * y + 1][2 * x + 1] = !plain && right == down ? down : here;
        }
        return out;
    }
    void write(const std::vector<uint8_t>& graphics) {
        struct Line { const char* text; int y; };
        static constexpr Line lines[]{{"THANK YOU", 136}, {"for playing HYPER SFA MAX!", 174}, {"See you in the next fight!", 192}};
        std::vector<int8_t> area(512 * 224, -1);
        for (int n = 0; n < 3; ++n) {
            Rows rows(16);
            for (const char* c = lines[n].text; *c; ++c) {
                Rows glyph(16, std::vector<uint8_t>(n ? 8 : 10));
                if (*c != ' ') glyph = letter(graphics, n ? creditsLetters + uint8_t(*c) : wideLetters + uint8_t(*c - 'A'));
                if (*c != ' ' && n) for (auto& r : glyph) r.resize(8);
                if (*c != ' ' && !n) {                                  // the capitals, one dot apart
                    int from = 16, to = 0;
                    for (const auto& r : glyph) for (int x = 0; x < 16; ++x) if (r[x]) { from = std::min(from, x); to = std::max(to, x + 1); }
                    for (auto& r : glyph) { r = {r.begin() + std::min(from, to), r.begin() + to}; r.push_back(0); }
                }
                for (int y = 0; y < 16; ++y) rows[y].insert(rows[y].end(), glyph[y].begin(), glyph[y].end());
            }
            if (!n) rows = doubled(rows);
            const int w = int(rows[0].size()), left = 256 - w / 2;
            int first = 99, last = -1;
            for (int y = 0; y < int(rows.size()); ++y) for (int x = 0; x < w; ++x) if (rows[y][x]) { first = std::min(first, y); last = y; }
            const auto each = [&](auto&& f) { for (int y = first; y <= last; ++y) for (int x = 0; x < w; ++x) if (rows[y][x]) f(left + x, lines[n].y + y, y); };
            each([&](int x, int y, int) {                               // outline and shadow; the small letters, only shadow
                if (n) area[(y + 1) * 512 + x + 1] = 0;
                else for (int dy = -1; dy < 4; ++dy) for (int dx = -1; dx < 4; ++dx) area[(y + dy) * 512 + x + dx] = 0;
            });
            const int steps = n ? 3 : 8, base = n ? 6 + 3 * n : 1;
            each([&](int x, int y, int row) { area[y * 512 + x] = int8_t(base + (row - first) * steps / (last - first + 1)); });
        }
        for (int i = 0; i < int(area.size()); ++i) if (area[i] >= 0) dots.push_back({int16_t(i % 512 - 256), int16_t(i / 512), uint8_t(area[i])});
    }
};

}
