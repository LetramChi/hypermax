// controls.ini: the controls, written so that people can read and edit them. The CONTROLS menu writes the same file.
// Before Dec 28 they were in input.cfg, as numbers: if there is no controls.ini yet, they are taken from there.
#pragma once
#include <SDL3/SDL.h>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include "recomp_hostkit/input.hpp"

namespace hypersfa {

struct RewindKeys { int key = SDL_SCANCODE_F4; rhk::ui::Binding button{}; };   // the same for both players

class ControlsFile {
    using Mapper = rhk::ui::InputMapper;
    using Kind = rhk::ui::PadKind;
    struct Button { const char* name; rhk::ui::Binding binding; };
    static constexpr Button buttons[]{
        {"UP", {Kind::Direction, 0}}, {"DOWN", {Kind::Direction, 1}}, {"LEFT", {Kind::Direction, 2}}, {"RIGHT", {Kind::Direction, 3}},
        {"A", {Kind::Button, SDL_GAMEPAD_BUTTON_SOUTH}}, {"B", {Kind::Button, SDL_GAMEPAD_BUTTON_EAST}},
        {"X", {Kind::Button, SDL_GAMEPAD_BUTTON_WEST}}, {"Y", {Kind::Button, SDL_GAMEPAD_BUTTON_NORTH}},
        {"LB", {Kind::Button, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER}}, {"RB", {Kind::Button, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}},
        {"LT", {Kind::AxisPositive, SDL_GAMEPAD_AXIS_LEFT_TRIGGER}}, {"RT", {Kind::AxisPositive, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER}},
        {"L3", {Kind::Button, SDL_GAMEPAD_BUTTON_LEFT_STICK}}, {"R3", {Kind::Button, SDL_GAMEPAD_BUTTON_RIGHT_STICK}},
        {"START", {Kind::Button, SDL_GAMEPAD_BUTTON_START}}, {"BACK", {Kind::Button, SDL_GAMEPAD_BUTTON_BACK}},
        {"DPAD_UP", {Kind::Button, SDL_GAMEPAD_BUTTON_DPAD_UP}}, {"DPAD_DOWN", {Kind::Button, SDL_GAMEPAD_BUTTON_DPAD_DOWN}},
        {"DPAD_LEFT", {Kind::Button, SDL_GAMEPAD_BUTTON_DPAD_LEFT}}, {"DPAD_RIGHT", {Kind::Button, SDL_GAMEPAD_BUTTON_DPAD_RIGHT}},
        {"LSTICK_UP", {Kind::AxisNegative, SDL_GAMEPAD_AXIS_LEFTY}}, {"LSTICK_DOWN", {Kind::AxisPositive, SDL_GAMEPAD_AXIS_LEFTY}},
        {"LSTICK_LEFT", {Kind::AxisNegative, SDL_GAMEPAD_AXIS_LEFTX}}, {"LSTICK_RIGHT", {Kind::AxisPositive, SDL_GAMEPAD_AXIS_LEFTX}},
        {"RSTICK_UP", {Kind::AxisNegative, SDL_GAMEPAD_AXIS_RIGHTY}}, {"RSTICK_DOWN", {Kind::AxisPositive, SDL_GAMEPAD_AXIS_RIGHTY}},
        {"RSTICK_LEFT", {Kind::AxisNegative, SDL_GAMEPAD_AXIS_RIGHTX}}, {"RSTICK_RIGHT", {Kind::AxisPositive, SDL_GAMEPAD_AXIS_RIGHTX}},
        {"PADDLE1", {Kind::Button, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1}}, {"PADDLE2", {Kind::Button, SDL_GAMEPAD_BUTTON_LEFT_PADDLE1}},
        {"PADDLE3", {Kind::Button, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2}}, {"PADDLE4", {Kind::Button, SDL_GAMEPAD_BUTTON_LEFT_PADDLE2}},
        {"TOUCHPAD", {Kind::Button, SDL_GAMEPAD_BUTTON_TOUCHPAD}}, {"MISC1", {Kind::Button, SDL_GAMEPAD_BUTTON_MISC1}},
        {"MISC2", {Kind::Button, SDL_GAMEPAD_BUTTON_MISC2}}, {"MISC3", {Kind::Button, SDL_GAMEPAD_BUTTON_MISC3}},
        {"MISC4", {Kind::Button, SDL_GAMEPAD_BUTTON_MISC4}}, {"MISC5", {Kind::Button, SDL_GAMEPAD_BUTTON_MISC5}},
        {"MISC6", {Kind::Button, SDL_GAMEPAD_BUTTON_MISC6}}};
    struct Action { const char* name; const char* id; };                 // as here, and as in the engine's catalog
    static constexpr Action actions[]{{"up", "up"}, {"down", "down"}, {"left", "left"}, {"right", "right"},
        {"light_punch", "lp"}, {"medium_punch", "mp"}, {"heavy_punch", "hp"}, {"light_kick", "lk"}, {"medium_kick", "mk"}, {"heavy_kick", "hk"},
        {"start", "start"}, {"select", "coin"}};
    static std::string low(std::string s) { for (char& c : s) c = char(std::tolower((unsigned char)c)); return s; }
    static std::string trim(std::string s) {
        s.erase(0, s.find_first_not_of(" \t\r"));
        s.erase(s.find_last_not_of(" \t\r") + 1);
        return s;
    }
    static bool none(const std::string& s) { return s.empty() || low(s) == "none"; }
    static unsigned indexOf(const Mapper& m, const char* id) {
        for (unsigned a = 0; a < m.count(); ++a) if (m.action(a).id == id) return a;
        return unsigned(m.count());
    }
    static int readKey(const std::string& s) {                           // -1: there is no such key
        if (none(s)) return 0;
        const std::string l = low(s);
        if (l == "enter") return SDL_SCANCODE_RETURN;
        if (l.starts_with("key ")) { const int n = std::atoi(l.c_str() + 4); return n > 0 && n < SDL_SCANCODE_COUNT ? n : -1; }
        const int n = SDL_GetScancodeFromName(s.c_str());
        return n ? n : -1;
    }

public:
    static std::string keyName(int key) {
        if (!key) return "none";
        const std::string name = SDL_GetScancodeName(SDL_Scancode(key));
        return name.empty() || SDL_GetScancodeFromName(name.c_str()) != key ? "Key " + std::to_string(key) : name;
    }
    static std::string buttonName(const rhk::ui::Binding& b) {
        for (const auto& k : buttons) if (k.binding == b) return k.name;
        return "none";
    }

    static std::string text(const Mapper& m, const RewindKeys& rewind) {
        std::ostringstream f;
        f << "; Hyper SFA MAX controls\n"
             ";\n"
             "; It can be changed here or in the game (ESC > CONTROLS): it is the same file. If the game is open, save this and\n"
             "; go back to its window: it reads it again. Delete the file to go back to the original controls.\n"
             ";\n"
             "; KEYBOARD   the letter or the name of the key: Z, 5, Up, Down, Left, Right, Return, Space, Tab, Backspace, Left Shift,\n"
             ";            Right Shift, Left Ctrl, Right Ctrl, Left Alt, F1, Insert, Delete, Keypad 4, Keypad Enter...\n"
             ";            Escape, Home and F11 cannot be used.\n"
             "; GAMEPAD    UP DOWN LEFT RIGHT                  d-pad and left stick, both at once\n"
             ";            A B X Y  LB RB LT RT  L3 R3         as on an Xbox controller, by position:\n"
             ";            START BACK                          PlayStation: A = Cross, B = Circle, X = Square, Y = Triangle\n"
             ";            DPAD_UP  LSTICK_UP  RSTICK_UP       only the d-pad, or one stick (also _DOWN _LEFT _RIGHT)\n"
             ";            PADDLE1-4  TOUCHPAD  MISC1-6        extra buttons\n"
             "; none       leaves it without a key or button\n";
        for (unsigned p = 0; p < 2; ++p) for (int pad = 0; pad < 2; ++pad) {
            f << "\n[player" << p + 1 << (pad ? "_gamepad]\n" : "_keyboard]\n");
            for (const auto& a : actions) {
                const unsigned i = indexOf(m, a.id);
                if (i < m.count()) line(f, a.name, pad ? buttonName(m.binding(p, i)) : keyName(m.key(p, i)));
            }
        }
        f << "\n; Hold it to go back in time. The same for both players\n[rewind]\n";
        line(f, "keyboard", keyName(rewind.key));
        line(f, "gamepad", buttonName(rewind.button));
        f << "\n; How far the sticks and triggers must move to count, in % (10-90)\n[sticks]\n";
        line(f, "deadzone", std::to_string((m.deadzone() * 100 + 16383) / 32767));
        return f.str();
    }

    // What cannot be understood stays at its default. Returns the first problem, or nothing.
    static std::string parse(const std::string& content, Mapper& m, RewindKeys& rewind) {
        std::string problem, section, raw, error;
        std::vector<int> keys[2];
        std::vector<rhk::ui::Binding> pads[2];
        int zone = 16000, number = 0;
        m.reset();
        rewind = {};
        for (unsigned p = 0; p < 2; ++p) for (unsigned a = 0; a < m.count(); ++a) { keys[p].push_back(m.key(p, a)); pads[p].push_back(m.binding(p, a)); }
        std::vector<char> given[2][2];
        for (auto& p : given) for (auto& g : p) g.assign(m.count(), 0);
        const auto wrong = [&](const std::string& what) { if (problem.empty()) problem = "LINE " + std::to_string(number) + ": " + what; };
        std::istringstream in(content);
        while (std::getline(in, raw)) {
            if (!number++ && raw.starts_with("\xEF\xBB\xBF")) raw.erase(0, 3);   // Notepad's mark
            std::string s = trim(raw);
            if (s.empty() || s[0] == ';' || s[0] == '#') continue;
            if (s[0] == '[') { section = low(trim(s.substr(1, s.find(']') - 1))); continue; }
            const auto eq = s.find('=');
            if (eq == std::string::npos) { wrong("NO = IN \"" + s + "\""); continue; }
            const std::string name = low(trim(s.substr(0, eq)));
            std::string value = trim(s.substr(eq + 1));
            if (value.size() > 1) if (const auto c = value.find(" ;"); c != std::string::npos) value = trim(value.substr(0, c));   // the key ; itself is fine
            const bool keyboard = section.ends_with("keyboard") || (section == "rewind" && name == "keyboard");
            int key = 0;
            rhk::ui::Binding button{};
            if (section == "sticks" && name == "deadzone") {
                const int n = std::atoi(value.c_str());
                if (n < 10 || n > 90) wrong("DEADZONE GOES FROM 10 TO 90"); else zone = n * 32767 / 100;
                continue;
            }
            if (keyboard) {
                key = readKey(value);
                if (key < 0) { wrong("THERE IS NO KEY \"" + value + "\""); continue; }
                if (key == SDL_SCANCODE_ESCAPE || key == SDL_SCANCODE_HOME || key == SDL_SCANCODE_F11) { wrong(value + " CANNOT BE USED"); continue; }
            } else if (!none(value)) {
                const auto* k = std::find_if(std::begin(buttons), std::end(buttons), [&](const Button& b) { return low(b.name) == low(value); });
                if (k == std::end(buttons)) { wrong("THERE IS NO BUTTON \"" + value + "\""); continue; }
                button = k->binding;
            }
            if (section == "rewind" && (name == "keyboard" || name == "gamepad")) { if (keyboard) rewind.key = key; else rewind.button = button; continue; }
            const int p = section.starts_with("player1_") ? 0 : section.starts_with("player2_") ? 1 : -1;
            const auto* a = std::find_if(std::begin(actions), std::end(actions), [&](const Action& x) { return x.name == name; });
            const unsigned i = a == std::end(actions) ? unsigned(m.count()) : indexOf(m, a->id);
            if (p < 0 || !(keyboard || section.ends_with("gamepad"))) { wrong("UNKNOWN SECTION [" + section + "]"); continue; }
            if (i >= m.count()) { wrong("UNKNOWN NAME \"" + name + "\""); continue; }
            if (keyboard) keys[p][i] = key; else pads[p][i] = button;
            given[p][!keyboard][i] = 1;
        }
        // first what the file says, then the defaults of what it does not: nothing is taken from what was written
        for (unsigned p = 0; p < 2; ++p) {
            for (unsigned a = 0; a < m.count(); ++a) { m.assign_key(p, a, SDL_SCANCODE_UNKNOWN, error); m.assign_pad(p, a, {}, error); }
            for (char pass : {char(1), char(0)}) for (unsigned a = 0; a < m.count(); ++a) {
                bool twice = false;
                if (given[p][0][a] == pass && keys[p][a]) {
                    for (unsigned b = 0; b < m.count(); ++b) twice |= m.key(p, b) == keys[p][a];
                    if (!twice) m.assign_key(p, a, SDL_Scancode(keys[p][a]), error);
                    else if (pass && problem.empty()) problem = keyName(keys[p][a]) + " IS TWICE IN [player" + std::to_string(p + 1) + "_keyboard]";
                }
                twice = false;
                if (given[p][1][a] == pass && pads[p][a].kind != Kind::None) {
                    for (unsigned b = 0; b < m.count(); ++b) twice |= overlap(m.binding(p, b), pads[p][a]);
                    if (!twice) m.assign_pad(p, a, pads[p][a], error);
                    else if (pass && problem.empty()) problem = buttonName(pads[p][a]) + " IS TWICE IN [player" + std::to_string(p + 1) + "_gamepad]";
                }
            }
        }
        m.deadzone(zone);
        return problem;
    }

private:
    static void line(std::ostringstream& f, std::string name, const std::string& value) { name.resize(std::max<size_t>(name.size(), 13), ' '); f << name << "= " << value << "\n"; }
    static bool overlap(const rhk::ui::Binding& a, const rhk::ui::Binding& b) {
        if (a.kind == Kind::None || b.kind == Kind::None) return false;
        if (a == b) return true;
        const auto part = [](const rhk::ui::Binding& all, const rhk::ui::Binding& one) {   // UP is also DPAD_UP and LSTICK_UP
            if (all.kind != Kind::Direction) return false;
            static constexpr const char* names[]{"UP", "DOWN", "LEFT", "RIGHT"};
            const auto n = buttonName(one);
            return n == std::string("DPAD_") + names[all.code] || n == std::string("LSTICK_") + names[all.code];
        };
        return part(a, b) || part(b, a);
    }
};

}
