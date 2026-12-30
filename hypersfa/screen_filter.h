// FILTER: how the game's picture is enlarged to the window. With the renderer's own operations (targets, multiply, add), so
// there are no shaders to compile and it works on every graphics card. The names are the same as in the other ports.
#pragma once
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace hypersfa {

class ScreenFilter {
public:
    enum Kind : unsigned { Pixel, Sharp, Smooth, Scanlines, Crt, kinds };
    static constexpr const char* names[]{"PIXEL", "SHARP", "SMOOTH", "SCANLINES", "CRT"};
    static constexpr const char* help[]{
        "EVERY PIXEL AS IT IS. IF THE WINDOW IS NOT AN EXACT MULTIPLE, SOME ARE WIDER THAN OTHERS.",
        "CLEAR PIXELS, ALL OF THE SAME SIZE IN ANY WINDOW.",
        "SOFTENED, A LITTLE BLURRED.",
        "THE DARK LINES OF AN OLD MONITOR. BEST IN BIG WINDOWS.",
        "AN ARCADE'S TUBE: LINES, COLOUR GRILLE AND GLOW. BEST IN BIG WINDOWS."};

    void draw(SDL_Renderer* r, SDL_Texture* picture, unsigned kind, const SDL_FRect& to) {
        int w = 0, h = 0;
        float fw = 0, fh = 0;
        if (!picture || !SDL_GetTextureSize(picture, &fw, &fh) || fw < 1 || fh < 1 || to.w < 1 || to.h < 1) return;
        w = int(fw); h = int(fh);
        SDL_SetTextureBlendMode(picture, SDL_BLENDMODE_NONE);
        SDL_SetTextureScaleMode(picture, kind == Smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
        const float sx = to.w / w, sy = to.h / h;
        if (kind == Pixel || kind == Smooth || kind >= kinds || sx < 1 || sy < 1 || !enlarge(r, picture, w, h, sx, sy)) {
            SDL_RenderTexture(r, picture, nullptr, &to);
            return;
        }
        // Lines need at least three dots of the window each: with fewer they fade out, or they would only flicker.
        const float strength = std::clamp(sy - 2.f, 0.f, 1.f);
        const int tw = int(std::lround(to.w)), th = int(std::lround(to.h));
        if (kind == Sharp || strength <= 0 || !tube(r, picture, kind, w, h, tw, th, strength)) {
            SDL_RenderTexture(r, big.texture, nullptr, &to);
            return;
        }
        // What the lines and the grille take away comes back as light, more where the picture is bright.
        SDL_SetTextureBlendMode(finished.texture, SDL_BLENDMODE_NONE);
        SDL_RenderTexture(r, finished.texture, nullptr, &to);
        SDL_SetTextureBlendMode(finished.texture, SDL_BLENDMODE_ADD);
        SDL_SetTextureAlphaModFloat(finished.texture, (kind == Crt ? .62f : .22f) * strength);
        SDL_RenderTexture(r, finished.texture, nullptr, &to);
        SDL_SetTextureAlphaModFloat(finished.texture, 1);
        if (kind == Crt) {
            SDL_SetTextureBlendMode(glow.texture, SDL_BLENDMODE_ADD);
            SDL_SetTextureAlphaModFloat(glow.texture, .16f * strength);
            SDL_RenderTexture(r, glow.texture, nullptr, &to);
        }
    }
    void forget() { big.drop(); finished.drop(); glow.drop(); lines.drop(); grille.drop(); }   // the graphics card lost them, or the end

private:
    struct Surface {
        SDL_Texture* texture = nullptr;
        int w = 0, h = 0, of = 0, strength = 0;
        float kind = 0;
        void drop() { if (texture) SDL_DestroyTexture(texture); texture = nullptr; w = h = of = strength = 0; }
        bool target(SDL_Renderer* r, int nw, int nh) {
            if (texture && w == nw && h == nh) return true;
            drop();
            texture = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, nw, nh);
            if (!texture) return false;
            w = nw; h = nh;
            SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
            return true;
        }
    } big, finished, glow, lines, grille;

    struct Onto {   // draws on a target, and leaves the renderer as it was
        SDL_Renderer* r;
        SDL_Texture* before;
        Onto(SDL_Renderer* renderer, SDL_Texture* t) : r(renderer), before(SDL_GetRenderTarget(renderer)) { SDL_SetRenderTarget(r, t); }
        ~Onto() { SDL_SetRenderTarget(r, before); }
    };

    // Every pixel to a whole number of dots, a little bigger than the window's; reducing that is what evens them out.
    bool enlarge(SDL_Renderer* r, SDL_Texture* picture, int w, int h, float sx, float sy) {
        const int nx = std::min(8, int(std::ceil(sx - .001f))), ny = std::min(10, int(std::ceil(sy - .001f)));
        if (!big.target(r, w * nx, h * ny)) return false;
        SDL_SetTextureBlendMode(big.texture, SDL_BLENDMODE_NONE);
        const Onto on(r, big.texture);
        return SDL_RenderTexture(r, picture, nullptr, nullptr);
    }
    // One column with the light of each row of the window: `depth` is how dark it gets between two lines.
    bool beam(SDL_Renderer* r, Surface& s, int h, int th, float strength, float depth, float power) {
        const int now = int(strength * 100);
        if (s.texture && s.h == th && s.of == h && s.strength == now && s.kind == depth) return true;
        s.drop();
        std::vector<uint32_t> dots(size_t(th), 0);
        for (int y = 0; y < th; ++y) {
            float sum = 0;
            for (int k = 0; k < 8; ++k) {
                const float at = (y + (k + .5f) / 8) * h / th, off = (at - std::floor(at) - .5f) * 2;   // -1..1, 0 in the middle of the line
                sum += 1 - depth * std::pow(std::fabs(off), power);
            }
            const auto v = uint32_t(std::lround(255 * (1 - strength * (1 - sum / 8))));
            dots[size_t(y)] = 0xFF000000u | v << 16 | v << 8 | v;
        }
        s.kind = depth;
        return still(r, s, 1, th, dots, h, now);
    }
    bool stripes(SDL_Renderer* r, int tw, float strength) {
        const int now = int(strength * 100);
        if (grille.texture && grille.w == tw && grille.strength == now) return true;
        grille.drop();
        const int each = std::max(1, int(std::lround(tw / 1920.f)));   // dots per stripe: at 4K a single one would not be seen
        const auto low = uint32_t(std::lround(255 * (1 - .30f * strength)));
        std::vector<uint32_t> dots(size_t(tw), 0);
        for (int x = 0; x < tw; ++x) {
            const int c = x / each % 3;
            dots[size_t(x)] = 0xFF000000u | (c == 2 ? 255u : low) << 16 | (c == 1 ? 255u : low) << 8 | (c == 0 ? 255u : low);
        }
        return still(r, grille, tw, 1, dots, tw, now);
    }
    static bool still(SDL_Renderer* r, Surface& s, int w, int h, const std::vector<uint32_t>& dots, int of, int strength) {
        s.texture = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
        if (!s.texture || !SDL_UpdateTexture(s.texture, nullptr, dots.data(), w * 4)) { s.drop(); return false; }
        SDL_SetTextureScaleMode(s.texture, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(s.texture, SDL_BLENDMODE_MOD);
        s.w = w; s.h = h; s.of = of; s.strength = strength;
        return true;
    }
    bool tube(SDL_Renderer* r, SDL_Texture* picture, unsigned kind, int w, int h, int tw, int th, float strength) {
        const bool crt = kind == Crt;
        if (!finished.target(r, tw, th) || !beam(r, lines, h, th, strength, crt ? .78f : .62f, crt ? 1.7f : 2.4f)) return false;
        if (crt && (!stripes(r, tw, strength) || !glow.target(r, w / 4, h / 4))) return false;
        {
            const Onto on(r, finished.texture);
            SDL_RenderTexture(r, big.texture, nullptr, nullptr);
            SDL_RenderTexture(r, lines.texture, nullptr, nullptr);
            if (crt) SDL_RenderTexture(r, grille.texture, nullptr, nullptr);
        }
        if (crt) {
            SDL_SetTextureScaleMode(picture, SDL_SCALEMODE_LINEAR);
            const Onto on(r, glow.texture);
            SDL_RenderTexture(r, picture, nullptr, nullptr);
        }
        return true;
    }
};

}
