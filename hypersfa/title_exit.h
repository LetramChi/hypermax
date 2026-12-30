// EXIT, on the title: the game asks there, in place of the word and with the same letters.
//
// The title goes on meanwhile, with its music; it only does not receive the buttons. As in the closing message, it is
// drawn on the finished picture: the game's state is not touched.
#pragma once
#include <cstdint>
#include <vector>

namespace hypersfa {

struct TitleExit {
    bool on = false, yes = false;

    void ask() { on = true; yes = false; }

    void draw(const std::vector<uint8_t>& graphics, std::vector<uint32_t>& picture, int width, int height) const {
        if (!on || height < 224 || picture.size() < size_t(width) * height) return;
        for (int y = 184; y < 220; ++y) for (int x = width / 2 - 48; x < width / 2 + 48; ++x) picture[size_t(y) * width + x] = 0xFF000000;
        const auto write = [&](const char* text, int x, int y, bool chosen) {
            for (; *text; ++text, x += 8) {
                if (*text == ' ') continue;
                for (int row = 0; row < 16; ++row) for (int column = 0; column < 8; ++column) {
                    const size_t at = (letters + uint8_t(*text)) * size_t(128) + size_t(row) * 8;
                    if (at + 4 > graphics.size()) return;
                    unsigned pen = 0;
                    for (int plane = 0; plane < 4; ++plane) pen |= unsigned(graphics[at + size_t(plane)] >> (7 - column) & 1) << plane;
                    if (pen < 8) picture[size_t(y + row) * width + x + column] = (chosen ? green : grey)[pen];
                }
            }
        };
        const int middle = width / 2;
        write("EXIT GAME?", middle - 40, 184, true);
        write("YES", middle - 36, 202, yes);
        write("NO", middle + 20, 202, !yes);
    }

private:
    static constexpr uint32_t letters = 0x69280;   // the tile of character 0
    // The word's own colours, and the same without any colour. Blue, green, red, as in the picture.
    static constexpr uint32_t green[8]{0xFF114400, 0xFF000000, 0xFF000000, 0xFFAAEEBB, 0xFF88DD99, 0xFF77CC77, 0xFF55BB66, 0xFF44AA33};
    static constexpr uint32_t grey[8]{0xFF222222, 0xFF000000, 0xFF000000, 0xFF777777, 0xFF666666, 0xFF666666, 0xFF555555, 0xFF444444};
};

}
