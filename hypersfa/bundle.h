// The files that travel inside the player's exe, after the program itself (setup/pack_player.py puts them there).
// They are the tools of the first setup: they are unpacked to use them, and deleted when the game is ready.
//
// At the end of the exe:  files..., length of all of them (u64), CRC-32 of their CRCs (u32), "HSFASET1"
// Each file:              length of its name (u16), name (UTF-8, with /), size (u32), packed size (u32), CRC-32 (u32), deflate data
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace hypersfa {

// Deflate (RFC 1951), only what zlib writes and all in memory.
class Inflate {
public:
    static std::vector<uint8_t> run(const std::vector<uint8_t>& packed, size_t size) {
        Inflate it(packed, size);
        it.blocks();
        if (it.out.size() != size) throw std::runtime_error("wrong size");
        return std::move(it.out);
    }
private:
    struct Codes { std::array<uint16_t, 16> count{}; std::array<uint16_t, 288> symbol{}; };
    Inflate(const std::vector<uint8_t>& p, size_t n) : in(p), limit(n) { out.reserve(n); }

    unsigned bits(unsigned n) {
        while (held < n) {
            if (at >= in.size()) throw std::runtime_error("cut short");
            hold |= uint32_t(in[at++]) << held;
            held += 8;
        }
        const unsigned v = hold & ((1u << n) - 1);
        hold >>= n;
        held -= n;
        return v;
    }
    static Codes codes(const uint8_t* lengths, unsigned n) {
        Codes c;
        for (unsigned i = 0; i < n; ++i) ++c.count[lengths[i]];
        c.count[0] = 0;
        std::array<uint16_t, 16> next{};
        for (unsigned i = 1; i < 15; ++i) next[i + 1] = uint16_t(next[i] + c.count[i]);
        for (unsigned i = 0; i < n; ++i) if (lengths[i]) c.symbol[next[lengths[i]]++] = uint16_t(i);
        return c;
    }
    unsigned symbol(const Codes& c) {
        int code = 0, first = 0, index = 0;
        for (unsigned length = 1; length < 16; ++length) {
            code |= int(bits(1));
            const int n = c.count[length];
            if (code - n < first) return c.symbol[size_t(index + code - first)];
            index += n;
            first = (first + n) << 1;
            code <<= 1;
        }
        throw std::runtime_error("unknown code");
    }
    void blocks() {
        for (bool last = false; !last;) {
            last = bits(1);
            const unsigned kind = bits(2);
            if (kind == 0) stored();
            else if (kind == 1) {
                uint8_t l[320];
                for (int i = 0; i < 288; ++i) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
                std::memset(l + 288, 5, 30);
                compressed(codes(l, 288), codes(l + 288, 30));
            } else if (kind == 2) dynamic();
            else throw std::runtime_error("unknown block");
        }
    }
    void stored() {
        hold = held = 0;
        if (at + 4 > in.size()) throw std::runtime_error("cut short");
        const size_t n = in[at] | in[at + 1] << 8;
        at += 4;
        if (at + n > in.size() || out.size() + n > limit) throw std::runtime_error("cut short");
        out.insert(out.end(), in.begin() + ptrdiff_t(at), in.begin() + ptrdiff_t(at + n));
        at += n;
    }
    void dynamic() {
        static constexpr uint8_t order[19]{16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const unsigned literals = bits(5) + 257, distances = bits(5) + 1, n = bits(4) + 4;
        uint8_t l[320]{};
        for (unsigned i = 0; i < n; ++i) l[order[i]] = uint8_t(bits(3));
        const Codes lengths = codes(l, 19);
        std::memset(l, 0, sizeof l);
        for (unsigned i = 0; i < literals + distances;) {
            const unsigned s = symbol(lengths);
            if (s < 16) { l[i++] = uint8_t(s); continue; }
            if (s == 16 && !i) throw std::runtime_error("nothing to repeat");
            const uint8_t value = s == 16 ? l[i - 1] : 0;
            unsigned times = s == 16 ? 3 + bits(2) : s == 17 ? 3 + bits(3) : 11 + bits(7);
            if (i + times > literals + distances) throw std::runtime_error("too many lengths");
            while (times--) l[i++] = value;
        }
        compressed(codes(l, literals), codes(l + literals, distances));
    }
    void compressed(const Codes& literal, const Codes& distance) {
        static constexpr uint16_t length[29]{3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static constexpr uint8_t lengthMore[29]{0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static constexpr uint16_t back[30]{1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static constexpr uint8_t backMore[30]{0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        for (;;) {
            const unsigned s = symbol(literal);
            if (s == 256) return;
            if (s < 256) {
                if (out.size() >= limit) throw std::runtime_error("too long");
                out.push_back(uint8_t(s));
                continue;
            }
            if (s > 285) throw std::runtime_error("unknown length");
            const size_t n = length[s - 257] + bits(lengthMore[s - 257]);
            const unsigned d = symbol(distance);
            if (d > 29) throw std::runtime_error("unknown distance");
            const size_t from = back[d] + bits(backMore[d]);
            if (from > out.size() || out.size() + n > limit) throw std::runtime_error("out of place");
            for (size_t i = 0; i < n; ++i) out.push_back(out[out.size() - from]);
        }
    }
    const std::vector<uint8_t>& in;
    std::vector<uint8_t> out;
    size_t at = 0, limit;
    uint32_t hold = 0, held = 0;
};

inline uint32_t crc32(const uint8_t* data, size_t size) {
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = ~0u;
    for (size_t i = 0; i < size; ++i) c = table[(c ^ data[i]) & 0xFF] ^ (c >> 8);
    return ~c;
}

class Bundle {
public:
    // What the program carries; nothing in the exe built with hypermax.ps1 for oneself.
    static std::optional<Bundle> of(const std::filesystem::path& exe) {
        std::ifstream f(exe, std::ios::binary | std::ios::ate);
        const auto end = int64_t(f.tellg());
        uint8_t tail[20];
        if (!f || end < int64_t(sizeof tail) || !f.seekg(end - int64_t(sizeof tail)) || !f.read(reinterpret_cast<char*>(tail), sizeof tail) || std::memcmp(tail + 12, "HSFASET1", 8)) return {};
        Bundle b;
        b.exe = exe;
        b.length = number(tail, 8);
        b.id = uint32_t(number(tail + 8, 4));
        if (b.length > uint64_t(end) - sizeof tail) return {};
        b.start = uint64_t(end) - sizeof tail - b.length;
        return b;
    }
    bool unpacked(const std::filesystem::path& folder) const {   // the mark is written last
        std::ifstream f(folder / mark);
        std::string s;
        return std::getline(f, s) && s == std::to_string(id);
    }
    // Empty if all went well or it was stopped; otherwise, what happened.
    std::string unpack(const std::filesystem::path& folder, const std::atomic<bool>& stop, std::atomic<int>& percent) const try {
        std::ifstream f(exe, std::ios::binary);
        f.seekg(std::streamoff(start));
        const auto take = [&](size_t n) {
            std::vector<uint8_t> v(n);
            if (n && !f.read(reinterpret_cast<char*>(v.data()), std::streamsize(n))) throw std::runtime_error("the program is cut short: download it again");
            return v;
        };
        for (uint64_t done = 0; done < length && !stop;) {
            const auto n = size_t(number(take(2).data(), 2));
            const auto name = take(n), head = take(12);
            const auto size = size_t(number(head.data(), 4)), packed = size_t(number(head.data() + 4, 4));
            if (packed > length || size > (uint64_t(1) << 30)) throw std::runtime_error("the program is damaged: download it again");
            const auto content = take(packed);
            const auto data = [&] {
                try { return Inflate::run(content, size); } catch (const std::runtime_error&) { throw std::runtime_error("the program is damaged: download it again"); }
            }();
            if (crc32(data.data(), data.size()) != number(head.data() + 8, 4)) throw std::runtime_error("the program is damaged: download it again");
            const auto path = folder / std::filesystem::path(std::u8string(name.begin(), name.end()));
            std::filesystem::create_directories(path.parent_path());
            std::ofstream o(path, std::ios::binary);
            o.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
            o.close();
            if (!o) throw std::runtime_error("cannot write in its folder, or the disk is full");
            done += 2 + n + 12 + packed;
            percent = int(done * 100 / length);
        }
        if (!stop) std::ofstream(folder / mark) << id << '\n';
        return {};
    } catch (const std::filesystem::filesystem_error&) {
        return "cannot write in its folder. Move the game to a folder of your own";
    } catch (const std::exception& e) {
        return e.what();
    }
private:
    static constexpr const char* mark = "unpacked.txt";
    static uint64_t number(const uint8_t* p, int bytes) {
        uint64_t v = 0;
        for (int i = bytes; i-- > 0;) v = v << 8 | p[i];
        return v;
    }
    std::filesystem::path exe;
    uint64_t start = 0, length = 0;
    uint32_t id = 0;
};

} // namespace hypersfa
