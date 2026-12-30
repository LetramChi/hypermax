// SIDE PANELS: what the port shows at the sides of the 4:3 picture, where the window has nothing: a card for each player with
// the fights won, the character and its style, the last combo and the input history. As in the author's other ports.
// It only reads the game's memory. The game, its screenshots and the replays do not contain it.
#pragma once
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <string>
#include <vector>
#include "cheats.h"
#include "pixel_font.h"

namespace hypersfa {

// What is known of the fight, frame by frame. It goes in the rewind's points, so that it goes back with the game.
class SideInfo {
public:
    static constexpr size_t kept = 24;
    struct Input { uint16_t keys; uint16_t frames; };
    struct Side {
        std::deque<Input> inputs;        // the newest first; none until this player touches something
        std::string name, style;
        int wins = 0, hits = 0, damage = 0, rest = 0;
        bool showsCombo = false;
    };
    std::array<Side, 2> sides;
    bool live = false, counts = true;    // a fight on the screen; it is not Training, where nobody wins

    // Before the frame: the life there is, once the cheats and Training have written theirs.
    void before(cps2recomp::Machine& m) { for (int i = 0; i < 4; ++i) life[i] = lifeOf(m, fighters[i]); }

    // After the frame, and before Training refills the life; keys: what the game has received.
    void after(cps2recomp::Machine& m, uint64_t p1, uint64_t p2) {
        const uint64_t fed[]{p1, p2};
        for (int s = 0; s < 2; ++s) press(sides[s], uint16_t(fed[s] & 0x7FF));
        const bool playing = m.Read16(0xFF8000) == 2, match = playing && m.Read16(0xFF8004) == 4;
        const unsigned phase = m.Read16(0xFF8008), sub = m.Read16(0xFF800C);
        if (!playing) {
            for (auto& s : sides) { s.name.clear(); s.style.clear(); s.wins = 0; forgetCombo(s); }
            live = false;
            lastPhase = 0;
            return;
        }
        const bool fight = match && phase == 6;
        counts = m.Read8(0xFF4201) != 4;
        if (fight && !live) for (auto& s : sides) { s.inputs.clear(); forgetCombo(s); }
        if (fight && sub <= 2) for (auto& s : sides) forgetCombo(s);   // each round
        live = fight;
        if (fight) {
            const bool pair = !m.Read8(fighters[1] + 1) && m.Read8(fighters[2] + 1);   // Juni and Juli, together
            for (int s = 0; s < 2; ++s) {
                sides[s].name = pair && s ? "JUNI+JULI" : nameOf(m, fighters[s]);
                sides[s].style = pair && s ? "" : styleOf(m, fighters[s]);
            }
            if (sub == 6) { combo(m, sides[0], 1, 3); combo(m, sides[1], 0, 0); }
        } else if (match && phase == 8 && lastPhase == 6 && counts) {   // the match is over: whoever is standing has won it
            const int one = lifeOf(m, fighters[0]), two = std::max({lifeOf(m, fighters[1]), lifeOf(m, fighters[2]), lifeOf(m, fighters[3])});
            if (one != two) ++sides[one > two ? 0 : 1].wins;
        }
        lastPhase = match ? phase : 0;
    }

private:
    static constexpr uint32_t fighters[]{0xFF8400, 0xFF8800, 0xFF8C00, 0xFF9000};   // the last two, the rivals who come together
    int life[4]{};
    unsigned lastPhase = 0;

    static int lifeOf(cps2recomp::Machine& m, uint32_t p) { return m.Read8(p + 1) ? int(int16_t(m.Read16(p + 0x50))) : -1; }
    static void forgetCombo(Side& s) { s.hits = s.damage = s.rest = 0; s.showsCombo = false; }
    static void press(Side& s, uint16_t keys) {
        if (s.inputs.empty() && !keys) return;
        if (!s.inputs.empty() && s.inputs.front().keys == keys) { if (s.inputs.front().frames < 999) ++s.inputs.front().frames; return; }
        s.inputs.push_front({keys, 1});
        if (s.inputs.size() > kept) s.inputs.pop_back();
    }
    void combo(cps2recomp::Machine& m, Side& s, int first, int last) {
        int lost = 0, hits = 0;
        bool reacting = false;
        for (int i = first; i <= last; ++i) {
            const uint32_t p = fighters[i];
            if (!m.Read8(p + 1)) continue;
            if (const int now = lifeOf(m, p); life[i] > now) lost += life[i] - std::max(now, 0);
            hits = std::max(hits, int(m.Read8(p + 0x5F)));
            reacting |= m.Read8(p + 4) == 2 || m.Read8(p + 4) == 6;
        }
        if (lost) {
            if (!s.rest) s.hits = s.damage = 0;
            s.damage += lost;
            s.rest = 60;
            s.showsCombo = true;
        }
        if (s.rest) s.hits = std::max({s.hits, hits, 1});
        if (s.rest && !reacting) --s.rest;
    }
    static std::string nameOf(cps2recomp::Machine& m, uint32_t p) {
        const unsigned version = m.Read8(p + 0x103);
        for (const auto& r : rivals) if (r.id == version) return r.name;
        const unsigned id = Cheats::character(m, version);
        for (const auto& r : rivals) if (r.id == id) return r.name;
        return "";
    }
    // $30-$3F are the Alpha versions, $40-$5F Alpha 2's, from $60 on Alpha 2 Gold's. The rest have an ism (+$133) and a mode.
    static std::string styleOf(cps2recomp::Machine& m, uint32_t p) {
        const unsigned version = m.Read8(p + 0x103), ism = m.Read8(p + 0x133);
        if (version >= 0x60) return "ALPHA 2 GOLD";
        if (version >= 0x40) return "ALPHA 2";
        if (version >= 0x30) return "ALPHA";
        if (m.Read8(p + 0x15F)) return "CLASSIC";
        const char* name = ism == 0xFF ? "X-ISM" : ism == 1 ? "V-ISM" : "A-ISM";
        return (m.Read8(p + 0x15B) ? "MAZI " : m.Read8(p + 0x130) ? "SAIKYO " : "") + std::string(name);
    }
};

class SidePanels {
public:
    enum Kind : unsigned { None, BuiltIn, Png, kinds };
    enum Inputs : unsigned { Off, AtTheSides, Always, places };
    static constexpr const char* names[]{"NONE", "BUILT IN", "PNG"};
    static constexpr const char* inputNames[]{"OFF", "AT THE SIDES", "ALWAYS"};
    struct Options { unsigned kind, inputs; bool players, fighters; };

    // overlays\hypermax.png or, without it, the first .png in that folder.
    bool load(const std::filesystem::path& folder) {
        namespace fs = std::filesystem;
        std::error_code e;
        fs::path found = folder / "hypermax.png";
        if (!fs::exists(found, e)) {
            found.clear();
            for (fs::directory_iterator it(folder, e), end; !e && it != end; it.increment(e)) {
                auto type = it->path().extension().string();
                for (char& c : type) c = char(std::tolower((unsigned char)c));
                if (type == ".png" && (found.empty() || it->path() < found)) found = it->path();
            }
        }
        const auto when = found.empty() ? fs::file_time_type{} : fs::last_write_time(found, e);
        if (found == file && when == date && (surface || found.empty())) return surface;
        forget();
        if (surface) SDL_DestroySurface(surface);
        file = found; date = when;
        const auto name = found.u8string();
        surface = found.empty() ? nullptr : SDL_LoadPNG(reinterpret_cast<const char*>(name.c_str()));
        return surface;
    }
    bool hasPicture() const { return surface; }
    void forget() { if (texture) SDL_DestroyTexture(texture); texture = nullptr; }
    ~SidePanels() { if (surface) SDL_DestroySurface(surface); }

    // Before the picture. game: where it goes; w, h: the window.
    void draw(SDL_Renderer* r, const SDL_FRect& game, int w, int h, const Options& o, const SideInfo& info) {
        const float side = game.x;
        if (side < 2 || (o.kind == None && o.inputs == Off)) return;
        if (o.kind == Png && surface) art(r, w, h);
        else if (o.kind != None) builtIn(r, game, w, h);
        const float wide = std::min(side, h * .3f);          // in very wide screens they stay next to the game
        const int k = int(wide / 78);
        if (k < 1) return;
        for (int s = 0; s < 2; ++s) panel(r, s, s ? game.x + game.w : side - wide, wide, float(h), k, o, info.sides[s], info);
    }
    static bool fits(const SDL_FRect& game, int h) { return std::min(game.x, h * .3f) >= 78; }

    // ALWAYS, and no room at the sides: over the edges of the picture.
    static void drawOver(SDL_Renderer* r, const SDL_FRect& game, const SideInfo& info) {
        const int k = std::max(1, int(game.h / 340));
        for (int s = 0; s < 2; ++s) {
            const auto& list = info.sides[s].inputs;
            const size_t lines = std::min<size_t>(list.size(), 12);
            if (!lines) continue;
            const float x = s ? game.x + game.w - (rowWide + 5) * k : game.x + 5.f * k, y = game.y + game.h * .27f;
            fill(r, {x - 3 * k, y - 3 * k, float((rowWide + 6) * k), float((lines * rowHigh + 4) * k)}, {14, 14, 20, 190});
            rows(r, x, y, k, list, lines);
        }
    }

private:
    static constexpr int rowWide = 66, rowHigh = 14;
    static constexpr SDL_Color red{232, 70, 70, 255}, blue{76, 141, 255, 255}, text{226, 229, 236, 255}, grey{146, 150, 166, 255},
        empty{84, 88, 104, 255}, card{24, 23, 34, 235}, line{62, 60, 80, 255}, box{46, 46, 62, 255};
    static constexpr SDL_Color strength[]{{86, 200, 120, 255}, {240, 200, 64, 255}, {236, 86, 72, 255}};
    std::filesystem::path file;
    std::filesystem::file_time_type date{};
    SDL_Surface* surface = nullptr;
    SDL_Texture* texture = nullptr;

    static void fill(SDL_Renderer* r, SDL_FRect at, SDL_Color c) {
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
        SDL_RenderFillRect(r, &at);
    }
    void art(SDL_Renderer* r, int w, int h) {   // it covers the whole window, behind the game
        if (!texture) {
            texture = SDL_CreateTextureFromSurface(r, surface);
            if (!texture) return;
            SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
        }
        const float scale = std::max(float(w) / surface->w, float(h) / surface->h), dw = surface->w * scale, dh = surface->h * scale;
        const SDL_FRect to{(w - dw) / 2, (h - dh) / 2, dw, dh};
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        SDL_RenderTexture(r, texture, nullptr, &to);
    }
    static void builtIn(SDL_Renderer* r, const SDL_FRect& game, int w, int h) {
        const Look look;
        const float unit = std::max(1.f, h / 360.f), step = 7 * unit, high = float(h);
        for (int s = 0; s < 2; ++s) {
            const float x0 = s ? game.x + game.w : 0, x1 = s ? float(w) : game.x;
            const SDL_Rect clip{int(std::floor(x0)), 0, int(std::ceil(x1 - x0)), h};
            SDL_SetRenderClipRect(r, &clip);
            fill(r, {x0, 0, x1 - x0, high}, {15, 14, 22, 255});
            std::vector<SDL_Vertex> dots;
            std::vector<int> order;
            const SDL_FColor c{30 / 255.f, 26 / 255.f, 44 / 255.f, 1};
            for (float x = std::floor((x0 - high) / step) * step; x < x1; x += step) {
                const int at = int(dots.size());
                for (const SDL_FPoint p : {SDL_FPoint{x, high}, SDL_FPoint{x + unit * 1.6f, high}, SDL_FPoint{x + high + unit * 1.6f, 0}, SDL_FPoint{x + high, 0}}) dots.push_back({p, c, {}});
                for (const int i : {0, 1, 2, 0, 2, 3}) order.push_back(at + i);
            }
            SDL_RenderGeometry(r, nullptr, dots.data(), int(dots.size()), order.data(), int(order.size()));
            fill(r, {s ? x0 : x1 - 2 * unit, 0, 2 * unit, high}, look.accent);
            SDL_SetRenderClipRect(r, nullptr);
        }
    }
    // The biggest whole size, up to `most`, at which it fits.
    static PixelText fitting(SDL_Renderer* r, const std::string& s, float wide, int most) {
        PixelText t{r, most};
        while (t.k > 1 && t.width(s) > wide) --t.k;
        return t;
    }
    static void panel(SDL_Renderer* r, int s, float x, float wide, float high, int k, const Options& o, const SideInfo::Side& side, const SideInfo& info) {
        const float margin = 5.f * k, left = x + margin, room = wide - 2 * margin, middle = x + wide / 2;
        const SDL_Color own = s ? blue : red;
        const PixelText small{r, k};
        float y = 7.f * k;
        const bool shows = o.kind != None;
        if (shows && o.players) {
            const float tall = info.counts ? 36.f * k : 25.f * k;
            fill(r, {left, y, room, tall}, card);
            fill(r, {left, y, room, 3.f * k}, own);
            const PixelText big{r, 2 * k};
            big.draw(left + 5 * k, y + (info.counts ? 13 : 8) * k, s ? "2P" : "1P", own);
            if (info.counts) {
                const std::string count = std::to_string(side.wins), word = side.wins == 1 ? "WIN" : "WINS";
                const auto number = fitting(r, count, room - 42 * k, 2 * k);
                number.draw(left + room - 5 * k - number.width(count), y + 7 * k, count, text);
                small.draw(left + room - 5 * k - small.width(word), y + 25 * k, word, grey);
            }
            y += tall + 6 * k;
        }
        if (shows && o.fighters) {   // its place is kept with nobody in it, so that nothing jumps
            const float tall = 58.f * k;
            fill(r, {left, y, room, tall}, card);
            const SDL_Color strong = info.live ? text : grey;
            const auto name = fitting(r, side.name, room - 6 * k, 2 * k);
            name.center(middle, y + 5 * k + (16 * k - 8 * name.k) / 2.f, side.name, strong);
            fitting(r, side.style, room - 4 * k, k).center(middle, y + 23 * k, side.style, info.live ? SDL_Color{194, 142, 255, 255} : grey);
            const bool now = side.showsCombo, fresh = now && side.rest;
            const std::string hits = now ? std::to_string(side.hits) + (side.hits == 1 ? " HIT" : " HITS") : "-- HITS";
            const int percent = std::min(100, (side.damage * 100 + 72) / 144);
            const std::string damage = now ? std::to_string(side.damage) + " DMG " + std::to_string(percent) + "%" : "-- DMG --%";
            small.center(middle, y + 36 * k, hits, fresh ? text : now ? grey : empty);
            small.center(middle, y + 47 * k, damage, fresh ? strength[1] : now ? grey : empty);
            y += tall + 6 * k;
        }
        if (o.inputs != Off) {
            const float bottom = high - 7 * k;
            const size_t lines = size_t(std::max(0.f, (bottom - y - 19 * k) / (rowHigh * k)));
            if (!lines) return;
            if (shows) fill(r, {left, y, room, bottom - y}, card);
            const float at = middle - rowWide * k / 2.f;
            small.draw(at, y + 4 * k, "INPUTS", grey);
            fill(r, {at, y + 14 * k, float(rowWide * k), float(k)}, line);
            rows(r, at, y + 19 * k, k, side.inputs, std::min(lines, side.inputs.size()));
        }
    }
    // A row: the direction, as a number and as an arrow; the attacks in their places, punches above; and its frames.
    static void rows(SDL_Renderer* r, float x, float y, int k, const std::deque<SideInfo::Input>& list, size_t lines) {
        const PixelText t{r, k};
        for (size_t i = 0; i < lines; ++i, y += rowHigh * k) {
            const unsigned keys = list[i].keys;
            const int dx = int(keys & 1) - int(keys >> 1 & 1), dy = int(keys >> 2 & 1) - int(keys >> 3 & 1), way = 5 + dx - 3 * dy;
            const SDL_Color c = i ? grey : text;
            t.draw(x, y + k, std::to_string(way), way == 5 ? empty : c);
            arrow(r, x + 9 * k, y + k, k, dx, dy, way == 5 ? empty : c);
            if (keys >> 10 & 1) t.draw(x + 24 * k, y + k, "START", c);
            else for (int b = 0; b < 6; ++b)
                fill(r, {x + (21 + 10 * (b % 3)) * k, y + (b / 3 * 6 - 1) * k, 9.f * k, 5.f * k}, keys >> (4 + b) & 1 ? strength[b % 3] : box);
            const auto frames = std::to_string(std::min<int>(list[i].frames, 99));
            t.draw(x + rowWide * k - t.width(frames), y + k, frames, c);
        }
    }
    static void arrow(SDL_Renderer* r, float x, float y, int k, int dx, int dy, SDL_Color c) {
        static constexpr const char* up = "...#...  ..###..  .#####.  ...#...  ...#...  ...#...  .......";
        static constexpr const char* corner = "..#####  ...####  ....###  ...####  ..##..#  .##....  .#.....";
        if (!dx && !dy) { fill(r, {x + 2 * k, y + 2 * k, 3.f * k, 3.f * k}, c); return; }
        std::vector<SDL_FRect> dots;
        for (int row = 0; row < 7; ++row) for (int col = 0; col < 7; ++col) {
            int a = row, b = col;                               // where it is in the drawing that looks up, or up and right
            if (dx && dy) { if (dx < 0) b = 6 - b; if (dy > 0) a = 6 - a; }
            else if (dy > 0) a = 6 - row;
            else if (dx > 0) { a = 6 - col; b = row; }
            else if (dx < 0) { a = col; b = row; }
            if ((dx && dy ? corner : up)[a * 9 + b] == '#') dots.push_back({x + col * k, y + row * k, float(k), float(k)});
        }
        SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
        SDL_RenderFillRects(r, dots.data(), int(dots.size()));
    }
};

} // namespace hypersfa
