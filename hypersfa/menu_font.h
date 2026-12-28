// Lettering of the training menu: thin strokes and wide spacing, drawn by the port (it does not come from the game data).
// Each glyph is a list of lines and arcs on an 8 x 10 grid.
#pragma once
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace hypersfa {

class MenuFont {
    struct Point { float x, y; };
    using Line = std::vector<Point>;
    SDL_Renderer* renderer;
    std::map<std::pair<unsigned char, int>, SDL_Texture*> glyphs;

    static const char* strokes(unsigned char c) {   // straight glyphs: x,y pairs (A = 10)
        switch (c) {
        case 'A': return "0A408A 1777";   case 'E': return "80000A8A 0575";  case 'F': return "80000A 0575";
        case 'H': return "000A 808A 0585"; case 'I': return "404A";          case 'K': return "000A 8006 248A";
        case 'L': return "000A8A";        case 'M': return "0A0048808A";     case 'N': return "0A008A80";
        case 'T': return "0080 404A";     case 'V': return "004A80";         case 'W': return "002A426A80";
        case 'X': return "008A 800A";     case 'Y': return "004580 454A";    case 'Z': return "00800A8A";
        case '1': return "22404A";        case '4': return "6A600787";       case '7': return "00803A";
        case '+': return "1575 4248";     case '-': return "1575";           case '.': return "494A";
        case ':': return "4243 4748";     case '/': return "800A";           case '%': return "800A 1112 7879";
        case 1: return "4A40 134073";     case 2: return "404A 174A77";      // up, down
        case 3: return "8505 320538";     case 4: return "0585 528558";      // left, right
        case 5: return "8A00 400004";     case 6: return "0A80 408084";      // upper diagonals
        case 7: return "800A 4A0A06";     case 8: return "008A 4A8A86";      // lower diagonals
        default: return "";
        }
    }
    static Line arc(float cx, float cy, float rx, float ry, float from, float to) {   // degrees; 90 points down
        Line out;
        for (int i = 0; i <= 28; ++i) {
            const float a = (from + (to - from) * i / 28) * 0.01745329f;
            out.push_back({cx + rx * std::cos(a), cy + ry * std::sin(a)});
        }
        return out;
    }
    static std::vector<Line> curves(unsigned char c) {
        const Line stem{{0, 0}, {0, 10}}, six = arc(4, 6.8f, 3.4f, 3.2f, 0, 360), tail = arc(6.6f, 6.8f, 6, 6.8f, 180, 268);
        switch (c) {
        case 'B': return {stem, {{0, 0}, {5, 0}}, arc(5, 2.4f, 2.5f, 2.4f, -90, 90), {{0, 4.8f}, {5, 4.8f}}, arc(5, 7.4f, 3, 2.6f, -90, 90), {{0, 10}, {5, 10}}};
        case 'C': return {arc(4.2f, 5, 4.2f, 5, -42, -318)};
        case 'D': return {stem, {{0, 0}, {3.4f, 0}}, arc(3.4f, 5, 4.6f, 5, -90, 90), {{0, 10}, {3.4f, 10}}};
        case 'G': return {arc(4.2f, 5, 4.2f, 5, -42, -352), {{8.3f, 5.6f}, {5, 5.6f}}};
        case 'J': return {{{7, 0}, {7, 7}}, arc(3.7f, 7, 3.3f, 3, 0, 165)};
        case 'O': return {arc(4, 5, 4.2f, 5, 0, 360)};
        case 'P': case 'R': {
            std::vector<Line> out{stem, {{0, 0}, {5, 0}}, arc(5, 2.6f, 2.9f, 2.6f, -90, 90), {{0, 5.2f}, {5, 5.2f}}};
            if (c == 'R') out.push_back({{4.4f, 5.2f}, {8, 10}});
            return out;
        }
        case 'Q': return {arc(4, 5, 4.2f, 5, 0, 360), {{5, 7}, {8.2f, 10.3f}}};
        case 'S': return {arc(4, 2.5f, 3.7f, 2.5f, -25, -270), arc(4, 7.5f, 4, 2.5f, -90, 155)};
        case 'U': return {{{0, 0}, {0, 6}}, arc(4, 6, 4, 4, 180, 0), {{8, 6}, {8, 0}}};
        case '0': return {arc(4, 5, 3.1f, 5, 0, 360)};
        case '2': return {arc(4, 2.8f, 3.6f, 2.8f, -170, 35), {{6.95f, 4.4f}, {.4f, 10}, {7.8f, 10}}};
        case '3': return {arc(3.8f, 2.4f, 3.2f, 2.4f, -155, 90), arc(3.8f, 7.4f, 3.8f, 2.6f, -90, 155)};
        case '5': return {{{7, 0}, {1.6f, 0}, {1.1f, 4.6f}}, arc(3.8f, 6.8f, 3.9f, 3.2f, -135, 155)};
        case '6': return {six, tail};
        case '8': return {arc(4, 2.4f, 2.8f, 2.4f, 0, 360), arc(4, 7.4f, 3.5f, 2.6f, 0, 360)};
        case '9': {
            std::vector<Line> out{six, tail};
            for (auto& line : out) for (auto& p : line) p = {8 - p.x, 10 - p.y};
            return out;
        }
        default: return {};
        }
    }
    static std::vector<Line> lines(unsigned char c) {
        std::vector<Line> out = curves(c);
        const std::string text = strokes(c);
        const auto digit = [](char d) { return float(d == 'A' ? 10 : d - '0'); };
        for (size_t at = 0; at < text.size(); ++at) {
            Line line;
            for (; at < text.size() && text[at] != ' '; at += 2) line.push_back({digit(text[at]), digit(text[at + 1])});
            out.push_back(std::move(line));
        }
        if (c == '*' || c == '#') {                       // filled and empty star
            Line star;
            for (int i = 0; i <= 10; ++i) {
                const float a = i * 0.6283185f, r = i % 2 ? 2.2f : 5.6f;
                star.push_back({4 + r * std::sin(a), 5.4f - r * std::cos(a)});
            }
            out.push_back(std::move(star));
        }
        return out;
    }
    SDL_Texture* glyph(unsigned char c, int high) {
        const auto key = std::make_pair(c, high);
        if (auto it = glyphs.find(key); it != glyphs.end()) return it->second;
        const float unit = high / 10.f, thick = std::max(.6f, high * (c == '#' ? .04f : .062f));
        const int margin = margins(high), w = int(8 * unit) + 2 * margin, h = high + 2 * margin;
        const auto shape = lines(c);
        std::vector<uint32_t> pixels(size_t(w) * h, 0x00FFFFFF);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const float px = (x + .5f - margin) / unit, py = (y + .5f - margin) / unit;
                float best = 1e9f;
                bool inside = false;
                for (const auto& line : shape)
                    for (size_t i = 0; i + 1 < line.size(); ++i) {
                        const Point a = line[i], b = line[i + 1];
                        const float dx = b.x - a.x, dy = b.y - a.y, len = dx * dx + dy * dy;
                        const float t = len > 0 ? std::clamp(((px - a.x) * dx + (py - a.y) * dy) / len, 0.f, 1.f) : 0;
                        best = std::min(best, std::hypot(px - a.x - t * dx, py - a.y - t * dy));
                        if (c == '*' && (a.y > py) != (b.y > py) && px < dx * (py - a.y) / dy + a.x) inside = !inside;
                    }
                const float cover = inside ? 1 : std::clamp(thick + .5f - best * unit, 0.f, 1.f);
                pixels[size_t(y) * w + x] = uint32_t(cover * 255 + .5f) << 24 | 0xFFFFFF;
            }
        auto* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
        if (texture) {
            SDL_UpdateTexture(texture, nullptr, pixels.data(), w * 4);
            SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        }
        return glyphs[key] = texture;
    }
    static int margins(int high) { return high / 8 + 2; }

public:
    explicit MenuFont(SDL_Renderer* r) : renderer(r) {}
    MenuFont(const MenuFont&) = delete;
    MenuFont& operator=(const MenuFont&) = delete;
    ~MenuFont() { clear(); }
    void clear() { for (auto& [key, texture] : glyphs) SDL_DestroyTexture(texture); glyphs.clear(); }

    // high = letter height; step = distance between letters.
    void draw(float x, float y, const std::string& text, float high, float step, SDL_Color color) {
        const int size = std::max(6, int(high + .5f));
        if (glyphs.size() > 400) clear();                // the window size changed a lot
        const float drop = std::max(1.f, size * .08f);
        for (const bool shadow : {true, false})
            for (size_t i = 0; i < text.size(); ++i) {
                if (text[i] == ' ') continue;
                auto* t = glyph((unsigned char)text[i], size);
                if (!t) continue;
                const SDL_Color c = shadow ? SDL_Color{0, 0, 0, 255} : color;
                SDL_SetTextureColorMod(t, c.r, c.g, c.b);
                const float off = shadow ? drop : 0;
                SDL_FRect at{std::floor(x + i * step - margins(size) + off), std::floor(y - margins(size) + off), float(t->w), float(t->h)};
                SDL_RenderTexture(renderer, t, nullptr, &at);
            }
    }
};
}
