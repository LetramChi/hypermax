// First screen of the player's exe: asks for the three games and prepares the data with setup/prepare_game.py.
// It only shows up when there is no data and the program carries the tools for that (bundle.h), or they are in a setup
// folder next to it, so the exe built with hypermax.ps1 never sees it.
#pragma once
#include "bundle.h"
#include "pixel_font.h"
#include "session_log.h"
#include <SDL3/SDL.h>
#include <array>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace hypersfa {

inline std::string utf8(const std::filesystem::path& p) {
    const auto u = p.u8string();
    return {reinterpret_cast<const char*>(u.data()), u.size()};
}

// A Python script of the setup folder, read line by line without waiting for it.
class SetupTask {
public:
    ~SetupTask() { stop(); }
    bool start(const std::filesystem::path& setup, std::vector<std::string> arguments) {
        stop();
#ifdef _WIN32
        const auto python = utf8(setup / "python" / "pythonw.exe");   // the one with no console; neither have those it starts
#else
        const std::string python = "python3";
#endif
        arguments.insert(arguments.begin(), {python, "-X", "utf8", "-u", "-B", utf8(setup / "prepare_game.py")});
        std::vector<const char*> argv;
        for (const auto& a : arguments) argv.push_back(a.c_str());
        argv.push_back(nullptr);
        SDL_Environment* env = SDL_CreateEnvironment(true);
        for (const char* v : {"PYTHONHOME", "PYTHONPATH", "PYTHONSTARTUP"}) SDL_UnsetEnvironmentVariable(env, v);   // of another Python
        const SDL_PropertiesID p = SDL_CreateProperties();
        SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
        SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, env);
        SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
        SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetBooleanProperty(p, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
        process = SDL_CreateProcessWithProperties(p);
        SDL_DestroyProperties(p);
        SDL_DestroyEnvironment(env);
        pending.clear();
        if (process) keepTogether();
        return process != nullptr;
    }
    bool running() const { return process != nullptr; }
    // Calls line(text) with each new line; false once it has ended and everything has been read.
    template<class F> bool poll(F&& line) {
        if (!process) return false;
        // whether it has ended is asked first: what it wrote before that is then all there to be read
        const bool ended = SDL_WaitProcess(process, false, nullptr);
        char block[4096];
        SDL_IOStream* out = SDL_GetProcessOutput(process);
        for (size_t n; out && (n = SDL_ReadIO(out, block, sizeof block)) > 0;) pending.append(block, n);
        for (size_t at; (at = pending.find('\n')) != std::string::npos; pending.erase(0, at + 1)) {
            auto text = pending.substr(0, at);
            if (!text.empty() && text.back() == '\r') text.pop_back();
            line(text);
        }
        if (!ended) return true;
        stop();
        return false;
    }
    void stop() {
        if (process) {
            SDL_KillProcess(process, true);
            SDL_DestroyProcess(process);
            process = nullptr;
        }
#ifdef _WIN32
        if (job) CloseHandle(job);   // and with it, everything the script had started
        job = nullptr;
#endif
    }
private:
    // The script starts others: closing the game, however it is closed, has to end them all.
    void keepTogether() {
#ifdef _WIN32
        const auto pid = DWORD(SDL_GetNumberProperty(SDL_GetProcessProperties(process), SDL_PROP_PROCESS_PID_NUMBER, 0));
        const HANDLE it = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, pid);
        job = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
        limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (job) SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit);
        if (job && it) AssignProcessToJobObject(job, it);
        if (it) CloseHandle(it);
#endif
    }
    SDL_Process* process = nullptr;
    std::string pending;
#ifdef _WIN32
    HANDLE job = nullptr;
#endif
};

class SetupScreen {
public:
    static bool needed(const std::filesystem::path& root, const std::filesystem::path& data) {
        std::error_code e;
        return !std::filesystem::exists(data / "program.bin", e) && (std::filesystem::is_regular_file(root / "setup" / "prepare_game.py", e) || Bundle::of(program()));
    }
    static std::filesystem::path program() {
#ifdef _WIN32
        std::wstring name(32768, L'\0');
        name.resize(GetModuleFileNameW(nullptr, name.data(), DWORD(name.size())));
        return name;
#else
        std::error_code e;
        return std::filesystem::read_symlink("/proc/self/exe", e);
#endif
    }
    SetupScreen(SDL_Window* w, SDL_Renderer* r, const std::filesystem::path& folder)
        : window(w), renderer(r), root(folder), out(folder / "data"), bundle(Bundle::of(program())) {
        if (bundle && !bundle->unpacked(root / "setup")) {
            unpacking = true;
            worker = std::thread([this] {
                trouble = bundle->unpack(root / "setup", stopUnpacking, unpackPercent);
                unpacking = false;
            });
        }
        load();
    }
    ~SetupScreen() {
        stopUnpacking = true;
        if (worker.joinable()) worker.join();
        task.stop();
        std::error_code e;   // the tools stay only while there is something to go on with (games.txt, written when it starts)
        if (bundle && (ready || !std::filesystem::exists(root / "setup" / "games.txt", e)))
            for (int n = 0; n < 20; ++n) {
                std::filesystem::remove_all(root / "setup", e);
                if (!std::filesystem::exists(root / "setup", e)) break;
                SDL_Delay(100);   // Windows lets go of a program's files a moment after it ends
            }
    }

    // True when the data is ready; false if the player closes the window.
    bool run() {
        SDL_ShowWindow(window);
        SDL_SetRenderVSync(renderer, 1);
        for (;;) {
            for (SDL_Event e; SDL_PollEvent(&e);)
                if (!event(e)) return false;
            chosen();
            advance();
            if (ready) doing = "Cleaning up";
            int w = 0, h = 0;
            SDL_GetRenderOutputSize(renderer, &w, &h);
            draw(w, h);
            SDL_RenderPresent(renderer);
            if (ready) return true;
            SDL_Delay(8);
        }
    }
private:
    enum class State { Empty, Checking, Good, Bad };
    struct Game { const char *kind, *name, *hint; const char* filter; const char* pattern; std::string path, problem; State state = State::Empty; };
    enum { Start = 3, Close = 4, rowsAll = 5 };

    std::string file(int i) const {
        const auto at = games[size_t(i)].path.find_last_of("/\\");
        return at == std::string::npos ? games[size_t(i)].path : games[size_t(i)].path.substr(at + 1);
    }
    static std::string plain(const std::string& s) {   // the lettering only has ASCII: letters lose their accent, and anything else is a mark
        static constexpr char latin[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";   // U+00C0 to U+00FF
        std::string r;
        for (size_t i = 0; i < s.size(); ++i) {
            const auto c = static_cast<unsigned char>(s[i]);
            if (c < 0x80) r += char(c);
            else if (c == 0xC3 && i + 1 < s.size()) r += latin[static_cast<unsigned char>(s[++i]) & 0x3F];
            else if (c == 0xCC || c == 0xCD) ++i;   // an accent on its own, as macOS writes them
            else if (c >= 0xC0) r += '?';
        }
        return r;
    }
    void load() {   // the ones chosen in an earlier try
        std::ifstream in(root / "setup" / "games.txt", std::ios::binary);
        std::string line;
        for (int i = 0; i < 3 && std::getline(in, line); ++i) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) set(i, line);
        }
    }
    void save() const {
        std::ofstream o(root / "setup" / "games.txt", std::ios::binary);
        for (const auto& g : games) o << (g.state == State::Good ? g.path : "") << '\n';
    }
    void set(int i, const std::string& path) {
        games[size_t(i)].path = path;
        games[size_t(i)].problem.clear();
        games[size_t(i)].state = State::Checking;
        failure.clear();
    }
    void drop(const std::string& path) {   // dragged onto the window: a zip can only be the arcade game; a disc, by its name or place
        std::string low;
        for (const char c : path) low += char(SDL_tolower(static_cast<unsigned char>(c)));
        if (low.size() > 4 && low.ends_with(".zip")) return set(2, path);
        const auto name = low.substr(low.find_last_of("/\\") + 1);
        if (name.find("anthology") != std::string::npos) return set(0, path);
        if (name.find("max") != std::string::npos || name.find("psp") != std::string::npos) return set(1, path);
        std::error_code e;   // the PS2 disc is over 2 GB and the PSP one never is
        const auto size = std::filesystem::file_size(std::filesystem::path(reinterpret_cast<const char8_t*>(path.c_str())), e);
        set(!e && size > 1'900'000'000 ? 0 : 1, path);
    }

    struct Picked { std::mutex lock; int game = -1; std::string path; };   // the dialog can answer from another thread
    static Picked& picked() { static Picked p; return p; }
    void ask(int i) {
        { std::lock_guard l(picked().lock); picked().game = -1; }
        filters[0] = {games[size_t(i)].filter, games[size_t(i)].pattern};
        SDL_ShowOpenFileDialog([](void* which, const char* const* list, int) {
            if (!list || !list[0]) return;
            std::lock_guard l(picked().lock);
            picked().path = list[0];
            picked().game = int(reinterpret_cast<intptr_t>(which));
        }, reinterpret_cast<void*>(intptr_t(i)), window, filters.data(), 1, nullptr, false);
    }
    void chosen() {
        std::lock_guard l(picked().lock);
        if (picked().game >= 0 && !preparing) set(picked().game, picked().path);
        picked().game = -1;
    }

    bool allGood() const { return !unpacking && trouble.empty() && games[0].state == State::Good && games[1].state == State::Good && games[2].state == State::Good; }
    void accept() {
        if (cursor < 3 && !preparing) ask(cursor);
        else if (cursor == Start && !preparing && allGood()) {
            save();
            failure.clear();
            percent = 0;
            doing = "Starting";
            began = SDL_GetTicks();
            preparing = task.start(root / "setup", {"--anthology", games[0].path, "--max", games[1].path, "--arcade", games[2].path, "--out", utf8(out)});
            if (!preparing) failure = std::string("Could not start the preparation: ") + SDL_GetError();
            finished = false;
            sure = false;
        }
    }
    bool leave() {   // false: the window closes. In the middle of the work it asks first
        if (preparing && !sure) { sure = true; return true; }
        task.stop();
        return false;
    }
    bool event(const SDL_Event& e) {
        if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) { task.stop(); return false; }
        if (e.type == SDL_EVENT_DROP_FILE && e.drop.data && !preparing) drop(e.drop.data);
        if (e.type == SDL_EVENT_KEY_DOWN) {
            const auto key = e.key.scancode;
            if (key == SDL_SCANCODE_UP) move(-1);
            else if (key == SDL_SCANCODE_DOWN) move(1);
            else if (key == SDL_SCANCODE_ESCAPE && !e.key.repeat) return leave();
            else if ((key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER || key == SDL_SCANCODE_SPACE) && !e.key.repeat) return press();
        }
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
            if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP) move(-1);
            else if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) move(1);
            else if (e.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH) return press();
        }
        if (e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            const float d = SDL_GetWindowPixelDensity(window);
            const SDL_FPoint p{(e.type == SDL_EVENT_MOUSE_MOTION ? e.motion.x : e.button.x) * d, (e.type == SDL_EVENT_MOUSE_MOTION ? e.motion.y : e.button.y) * d};
            for (int i = 0; i < rowsAll; ++i) if (SDL_PointInRectFloat(&p, &spots[size_t(i)]) && usable(i)) {
                if (cursor != i) sure = false;
                cursor = i;
                if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) return press();
            }
        }
        return true;
    }
    bool usable(int i) const { return i == Close || (!preparing && (i < 3 || allGood())); }
    void move(int by) {
        sure = false;
        for (int n = 0; n < rowsAll; ++n) { cursor = (cursor + by + rowsAll) % rowsAll; if (usable(cursor)) return; }
    }
    bool press() {
        if (cursor == Close) return leave();
        accept();
        return true;
    }

    void advance() {
        if (preparing) {
            const bool on = task.poll([&](const std::string& s) {
                if (s.starts_with("@progress ")) {
                    char* rest = nullptr;
                    percent = std::strtof(s.c_str() + 10, &rest);
                    doing = rest && *rest ? rest + 1 : "";
                } else if (s.starts_with("@error ")) failure = s.substr(7);
                else if (s == "@done") finished = true;
            });
            if (!on) {
                preparing = false;
                if (finished) ready = preparing = true;   // still on the same page, for the last picture
                else if (failure.empty()) failure = "The preparation stopped before the end. See setup_log.txt";
                cursor = Start;
            }
            return;
        }
        if (unpacking) return;   // the files are checked with the tools
        if (worker.joinable()) {
            worker.join();
            if (!trouble.empty()) failure = "Could not unpack the tools: " + trouble;
        }
        if (!trouble.empty()) return;
        if (checking >= 0) {
            auto& g = games[size_t(checking)];
            const bool on = task.poll([&](const std::string& s) {
                if (s.starts_with("@error ")) g.problem = s.substr(7);
                else if (s == "@done") finished = true;
            });
            if (on) return;
            if (g.path == checkingPath) {   // otherwise another one was chosen meanwhile, and it has yet to be looked at
                g.state = finished ? State::Good : State::Bad;
                if (!finished && g.problem.empty()) g.problem = "This file could not be checked";
                if (allGood()) cursor = Start;
            }
            checking = -1;
        }
        for (int i = 0; i < 3; ++i) if (games[size_t(i)].state == State::Checking) {
            checking = i;
            checkingPath = games[size_t(i)].path;
            finished = false;
            if (!task.start(root / "setup", {"--check", games[size_t(i)].kind, checkingPath})) {
                games[size_t(i)].state = State::Bad;
                games[size_t(i)].problem = std::string("Could not check it: ") + SDL_GetError();
                checking = -1;
            }
            break;
        }
    }

    void draw(int w, int h) {
        constexpr int W = 420, H = 226;
        const int k = std::max(1, int(std::min(w * .98f / W, h * .98f / H)));
        const float x0 = std::floor((w - W * k) / 2.f), y0 = std::floor((h - H * k) / 2.f);
        const PixelText t{renderer, k};
        const auto box = [&](float x, float y, float bw, float bh, SDL_Color c) {
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
            const SDL_FRect r{x0 + x * k, y0 + y * k, bw * k, bh * k};
            SDL_RenderFillRect(renderer, &r);
            return r;
        };
        const auto write = [&](float x, float y, const std::string& s, SDL_Color c) { t.draw(x0 + x * k, y0 + y * k, plain(s), c); };
        const auto letters = [](float space) { return size_t(space / PixelText::advance); };
        SDL_SetRenderDrawColor(renderer, 6, 6, 9, 255);
        SDL_RenderClear(renderer);
        box(0, 0, W, H, look.panel);
        box(0, 0, W, 2, look.accent);
        write(12, 11, "HYPER STREET FIGHTER ALPHA MAX", look.text);
        write(W - 12 - 11 * 6, 11, "FIRST SETUP", look.grey);
        box(10, 25, W - 20, 1, look.rule);
        write(12, 32, preparing ? "Preparing the game. This is only done once." : "Choose your own copy of these three games, or drag them here.", look.grey);
        float y = 49;
        for (int i = 0; i < 3; ++i) {
            const auto& g = games[size_t(i)];
            const bool here = cursor == i && !preparing;
            spots[size_t(i)] = box(8, y - 4, W - 16, 27, here ? look.accentDim : SDL_Color{22, 22, 30, 255});
            if (here) box(8, y - 4, 2, 27, look.accent);
            write(16, y, g.name, here ? look.title : look.text);
            const std::string wait = unpacking ? "WAIT " + std::to_string(int(unpackPercent)) + "%" : "CHECKING";
            const char* tag = g.state == State::Good ? "OK" : g.state == State::Bad ? "NO" : g.state == State::Checking ? wait.c_str() : "CHOOSE";
            const auto color = g.state == State::Good ? SDL_Color{120, 220, 130, 255} : g.state == State::Bad ? look.warn : look.grey;
            write(W - 16 - float(SDL_strlen(tag)) * 6, y, tag, color);
            write(16, y + 11, PixelText::cut(plain(g.state == State::Bad ? g.problem : g.path.empty() ? g.hint : file(i)), letters(W - 32)), g.state == State::Bad ? look.warn : look.grey);
            y += 31;
        }
        y += 1;
        if (preparing) {
            write(12, y, PixelText::cut(plain(doing), 52), look.text);
            const auto seconds = (SDL_GetTicks() - began) / 1000;
            char s[48];
            SDL_snprintf(s, sizeof s, "%d%%   %d:%02d", int(percent), int(seconds / 60), int(seconds % 60));
            write(W - 12 - float(SDL_strlen(s)) * 6, y, s, look.title);
            box(12, y + 12, W - 24, 6, look.accentDim);
            box(12, y + 12, (W - 24) * std::min(100.f, percent) / 100.f, 6, look.accent);
            write(12, y + 24, "It takes 10 to 30 minutes. You can use the computer meanwhile.", look.grey);
            spots[Start] = {};
        } else {
            const bool here = cursor == Start, can = allGood();
            spots[Start] = box(8, y - 4, W - 16, 15, here ? look.accent : SDL_Color{22, 22, 30, 255});
            write(16, y, "PREPARE THE GAME", here ? look.onAccent : can ? look.text : look.off);
            const auto lines = failure.empty() ? std::vector<std::string>{"5 GB free are needed while preparing, and 2 GB afterwards.", "Your games are only read. They are not needed to play."}
                                               : PixelText::wrap(plain(failure), letters(W - 24));
            for (size_t i = 0; i < lines.size() && i < 3; ++i) write(12, y + 17 + 10 * float(i), lines[i], failure.empty() ? look.grey : look.warn);
        }
        const bool here = cursor == Close || preparing;
        spots[Close] = box(8, H - 20, W - 16, 15, here ? preparing ? look.accentDim : look.accent : SDL_Color{22, 22, 30, 255});
        write(16, H - 16, preparing ? sure ? "REALLY STOP? NEXT TIME IT GOES ON FROM THE LAST STEP" : "STOP AND CLOSE" : "CLOSE", here ? preparing ? look.title : look.onAccent : look.grey);
    }

    SDL_Window* window;
    SDL_Renderer* renderer;
    std::filesystem::path root, out;
    Look look;
    std::array<Game, 3> games{{
        {"anthology", "STREET FIGHTER ALPHA ANTHOLOGY - PS2, USA", "Disc image, .iso (SLUS-21317)", "PS2 disc image", "iso", {}, {}},
        {"max", "STREET FIGHTER ALPHA 3 MAX - PSP, USA", "Disc image, .iso (ULUS-10062)", "PSP disc image", "iso", {}, {}},
        {"arcade", "STREET FIGHTER ALPHA 3 - ARCADE", "sfa3.zip", "Arcade game", "zip", {}, {}}}};
    std::array<SDL_DialogFileFilter, 1> filters{};
    std::array<SDL_FRect, rowsAll> spots{};
    SetupTask task;
    std::optional<Bundle> bundle;
    std::thread worker;
    std::atomic<bool> unpacking{false}, stopUnpacking{false};
    std::atomic<int> unpackPercent{0};
    std::string trouble;   // what the thread leaves when it ends
    std::string failure, doing, checkingPath;
    float percent = 0;
    uint64_t began = 0;
    int cursor = 0, checking = -1;
    bool preparing = false, finished = false, ready = false, sure = false;
};

} // namespace hypersfa
