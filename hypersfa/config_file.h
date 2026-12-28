// config.ini: the settings, except the keys and buttons (controls_file.h). The menus write the same file people can edit.
#pragma once
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include "recomp_hostkit/input.hpp"
#include "training.h"

namespace hypersfa {

// A file people can edit: it is only written when something changes, and it is known when somebody else changed it.
struct Editable {
    std::filesystem::path path;
    std::filesystem::file_time_type when{};
    std::filesystem::file_time_type now() const {
        std::error_code e;
        const auto t = std::filesystem::last_write_time(path, e);
        return e ? std::filesystem::file_time_type{} : t;
    }
    bool changed() const { const auto t = now(); return t != std::filesystem::file_time_type{} && t != when; }
    std::string read() {
        std::ifstream f(path, std::ios::binary);
        when = now();
        return {std::istreambuf_iterator<char>(f), {}};
    }
    std::string write(const std::string& text) {                         // returns the error, if any
        std::string error;
        if (read() != text) { rhk::ui::atomic_write(path, text, error); when = now(); }
        return error;
    }
};

struct Config {
    bool fullscreen = false, wide = false, linear = false, vsync = true, arcade = true, arcadeWide = false, rewind = true;
    int windowWidth = 1280, windowHeight = 720, volume = 100;
    std::array<int, 4> themes{17, 16, 26, 18};
    GameOptions rules;     // GAME OPTION

    // Returns the first thing it could not understand (it stays as it was), or nothing. The names and values of the files
    // from before Dec 28 (aspect=wide with arcade_aspect, 1 and 0) are still good.
    std::string parse(const std::string& content) {
        std::istringstream f(content);
        std::string problem, line, section;
        std::map<std::string, std::string> v;
        const auto trim = [](std::string s) {
            s.erase(0, s.find_first_not_of(" \t\r"));
            s.erase(s.find_last_not_of(" \t\r") + 1);
            return s;
        };
        while (std::getline(f, line)) {
            if (line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);      // Notepad's mark
            if (auto c = line.find_first_of(";#"); c != std::string::npos) line.erase(c);
            line = trim(line);
            if (line.empty()) continue;
            if (line.front() == '[') { section = lower(trim(line.substr(1, line.find(']') - 1))); continue; }
            const auto eq = line.find('=');
            if (eq == std::string::npos) { if (problem.empty()) problem = "NO = IN \"" + line + "\""; continue; }
            v[section + "." + lower(trim(line.substr(0, eq)))] = lower(trim(line.substr(eq + 1)));
        }
        const auto take = [&](const std::string& k, auto use) {
            const auto at = v.find(k);
            if (at == v.end()) return;
            if (!use(at->second) && problem.empty()) problem = k.substr(k.find('.') + 1) + " CANNOT BE \"" + at->second + "\"";
            v.erase(at);
        };
        const auto flag = [&](const char* k, bool& out) {
            take(k, [&](const std::string& s) {
                const bool on = s == "on" || s == "1" || s == "true" || s == "yes", off = s == "off" || s == "0" || s == "false" || s == "no";
                if (on || off) out = on;
                return on || off;
            });
        };
        const auto number = [&](const char* k, int& out, int lo, int hi) {
            take(k, [&](const std::string& s) {
                char* end = nullptr;
                const long n = std::strtol(s.c_str(), &end, 10);
                if (s.empty() || *end) return false;
                out = int(std::clamp(n, long(lo), long(hi)));
                return n == out;
            });
        };
        const auto option = [&](const char* k, unsigned& out, int first, int last) { int n = int(out) + first; number(k, n, first, last); out = unsigned(n - first); };
        const auto word = [&](const char* k, auto& out, const auto& names) {
            take(k, [&](const std::string& s) {
                unsigned i = 0;
                for (const char* name : names) { if (s == lower(name)) { out = i; return true; } ++i; }
                return false;
            });
        };
        static constexpr const char* who[]{"human", "com"};
        static constexpr const char* filters[]{"nearest", "linear"};
        flag("video.fullscreen", fullscreen);
        flag("video.vsync", vsync);
        take("game.arcade_aspect", [&](const std::string& s) { arcadeWide = s == "wide"; return s == "wide" || s == "original"; });
        take("video.aspect", [&](const std::string& s) {
            if (s == "4:3" || s == "original") wide = false;
            else if (s == "wide") wide = true;
            else if (s == "16:9" || s == "mixed") { wide = true; arcadeWide = s == "16:9"; }
            else return false;
            return true;
        });
        word("video.filter", linear, filters);
        number("video.window_width", windowWidth, 640, 7680);
        number("video.window_height", windowHeight, 360, 4320);
        number("audio.volume", volume, 0, 100);
        flag("game.arcade_mode", arcade);
        flag("game.rewind", rewind);
        option("game.difficulty", rules.difficulty, 1, 8);
        option("game.damage_level", rules.damage, 1, 4);
        if (v.count("game.timer_speed") && v["game.timer_speed"] == "infinity") { rules.timer = 4; v.erase("game.timer_speed"); }
        else if (v.count("game.timer_speed")) option("game.timer_speed", rules.timer, 1, 4);
        word("game.speed_select", rules.speed, GameOptions::speedNames);
        word("game.max_round", rules.rounds, GameOptions::roundNames);
        word("game.vs_mode_1p", rules.com1, who);
        word("game.vs_mode_2p", rules.com2, who);
        number("music.eagle_track", themes[0], 0, 586);
        number("music.maki_track", themes[1], 0, 586);
        number("music.yun_track", themes[2], 0, 586);
        number("music.ingrid_track", themes[3], 0, 586);
        if (!v.empty() && problem.empty()) problem = "UNKNOWN NAME \"" + v.begin()->first.substr(v.begin()->first.find('.') + 1) + "\"";
        // the values this port shipped with until Dec 23: if nobody changed them, they move to the new ones
        if (themes == std::array<int, 4>{26, 17, 26, 17}) themes = {17, 16, 26, 18};
        return problem;
    }

    std::string text() const {
        const auto on = [](bool v) { return v ? "on" : "off"; };
        const auto names = [](const auto& list) {
            std::string out;
            for (const char* n : list) out += (out.empty() ? "" : ", ") + lower(n);
            return out;
        };
        std::ostringstream f;
        f << "; Hyper SFA MAX settings\n"
             ";\n"
             "; Everything here is also in the game (ESC), which writes this same file. If the game is open, save this and go back\n"
             "; to its window: it reads it again. Delete the file to go back to the original settings. Keys and buttons are in\n"
             "; controls.ini.\n"
             "\n[video]\n"
             "; on or off (F11)\n"
             "fullscreen = " << on(fullscreen) << "\n"
             "; 4:3    the original picture\n"
             "; 16:9   wide, in every mode\n"
             "; mixed  16:9, with Arcade in 4:3          (F2 goes through the three)\n"
             "aspect = " << (!wide ? "4:3" : arcadeWide ? "16:9" : "mixed") << "\n"
             "; nearest = sharp pixels, linear = smooth\n"
             "filter = " << (linear ? "linear" : "nearest") << "\n"
             "; on = in step with the screen, without tearing\n"
             "vsync = " << on(vsync) << "\n"
             "; size of the window when it is not full screen\n"
             "window_width = " << windowWidth << "\n"
             "window_height = " << windowHeight << "\n"
             "\n[audio]\n"
             "; 0 to 100\n"
             "volume = " << volume << "\n"
             "\n[game]\n"
             "; 1 to 8\n"
             "difficulty = " << rules.difficulty + 1 << "\n"
             "; 1 to 4\n"
             "damage_level = " << rules.damage + 1 << "\n"
             "; 1 to 4, or infinity\n"
             "timer_speed = " << (rules.timer == 4 ? std::string("infinity") : std::to_string(rules.timer + 1)) << "\n"
             "; " << names(GameOptions::speedNames) << " (free: chosen on the select screen)\n"
             "speed_select = " << lower(GameOptions::speedNames[rules.speed]) << "\n"
             "; " << names(GameOptions::roundNames) << "\n"
             "max_round = " << lower(GameOptions::roundNames[rules.rounds]) << "\n"
             "; who plays each side in Versus: human or com\n"
             "vs_mode_1p = " << (rules.com1 ? "com" : "human") << "\n"
             "vs_mode_2p = " << (rules.com2 ? "com" : "human") << "\n"
             "; on = ARCADE is on the title. It applies when the game is started or reset\n"
             "arcade_mode = " << on(arcade) << "\n"
             "; on = the game can go back in time, up to a minute (its key and button are in controls.ini)\n"
             "rewind = " << on(rewind) << "\n"
             "\n[music]\n"
             "; Fight theme of the four MAX characters, who have none of their own: the number of a file in data\\hyper-max\\audio\n"
             "; (17 = Y_0017.adx), or 0 for silence. It applies when the game is started or reset\n"
             "eagle_track = " << themes[0] << "\n"
             "maki_track = " << themes[1] << "\n"
             "yun_track = " << themes[2] << "\n"
             "ingrid_track = " << themes[3] << "\n";
        return f.str();
    }

private:
    static std::string lower(std::string s) { for (char& c : s) c = char(std::tolower((unsigned char)c)); return s; }
};

}
