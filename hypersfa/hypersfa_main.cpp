// HyperSFAMax: native program for Hyper Street Fighter Alpha MAX.
// Engine: NativeGame from Alpha Anthology (Zer0-NexuS/alpha-anthology-recomp-redux, GPLv3)
// on top of CPS2Recomp. This file only replaces the collection's launcher with a
// plain window: game, pause menu and config.ini.
// Code, comments, on-screen text and .ini values are all in English.
#include "native_game.h"
#include "scene_composition.h"
#include "control_catalog.h"
#include "anthology_timing.h"
#include "audio_output.h"
#include "pad_thread.h"
#include "closing_message.h"
#include "rewind.h"
#include "screen_filter.h"
#include "side_panels.h"
#include "fight_replay.h"
#include "title_exit.h"
#include "config_file.h"
#include "controls_file.h"
#include "stages.h"
#include "training.h"
#include "menu_font.h"
#include "pixel_font.h"
#include "meter.h"
#include "hitboxes.h"
#include "session_log.h"
#include "setup_screen.h"
namespace cps2recomp { extern bool hypersfaDelaySprites; }
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace alpha {
extern void (*hypersfaStep)(cps2recomp::Machine&);   // native_game.cpp (patched): called when a step of the game begins
bool hypersfaArcade = false; // read by native_game.cpp (patched by build_hypersfa.py)
// Y_####.adx track used as the theme of Eagle, Maki, Yun and Ingrid (0 = silence). The audio code reads it
// (patch to hyper_audio_backend.h) when the game asks for the empty theme of a MAX character.
std::array<unsigned, 4> hypersfaThemes{17, 16, 26, 18};         // Birdie, Guy, Gen and Rose: HSFA's own choice
unsigned hypersfaMaxTheme(unsigned first, unsigned second) {
    for (unsigned id : {first, second}) {
        switch (id) {
        case 0x26: return hypersfaThemes[0];
        case 0x27: return hypersfaThemes[1];
        case 0x2D: return hypersfaThemes[2];
        case 0x2E: return hypersfaThemes[3];
        }
    }
    return 0;
}

// Own cries of Eagle, Maki, Yun and Ingrid. The program asks for $4000 + 8 x character + n (+$500 on side 2); here it
// becomes the matching MAX voice. Meaning of n in HSFA (gen_son_max.py): 0 KO, 1-2 pain, 3 strong pain,
// 5-8 other cries. n=4 is the alternate KO: for the other characters it sounds the same as 0. 0 = no cry of its own (mute).
unsigned hypersfaMaxCry(unsigned command) {
    static constexpr struct { unsigned id; uint16_t cry[8]; } fighters[]{
        {0x26, {0x246, 0x247, 0x248, 0x249, 0x246, 0x2A5, 0x2B9, 0x2A4}},
        {0x27, {0x2FF, 0x314, 0x315, 0x316, 0x2FF, 0x31C, 0, 0x31B}},
        {0x2D, {0x37F, 0x39B, 0x39C, 0x39D, 0x37F, 0x3BA, 0, 0x3B9}},
        {0x2E, {0x47B, 0x47F, 0x47F, 0x51A, 0x47B, 0x51A, 0, 0x47F}},
    };
    for (const auto& fighter : fighters)
        for (unsigned side : {0u, 0x500u}) {
            const unsigned cry = command - side - 0x4000 - 8 * fighter.id;
            if (cry < 8 && fighter.cry[cry]) return fighter.cry[cry] + side;
        }
    return command;
}
}

namespace {
#define APP_VERSION "0.2.0"   // also in the window's title and the menu; CHANGELOG.md says what each one brings
#ifdef HYPERSFA_DEV   // build_hypersfa.py --dev
constexpr const char* appTitle = "Hyper Street Fighter Alpha MAX v" APP_VERSION " - DEV";
#else
constexpr const char* appTitle = "Hyper Street Fighter Alpha MAX v" APP_VERSION;
#endif
constexpr uint64_t actionMask = 0x3FF0;   // 6 buttons + Start (catalog bits 4..13)
constexpr uint64_t startBit = 0x400, attackMask = 0x3F0;

// ---------------------------------------------------------------- data
constexpr const char* versionId = "hyper-max";   // name stored in the replays
constexpr const char* dataFiles[] = {"program.bin", "program_extra.bin", "graphics.bin", "tables/carte.txt"};

std::string missingFile(const fs::path& data) {
    for (const auto* f : dataFiles) {
        std::error_code e;
        if (!fs::is_regular_file(data / f, e)) return f;
    }
    return {};
}

// Up to v0.1.0 everything was in data/hyper-max. It is moved to data, file by file and without copying: if that stops
// halfway, the next time goes on. What is already in data is newer, and it is not touched.
void moveInto(const fs::path& from, const fs::path& to) {
    std::error_code e;
    fs::create_directories(to, e);
    std::vector<fs::path> names;
    for (fs::directory_iterator it(from, e), end; !e && it != end; it.increment(e)) names.push_back(it->path().filename());
    for (const auto& n : names) {
        std::error_code no;
        if (!fs::exists(to / n, no)) fs::rename(from / n, to / n, no);
        else if (fs::is_directory(from / n, no) && fs::is_directory(to / n, no)) moveInto(from / n, to / n);
    }
    fs::remove(from, e);   // only if it was left empty
}
fs::path dataFolder(const fs::path& root) {
    const auto data = root / "data", old = data / "hyper-max";
    std::error_code e;
    if (fs::is_directory(old, e)) {
        moveInto(old, data);
        if (!missingFile(data).empty() && missingFile(old).empty()) return old;   // it could not be moved: it is good where it is
    }
    return data;
}

// ---------------------------------------------------------------- menu
using Text = hypersfa::PixelText;
using hypersfa::Look;

enum class Nav { None, Up, Down, Left, Right, Accept, Back, Menu, Before, After };   // Menu: the one that opens the menu; there, it closes it. Before, After: the category

Nav navFromEvent(const SDL_Event& e) {
    if (e.type == SDL_EVENT_KEY_DOWN) {
        switch (e.key.scancode) {
        case SDL_SCANCODE_UP: return Nav::Up;
        case SDL_SCANCODE_DOWN: return Nav::Down;
        case SDL_SCANCODE_LEFT: return Nav::Left;
        case SDL_SCANCODE_RIGHT: return Nav::Right;
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_Z: return Nav::Accept;
        case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_X: return Nav::Back;
        case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_F1: return Nav::Menu;
        case SDL_SCANCODE_Q: case SDL_SCANCODE_PAGEUP: return Nav::Before;
        case SDL_SCANCODE_E: case SDL_SCANCODE_PAGEDOWN: return Nav::After;
        default: return Nav::None;
        }
    }
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return Nav::Up;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return Nav::Down;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return Nav::Left;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return Nav::Right;
        case SDL_GAMEPAD_BUTTON_SOUTH: return Nav::Accept;
        case SDL_GAMEPAD_BUTTON_START: case SDL_GAMEPAD_BUTTON_GUIDE: return Nav::Menu;
        case SDL_GAMEPAD_BUTTON_EAST: case SDL_GAMEPAD_BUTTON_BACK: return Nav::Back;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return Nav::Before;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return Nav::After;
        default: return Nav::None;
        }
    }
    return Nav::None;
}

// ---------------------------------------------------------------- application
// Prologue and map of the grafted Arcade (ff8000 = 2, ff8004 = 4, ff8008 = 2; the VS is ff8008 = 4 and the fight 6, where
// fighters do use low tiles: those are left alone). When going from the map to the VS (and from the prologue to the
// map), the game redraws the portrait for 4 frames with tiles $1112-$13FB without bank bits: in Hyper
// those numbers are Alpha 3 fight sprites ("broken" portrait). F6 dumps: on those screens no other
// sprite uses a tile below $2000 (bank included). They are hidden only there, and only in Hyper MAX.
static bool hyperIntermission = false;
static bool hideStrayPortrait(uint32_t tile, uint16_t) { return hyperIntermission && tile < 0x2000; }

class App {
    SDL_Window* window;
    SDL_Renderer* renderer;
    fs::path root;
    hypersfa::Config config;
    hypersfa::SessionLog log;
    hypersfa::Editable settings, controls;   // config.ini and controls.ini
    rhk::ui::InputMapper input{alpha::controlActions()};
    SDL_AudioStream* audio = nullptr;
    SDL_Texture* texture = nullptr;
    int textureWidth = 0, textureHeight = 0;

    enum class Screen { Stopped, Game, Pause, Training } screen = Screen::Stopped;
    std::string stopped;   // why there is no game on screen (Screen::Stopped)
    // The menu: on the left RESUME, the categories, RESTART GAME and QUIT GAME; on the right, the options of the category.
    enum Category { Practice, Video, Game, Controls, Cheats, Replays, Help, categories };
    enum { Resume = 0, First = 1, Restart = First + categories, Quit, entries };
    int menuLeft = Resume, menuPage = Practice;
    bool menuRight = false, menuReturn = false;   // the cursor is among the options; it was there when the menu was closed
    std::array<int, categories> menuRow{};
    int menuBox = 0;                     // CONTROLS: 0 the keyboard's column, 1 the gamepad's
    int sure = 0;                        // RESTART, QUIT or a row that asks: it was chosen once
    struct Spot { SDL_FRect at; bool right; int index, box; };
    std::vector<Spot> spots;             // for the mouse: where each line was drawn
    Nav heldNav = Nav::None;             // d-pad or stick held: it repeats
    uint64_t heldNext = 0;
    Look look;
    // Training menu (START in Training)
    hypersfa::Training training;
    hypersfa::TrainingOptions& practice = config.practice;
    hypersfa::MoreOptions& more = config.more;
    hypersfa::MoreOptions::Event moreEvent = hypersfa::MoreOptions::NoEvent;
    std::vector<uint16_t> takesKept;     // recordings.bin, as it is on the disk
    hypersfa::TrainingOptions::Action practiceAction = hypersfa::TrainingOptions::None;
    enum class Page { Pause, Training, Dummy, Extra, Response } page = Page::Pause;
    int pageIndex[5]{}, extraPage = 0;
    unsigned rulesBefore = 0;
    hypersfa::MenuFont font;
    bool& attackData = config.attackData;        // ATTACK DATA
    unsigned& keyInput = config.keyInput;        // KEY INPUT: 0 off, 1 type A (held right now), 2 type B (history)
    std::array<uint64_t, 2> keysNow{};
    std::deque<std::pair<uint64_t, int>> keysLog;   // player 1: combination and how many frames it lasted
    int pausedBy = 1;
    hypersfa::TitleExit titleExit;       // EXIT, on the title, asks there
    bool padMenuReady = true;            // SELECT + START opens the menu once, until both are let go
    bool wasTraining = false, trainingHint = false;
    unsigned remapPlayer = 0;
    hypersfa::ScreenFilter screenFilter;
    hypersfa::SidePanels sidePanels;
    hypersfa::SideInfo sideInfo;
    std::string notice;
    uint64_t noticeUntil = 0;
    bool running = true;
    bool showState = false; // F10: game state words (diagnostics)
    // Captures for short-lived glitches: F12 saves the frame, F7 the last 3 s (history),
    // F9 freezes the game and F8 steps one frame. Everything goes to screenshots/ next to the exe.
    bool frozen = false, stepOnce = false;
    std::deque<std::vector<uint32_t>> history;
    int historyWidth = 0, historyHeight = 0;
    static constexpr size_t historyFrames = 180;
    uint64_t gameFrame = 0;   // frames since the game started (capture names, replays)
public:
    bool headless = false, quitAfter = false, rewindHeadless = false;
    int botFighter = -1, botRival = -1, botFights = 1, botFrom = 0;   // --auto-fighter, --auto-rival (Versus), --auto-fights, --auto-from
    hypersfa::StageCheat stage;   // CHEATS > STAGE; not saved: every session starts in AUTO
    uint64_t captureStart = 0, captureEnd = 0, captureEvery = 1;
private:
    fs::path captureDir;
    uint64_t lastCaptured = ~0ull, captured = 0;

    // Replay: every session is recorded (the inputs the game received, frame by frame, and the state it
    // started from). F5 saves it to replays/; when the game closes it stays in replays/last.hrep. With --replay it
    // plays back identically, and can be frozen (F9), stepped (F8) and captured (F12, F7) anywhere.
    using ReplayFrame = hypersfa::ReplayFrame;
    struct Replay {
        std::string version;
        uint8_t arcade = 1;
        std::array<int32_t, 4> themes{};
        std::vector<uint16_t> eeprom;   // Training's recordings there were when it began (the name is of the old format)
        std::vector<ReplayFrame> frames;
    };
    Replay recording, playback;
    bool replaying = false;
    size_t replayPos = 0;
    uint64_t replayPauseAt = 0;      // --replay-pause-at N: freezes on reaching frame N
    const ReplayFrame* feeding = nullptr;
    static constexpr char replayMagic[8] = {'H', 'S', 'F', 'A', 'R', 'E', 'P', '1'};

    bool writeReplay(const Replay& r, const fs::path& file) {
        std::error_code e;
        fs::create_directories(file.parent_path(), e);
        std::ofstream f(file, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        auto put32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
        f.write(replayMagic, 8);
        put32(uint32_t(r.version.size())); f.write(r.version.data(), r.version.size());
        f.put(char(r.arcade));
        for (auto t : r.themes) put32(uint32_t(t));
        put32(uint32_t(r.eeprom.size())); f.write(reinterpret_cast<const char*>(r.eeprom.data()), r.eeprom.size() * 2);
        for (const auto& fr : r.frames) {
            f.write(reinterpret_cast<const char*>(&fr.p1), 8); f.write(reinterpret_cast<const char*>(&fr.p2), 8); f.put(char(fr.flags));
        }
        return bool(f);
    }
    static bool readReplay(const fs::path& file, Replay& r, std::string& error) {
        std::ifstream f(file, std::ios::binary);
        if (!f) { error = "CANNOT OPEN " + file.string(); return false; }
        char magic[8]{};
        f.read(magic, 8);
        if (!std::equal(magic, magic + 8, replayMagic)) { error = "NOT A HYPERSFAMAX REPLAY"; return false; }
        auto get32 = [&]() { uint32_t v = 0; f.read(reinterpret_cast<char*>(&v), 4); return v; };
        const uint32_t n = get32();
        if (n > 64) { error = "BAD REPLAY HEADER"; return false; }
        r.version.resize(n); f.read(r.version.data(), n);
        r.arcade = uint8_t(f.get());
        for (auto& t : r.themes) t = int32_t(get32());
        const uint32_t words = get32();
        if (words > 32768) { error = "BAD REPLAY HEADER"; return false; }
        r.eeprom.resize(words); f.read(reinterpret_cast<char*>(r.eeprom.data()), words * 2);
        ReplayFrame fr{};
        while (f.read(reinterpret_cast<char*>(&fr.p1), 8) && f.read(reinterpret_cast<char*>(&fr.p2), 8)) {
            const int flags = f.get();
            if (flags < 0) break;
            fr.flags = uint8_t(flags);
            r.frames.push_back(fr);
        }
        if (!f.eof() && !f) { error = "REPLAY READ ERROR"; return false; }
        return true;
    }
    // --auto-fighter without --replay: START, START and punches, enough to reach the Arcade's fights
    static Replay arcadeInputs() {
        constexpr uint64_t options = 0x1459ull << 48, start = 0x400, punch = 0x10;   // GAME OPTION at its defaults
        Replay r;
        r.version = "hyper-max";
        r.themes = {17, 16, 26, 18};
        const auto hold = [&](int n, uint64_t keys) { r.frames.insert(r.frames.end(), size_t(n), ReplayFrame{keys | options, 0, 0}); };
        const auto tap = [&](uint64_t keys, int after) { hold(4, keys); hold(12 + after, 0); };
        hold(150, 0); tap(start, 60); tap(start, 200);
        for (int i = 0; i < 8; ++i) tap(punch, 50);
        hold(600, 0);
        return r;
    }
    void saveReplay(bool last) {
        if (recording.frames.size() < 2) { if (!last) say("NOTHING TO SAVE YET"); return; }
        const auto name = last ? std::string("last.hrep") : recording.version + "_" + stamp() + ".hrep";
        const bool ok = writeReplay(recording, root / "replays" / name);
        if (last && ok && !headless) { std::error_code e; fs::remove(current(), e); }
        onDisk = last ? 0 : onDisk;
        log.write((ok ? "replay saved: " : "REPLAY NOT SAVED: ") + name + ", " + std::to_string(recording.frames.size()) + " frames");
        if (!last) say(ok ? "SAVED replays/" + name + " (" + std::to_string(recording.frames.size()) + " FRAMES)" : "REPLAY SAVE FAILED", 5000);
    }
public:
    // --replay FILE
    // The recording is also kept on disk while it is played, second by second: if the program does not close well, the
    // next one leaves it in replays/unfinished.hrep.
    size_t onDisk = 0;                   // frames already there; 0: all of it has to be written
    fs::path current() const { return root / "replays" / "current.hrep"; }
    void keepOnDisk(bool now = false) {
        if (headless || replaying || !game || recording.frames.size() < (now ? 2 : onDisk + 60)) return;
        if (!onDisk) { if (!writeReplay(recording, current())) return; }
        else {
            std::ofstream f(current(), std::ios::binary | std::ios::app);
            for (size_t i = onDisk; i < recording.frames.size(); ++i) {
                const auto& fr = recording.frames[i];
                f.write(reinterpret_cast<const char*>(&fr.p1), 8); f.write(reinterpret_cast<const char*>(&fr.p2), 8); f.put(char(fr.flags));
            }
        }
        onDisk = recording.frames.size();
    }
    void findUnfinished() {              // the session before did not close well
        std::error_code e;
        if (!fs::exists(current(), e)) return;
        const auto to = root / "replays" / "unfinished.hrep";
        fs::remove(to, e);
        fs::rename(current(), to, e);
        if (!e) log.write("the session before did not close well: its recording is replays/unfinished.hrep");
    }
    void startReplay(const fs::path& file, uint64_t pauseAt) {
        if (hypersfa::FightReplay::is(file)) {
            replaying = true;                      // nothing is recorded, and the board's test is not skipped with anybody's buttons
            launch();
            replaying = false;
            if (game && !watchFight(file)) stop(notice);
            return;
        }
        Replay r;
        std::string error;
        if (!readReplay(file, r, error)) { stop(error); return; }
        if (r.version != versionId) { stop("REPLAY FROM ANOTHER GAME: " + r.version); return; }
        playback = std::move(r);
        replaying = true;
        replayPos = 0;
        replayPauseAt = pauseAt;
        launch();
        if (!game) { replaying = false; return; }
        say("REPLAY " + file.filename().string() + ": " + std::to_string(playback.frames.size()) +
            " FRAMES - F9 FREEZE  F8 NEXT FRAME  HOLD TAB: FAST", 6000);
    }
    void startAlone() {
        playback = arcadeInputs();
        replaying = true;
        replayPos = 0;
        launch();
        if (!game) { replaying = false; return; }
        say("PLAYING ALONE - F9 FREEZE  HOLD TAB: FAST", 6000);
    }
private:

    std::shared_ptr<const alpha::Assets> assets;
    std::unique_ptr<alpha::NativeGame> game;
    alpha::WideScene scene;
    bool sceneFresh = false;
    std::vector<uint32_t> picture;
    int pictureWidth = 0, pictureHeight = 0;
    uint64_t epoch = 0, frames = 0, totalFrames = 0;
    rhk::net::Pads lastPads;
    bool blockActions = false;

    void say(std::string text, uint64_t ms = 3000) { if (headless) std::fprintf(stderr, "%s\n", text.c_str()); else if (text != notice) log.write("notice: " + text); notice = std::move(text); noticeUntil = SDL_GetTicks() + ms; }

    void applyVideo() {
        const auto flags = SDL_GetWindowFlags(window);
        const bool was = flags & SDL_WINDOW_FULLSCREEN;
        if (!(flags & SDL_WINDOW_HIDDEN) && was != config.fullscreen) {
            // The window size is stored on entering and restored on leaving: showWindow starts with the display's size.
            if (!was) SDL_GetWindowSize(window, &config.windowWidth, &config.windowHeight);
            SDL_SetWindowFullscreen(window, config.fullscreen);
            SDL_SyncWindow(window);
            if (was) {
                const auto display = SDL_GetDisplayForWindow(window);
                SDL_SetWindowSize(window, config.windowWidth, config.windowHeight);
                SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED_DISPLAY(display), SDL_WINDOWPOS_CENTERED_DISPLAY(display));
                SDL_SyncWindow(window);
            }
        }
        SDL_SetRenderVSync(renderer, config.vsync ? 1 : 0);
    }
    // Shows the window once ready. SDL only applies fullscreen when showing it: starting at window size, a small window and
    // then a white border could be seen. So, while hidden, it takes the display's size first and paints it black.
public:
    void showWindow() {
        const auto black = [this] { SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255); SDL_RenderClear(renderer); SDL_RenderPresent(renderer); };
        SDL_DisplayID display = SDL_GetDisplayForWindow(window);
        if (!display) display = SDL_GetPrimaryDisplay();
        SDL_Rect area{};
        const bool cover = config.fullscreen && SDL_GetDisplayBounds(display, &area);
        if (cover) { SDL_SetWindowSize(window, area.w, area.h); SDL_SetWindowPosition(window, area.x, area.y); }
        SDL_SetWindowFullscreen(window, config.fullscreen);
        SDL_SyncWindow(window);
        black();
        SDL_ShowWindow(window);
        SDL_SyncWindow(window);
        black();
    }
private:
    void applyVolume() { if (audio) SDL_SetAudioStreamGain(audio, config.volume / 100.f); }
    void saveConfig() {
        if (!config.fullscreen) SDL_GetWindowSize(window, &config.windowWidth, &config.windowHeight);
        settings.write(config.text());
    }

    // Training's recordings are kept in recordings.bin
    void loadTakes() {
        std::ifstream f(root / "recordings.bin", std::ios::binary);
        takesKept.clear();
        for (char c[2]; f.read(c, 2) && takesKept.size() < 32768;) takesKept.push_back(uint16_t(uint8_t(c[0]) | uint8_t(c[1]) << 8));
    }
    void saveTakes() {
        if (headless || replaying || !game) return;
        auto now = training.pack();
        if (now == takesKept || now.empty()) return;
        std::string bytes, error;
        for (const auto v : now) { bytes += char(v & 0xFF); bytes += char(v >> 8); }
        if (rhk::ui::atomic_write(root / "recordings.bin", bytes, error)) takesKept = std::move(now);
        else log.write("the recordings could not be saved: " + error);
    }

    // ------------------------------------------------------------ game
    void stop(const std::string& why) {   // no game: explains why; ENTER retries
        if (headless) std::fprintf(stderr, "%s\n", why.c_str());
        log.write("STOPPED: " + why);
        stopped = why;
        screen = Screen::Stopped;
    }
    void launch() {
        const auto data = dataFolder(root);
        if (auto m = missingFile(data); !m.empty()) { stop("MISSING data/" + m); return; }
        try {
            alpha::hypersfaArcade = replaying ? playback.arcade != 0 : config.arcade;
            for (size_t i = 0; i < 4; ++i) alpha::hypersfaThemes[i] = unsigned(replaying ? playback.themes[i] : config.themes[i]);
            assets = std::make_shared<alpha::Assets>(data);
            game = std::make_unique<alpha::NativeGame>(assets);
            // Diagnostics (as in the cps2recomp port): CPS2RECOMP_PC_HISTORY=1 keeps the last 64 places the
            // 68000 went through and prints them when the interpreter meets something that is not an instruction.
            game->machine().cpu.keepHistory = std::getenv("CPS2RECOMP_PC_HISTORY") != nullptr;
            scene = alpha::WideScene{};
            game->machine().video.hideObject = &hideStrayPortrait;
            recording = Replay{};
            onDisk = 0;
            recording.version = versionId;
            recording.arcade = alpha::hypersfaArcade ? 1 : 0;
            for (size_t i = 0; i < 4; ++i) recording.themes[i] = int32_t(alpha::hypersfaThemes[i]);
            gameFrame = 0;
            history.clear();
            rewind.clear();
            rewinding = false;
            frozen = false;
            training = {};
            if (!replaying) loadTakes();
            recording.eeprom = replaying ? playback.eeprom : takesKept;
            training.unpack(recording.eeprom);
            meter.restart();
            hitboxes.clear();
            menuReturn = false;
            playing = this;
            alpha::hypersfaStep = [](cps2recomp::Machine& m) {   // the step before has ended
                if (playing && playing->game && &playing->game->machine() == &m) playing->meter.step(m, uint8_t(m.Read8(0xFF8081) - 1));
            };
            fight = {};
            fightPhase = 0;
            rulesBefore = 0;
            practiceAction = hypersfa::TrainingOptions::None;
            wasTraining = false;
            skipBoot();
        } catch (const std::exception& e) {
            game.reset();
            stop(std::string("CANNOT START: ") + e.what());
            return;
        }
        SDL_DestroyAudioStream(audio);
        SDL_AudioSpec spec{SDL_AUDIO_S16, 2, 48000};   // the PS2 audio
        audio = headless ? nullptr : SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (audio) {
            SDL_SetAudioStreamFrequencyRatio(audio, float(alpha::gameRateHz / cps2recomp::Machine::kFramesPerSecond));
            applyVolume();
            SDL_ResumeAudioStreamDevice(audio);
        }
        saveConfig();
        log.write("the game starts" + std::string(audio ? "" : " (NO SOUND: " + std::string(SDL_GetError()) + ")"));
        screen = Screen::Game;
        restartClock();
        blockActions = true;
        if (!std::filesystem::is_directory(data / "audio")) say("NO AUDIO FOLDER: SILENT", 4000);
    }
    // The board spends 47 frames (0.8 s) on its self-test before the title. They run in one go, neither drawn nor heard:
    // the game does the same as always (and it is in the replay), but the first thing seen is the title.
    void skipBoot() {
        if (headless || (replaying && replayPauseAt && replayPauseAt <= bootFrames)) return;
        while (gameFrame < bootFrames) {
            if (replaying) {
                if (replayPos >= playback.frames.size()) return;
                feeding = &playback.frames[replayPos++];
            }
            struct Done { const ReplayFrame*& f; ~Done() { f = nullptr; } } done{feeding};
            step({});
            ++totalFrames;
        }
    }
    static constexpr uint64_t bootFrames = 47;
    void closeGame() {
        stopWatching();
        if (game && !replaying) { saveReplay(true); training.keep(); saveTakes(); }
        replaying = false;
        frozen = rewinding = false;
        rewind.clear();
        game.reset();
        assets.reset();
        if (audio) { SDL_DestroyAudioStream(audio); audio = nullptr; }
        picture.clear();
        screen = Screen::Stopped;
    }
    void restartClock() { epoch = SDL_GetTicksNS(); frames = 0; if (audio) SDL_ClearAudioStream(audio); }

    // 16:9 except in Arcade (title cursor at 0), which is 4:3 with aspect = mixed.
    bool wideNow() const {
        if (!config.wide || !game) return false;
        return config.arcadeWide || game->machine().Read8(assets->modeCursor()) != 0;
    }
    bool openTraining = false, startHeld[2]{};
    bool steppedWide = false;   // how the last frame was drawn
    // When leaving the select screen (or the previous fight), the game clears the background but takes a few frames to change
    // the sprite list: the character grid was left alone over black. Until the list changes, those frames are black.
    hypersfa::ClosingMessage closingMessage;   // THANK YOU, at the end of the endings
    bool leftovers = false, leftoversShown = false, wasStory = false;
    uint64_t leftoverList = 0;
    void hideLeftovers() {
        leftoversShown = leftovers;   // the new list only shows on the next frame
        auto& m = game->machine();
        const bool story = m.Read16(0xff8000) == 2 && m.Read16(0xff8004) == 4 && m.Read16(0xff8008) == 2 && m.Read16(0xff800c) == 0;
        uint64_t hash = 1469598103934665603ull;
        if (story) {
            const uint8_t* list = m.ObjectsToCome();
            for (int n = 0; n < 0x400 * 8; ++n) {
                if (n % 8 == 2 && list[n] >= 0x80) break;
                hash = (hash ^ list[n]) * 1099511628211ull;
            }
        }
        if (story && !wasStory) { leftovers = true; leftoverList = hash; }
        else if (!story || hash != leftoverList) leftovers = false;
        wasStory = story;
    }
    int swapHold = 0;

    // ------------------------------------------------------------ rewind (rewind.h)
    hypersfa::FrameMeter meter;
    hypersfa::Hitboxes hitboxes;
    static inline App* playing = nullptr;   // for the engine's call at every step
    struct Session {   // what the port knows of the game outside it
        rhk::net::Pads lastPads;
        int swapHold;
        unsigned rulesBefore;
        hypersfa::Training training;
        std::array<uint64_t, 2> keysNow;
        std::deque<std::pair<uint64_t, int>> keysLog;
        bool leftovers, leftoversShown, wasStory;
        uint64_t leftoverList;
        hypersfa::FrameMeter meter;
        hypersfa::Hitboxes hitboxes;
        hypersfa::SideInfo sideInfo;
    };
    hypersfa::Rewind<Session> rewind;
    enum class Again { No, Blind, Drawn } again = Again::No;   // frames played before: neither recorded nor heard
    bool rewinding = false;
    uint64_t rewoundFrom = 0;
    int rewindShown = 0, rewindSpeed = 1;
    Session session() const { return {lastPads, swapHold, rulesBefore, training, keysNow, keysLog, leftovers, leftoversShown, wasStory, leftoverList, meter, hitboxes, sideInfo}; }
    void session(Session&& s) {
        lastPads = s.lastPads; swapHold = s.swapHold; rulesBefore = s.rulesBefore; training = std::move(s.training);
        keysNow = s.keysNow; keysLog = std::move(s.keysLog);
        leftovers = s.leftovers; leftoversShown = s.leftoversShown; wasStory = s.wasStory; leftoverList = s.leftoverList;
        meter = s.meter;
        hitboxes = std::move(s.hitboxes);
        sideInfo = std::move(s.sideInfo);
    }
    const std::vector<ReplayFrame>& played() const { return watch.on && watch.side >= 0 ? watch.mine : replaying ? playback.frames : recording.frames; }
    void keepPoint() {
        if (!config.rewind || (headless && !rewindHeadless) || botFighter >= 0 || gameFrame < bootFrames) return;
        rewind.note(gameFrame, closingMessage);
        if (gameFrame % rewind.every && swapHold != 1) return;   // 1: the stage just changed, and doing it again takes long
        try { rewind.take(gameFrame, *game, session()); }
        catch (const std::exception&) {}   // the sound cannot be saved while it lets go of a theme: the next point will do
    }
    // Leaves the game, and the picture, as they were at that frame.
    void showFrame(uint64_t frame) {
        Session s;
        gameFrame = rewind.load(frame, *game, s);
        session(std::move(s));
        struct Done { const ReplayFrame*& f; Again& a; ~Done() { f = nullptr; a = Again::No; } } done{feeding, again};
        while (gameFrame < frame) {
            again = gameFrame + 1 < frame ? Again::Blind : Again::Drawn;
            if (again == Again::Drawn) rewind.recall(gameFrame, closingMessage);
            const ReplayFrame input = played()[gameFrame];
            feeding = &input;
            const bool held = swapHold > 0;
            step({});
            if (held || swapHold) sceneFresh = false;   // CHANGE STAGE NOW was not drawn: the picture before stays
        }
        rewind.forget(frame);
        if (replaying) replayPos = size_t(gameFrame);
        refreshPicture();
    }
    bool rewindAsked() const {
        if (!config.rewind || !game || replaying && botFighter >= 0) return false;
        const bool* keys = SDL_GetKeyboardState(nullptr);
        if (rewindKeys.key && keys[rewindKeys.key] && !(SDL_GetModState() & SDL_KMOD_ALT)) return true;
        const auto [kind, code] = rewindKeys.button;
        for (unsigned p = 0; kind != rhk::ui::PadKind::None && p < 2; ++p) {
            auto* pad = input.device(p);
            if (!pad) continue;
            if (kind == rhk::ui::PadKind::Button) { if (padhub::GetGamepadButton(pad, SDL_GamepadButton(code))) return true; }
            else if (kind != rhk::ui::PadKind::Direction) {
                const int stick = padhub::GetGamepadAxis(pad, SDL_GamepadAxis(code));
                if ((kind == rhk::ui::PadKind::AxisPositive ? stick : -stick) > input.deadzone()) return true;
            }
        }
        return false;
    }
    // One turn of the program with the rewind held: as fast as it was played for two seconds, then two and four times faster.
    void goBack() {
        if (!rewinding) {
            if (!rewind.oldest() || rewind.oldest() >= gameFrame) return;
            rewinding = true;
            rewoundFrom = gameFrame;
            rewindShown = 0;
            restartClock();
            if (audio) SDL_ClearAudioStream(audio);
        }
        int due = 0;
        while (due < 4 && alpha::gameTimeNs(frames + 1) <= SDL_GetTicksNS() - epoch) { ++frames; ++due; }
        if (due == 4) restartClock();
        if (!due) return;
        rewindShown += due;
        rewindSpeed = rewindShown < 120 ? 1 : rewindShown < 300 ? 2 : 4;
        const uint64_t back = uint64_t(due) * rewindSpeed;
        const uint64_t to = std::max(rewind.oldest(), gameFrame > back ? gameFrame - back : 0);
        if (to >= gameFrame) return;
        try { showFrame(to); }
        catch (const std::exception& e) { closeGame(); stop(std::string("GAME STOPPED: ") + e.what()); }
    }
    void letGo() {   // the game goes on from here; what came after is forgotten
        rewinding = false;
        if (!game) return;
        if (!replaying) recording.frames.resize(size_t(gameFrame));
        if (!replaying) fightAfterRewind();
        watch.ended = false;
        onDisk = 0;
        log.write("REWIND: from frame " + std::to_string(rewoundFrom) + " to " + std::to_string(gameFrame));
        blockActions = true;
        restartClock();
    }

    // ------------------------------------------------------------ the fights (fight_replay.h)
    // From the VS screen on, the fight being played is noted; when it ends, it goes to replays\recent.
    struct FightNow { bool on = false, over = false; uint64_t from = 0, until = 0; std::array<int, 2> wins{}; hypersfa::FightReplay about; fs::path file; } fight;
    unsigned fightPhase = 0;
    static unsigned phaseOf(cps2recomp::Machine& m) { return m.Read16(0xFF8000) == 2 && m.Read16(0xFF8004) == 4 ? m.Read16(0xFF8008) : 0; }
    void noteFight() {
        if (headless || replaying) return;
        auto& m = game->machine();
        const unsigned phase = phaseOf(m);
        if (phase == 4 && fightPhase != 4) {
            fight = {};
            fight.on = true;
            fight.from = gameFrame;
            auto& r = fight.about;
            r.keep(*game);
            r.drawing = alpha::hypersfaSceneSave();
            const auto note = alpha::hypersfaSceneNote();
            std::copy(note.begin(), note.end(), r.scene.begin());
            r.takes = training.pack();
            r.rules = rulesBefore;
            r.arcade = recording.arcade;
            r.themes = recording.themes;
        } else if (fight.on) {
            if (phase == 6 && fightPhase != 6) {     // who plays: whoever loses is no longer there at the end
                for (int s = 0; s < 2; ++s) fight.wins[size_t(s)] = sideInfo.sides[size_t(s)].wins;
                fight.about.humans = m.Read8(0xFF80AD) & 3;
            }
            if (!fight.over && phase == 8) {
                fight.over = true;
                fight.until = gameFrame + 300;       // the winner's pose, and what they say
                for (int s = 0; s < 2; ++s) if (sideInfo.sides[size_t(s)].wins > fight.wins[size_t(s)]) fight.about.winner = uint8_t(s + 1);
            } else if (fight.over && (phase != 8 || gameFrame >= fight.until)) {
                fight.on = false;
                if (config.fights) writeFight(false);
            } else if (!phase) fight.on = false;     // it was left half way
        }
        fightPhase = phase;
    }
    void fightAfterRewind() {   // the fight goes on from here, although it had ended, or it has not begun
        const unsigned phase = phaseOf(game->machine());
        if (!fight.from) return;
        fight.on = gameFrame >= fight.from && phase >= 4;
        fight.over = phase == 8;
        if (!fight.over) fight.about.winner = 0;
        fightPhase = phase;
    }
    bool writeFight(bool saved) {
        auto r = fight.about;
        r.when = stamp();
        for (size_t s = 0; s < 2; ++s) { r.names[s] = sideInfo.sides[s].name; r.styles[s] = sideInfo.sides[s].style; }
        if (r.names[0].empty() || r.names[1].empty() || recording.frames.size() <= fight.from) return false;
        r.frames.assign(recording.frames.begin() + ptrdiff_t(fight.from), recording.frames.end());
        r.length = uint32_t(r.frames.size());
        const auto folder = saved ? root / "replays" : hypersfa::FightList::recentFolder(root / "replays");
        const auto file = folder / (r.when + "_" + r.names[0] + "-" + r.names[1] + ".hrep");
        try { r.write(file); }
        catch (const std::exception& e) { log.write(std::string("THE FIGHT WAS NOT SAVED: ") + e.what()); return false; }
        fight.file = file;
        log.write("fight saved: " + r.title() + ", " + std::to_string(r.length) + " frames");
        if (!saved && config.fights == hypersfa::FightList::Recent) hypersfa::FightList::trim(root / "replays");
        return true;
    }
    void saveFight() {   // F5: the one being fought, as far as it has gone, or the last one
        if (!fight.on && !fight.file.empty()) {
            std::error_code e;
            const auto to = root / "replays" / fight.file.filename();
            if (fight.file != to) fs::rename(fight.file, to, e);
            if (!e) fight.file = to;
            say(e ? "THE LAST FIGHT IS NO LONGER THERE" : "SAVED IN REPLAYS: THE LAST FIGHT", 4000);
        } else if (!fight.on || phaseOf(game->machine()) < 6) say("THERE IS NO FIGHT TO SAVE YET", 3000);
        else say(writeFight(true) ? "SAVED IN REPLAYS: THE FIGHT SO FAR" : "THE FIGHT COULD NOT BE SAVED", 4000);
    }

    // A moment of the game, whole: to come back to it.
    struct Moment {
        alpha::NativeGame::Snapshot state;
        std::vector<uint8_t> drawing;
        std::array<int, 3> note{};
        hypersfa::ClosingMessage::State closing{};
        std::shared_ptr<Session> session;
        uint64_t frame = 0;
        bool wide = false;
        std::vector<uint32_t> picture;
        int width = 0, height = 0;
    };
    Moment moment() const {
        Moment t;
        game->snapshot(t.state);
        t.drawing = alpha::hypersfaSceneSave();
        t.note = alpha::hypersfaSceneNote();
        t.closing = closingMessage.state();
        t.session = std::make_shared<Session>(session());
        t.frame = gameFrame; t.wide = steppedWide;
        t.picture = picture; t.width = pictureWidth; t.height = pictureHeight;
        return t;
    }
    void go(const Moment& t) {
        auto state = t.state;
        game->restore(state);
        alpha::hypersfaSceneLoad(t.drawing);
        alpha::hypersfaSceneNote(t.note);
        closingMessage.state(t.closing);
        session(Session(*t.session));
        gameFrame = t.frame; steppedWide = t.wide;
        picture = t.picture; pictureWidth = t.width; pictureHeight = t.height;
        sceneFresh = false;
        rewinding = false;
        if (audio) SDL_ClearAudioStream(audio);
    }

    // Watching one. The game being played is put aside, and comes back afterwards. At any moment one of the two sides can be
    // taken: that one is played, and the other does what it did; the computer, instead, answers.
    static constexpr uint64_t watchStart = 60;   // the frames of the board's test are counted, as in any session
    struct Watch {
        bool on = false, paused = false, ended = false, fast = false;
        hypersfa::FightReplay about;
        int side = -1;                           // taken: 0 or 1
        uint64_t ready = 0, held = 0;            // until when GET READY is there; since when START is held
        Moment from;                             // where it was taken
        std::vector<ReplayFrame> mine;           // what has been played since
        ReplayFrame frame{};
        uint64_t keys = 0, shownUntil = 0;
    } watch;
    struct Away { Moment moment; Replay recording; hypersfa::Rewind<Session> rewind; FightNow fight; size_t onDisk = 0; unsigned fightPhase = 0; };
    std::unique_ptr<Away> away;
    bool watchFight(const fs::path& file) {
        if (!game || (replaying && !watch.on)) return false;
        hypersfa::FightReplay r;
        try {
            r = hypersfa::FightReplay::read(file, true);
            if (r.frames.size() < 2) throw std::runtime_error("IT IS EMPTY");
            if ((r.arcade != 0) != alpha::hypersfaArcade) throw std::runtime_error(std::string("IT NEEDS ARCADE MODE ") + (r.arcade ? "ON" : "OFF"));
            if (!watch.on) {
                away = std::make_unique<Away>();
                away->moment = moment();
                away->recording = std::move(recording); away->rewind = std::move(rewind); away->fight = std::move(fight);
                away->onDisk = onDisk; away->fightPhase = fightPhase;
            }
            watch = {};
            watch.on = true;
            watch.about = std::move(r);
            replaying = true;
            playback = {};
            playback.frames.assign(size_t(watchStart), ReplayFrame{});
            playback.frames.insert(playback.frames.end(), watch.about.frames.begin(), watch.about.frames.end());
            watch.about.frames.clear();
            for (size_t i = 0; i < 4; ++i) alpha::hypersfaThemes[i] = unsigned(watch.about.themes[i]);
            watchFromStart();
        } catch (const std::exception& e) {
            log.write(std::string("replay: ") + e.what());
            if (watch.on) stopWatching();
            const std::string why = e.what();     // in capitals, the ones for the player
            say("IT CANNOT BE WATCHED: " + (why.empty() || std::islower(static_cast<unsigned char>(why[0])) ? std::string("THE FILE IS DAMAGED") : why == "Invalid state" ? std::string("IT IS FROM ANOTHER VERSION, OR FROM OTHER GAME DATA") : why), 5000);
            return false;
        }
        log.write("watching " + watch.about.title() + ", " + std::to_string(playback.frames.size() - watchStart) + " frames");
        watch.shownUntil = SDL_GetTicks() + 6000;
        if (screen != Screen::Game) resume();
        menuReturn = false;
        noticeUntil = 0;
        return true;
    }
    void watchFromStart() {
        watch.about.restore(*game);
        alpha::hypersfaSceneLoad(watch.about.drawing);
        alpha::hypersfaSceneNote({watch.about.scene[0], watch.about.scene[1], watch.about.scene[2]});
        closingMessage.state({0, 0});
        rewind.clear();
        rewinding = false;
        lastPads = {};
        swapHold = 0;
        rulesBefore = watch.about.rules;
        training = {};
        training.unpack(watch.about.takes);
        keysNow = {}; keysLog.clear();
        leftovers = leftoversShown = wasStory = false;
        meter.restart();
        hitboxes.clear();
        sideInfo = {};
        gameFrame = watchStart;
        replayPos = size_t(watchStart);
        watch.side = -1; watch.ended = watch.paused = false;
        if (audio) SDL_ClearAudioStream(audio);
    }
    void stopWatching() {
        if (!watch.on) return;
        log.write("no longer watching");
        watch = {};
        replaying = false;
        playback = {};
        frozen = false;
        if (!away) return;
        recording = std::move(away->recording); rewind = std::move(away->rewind); fight = std::move(away->fight);
        onDisk = away->onDisk; fightPhase = away->fightPhase;
        for (size_t i = 0; i < 4; ++i) alpha::hypersfaThemes[i] = unsigned(recording.themes[i]);
        go(away->moment);
        away.reset();
        blockActions = true;
        restartClock();
    }
    void seek(uint64_t to) {   // back with the rewind if it gets there, or from the beginning; forward, without drawing
        to = std::clamp<uint64_t>(to, watchStart + 3, playback.frames.size());
        const bool paused = watch.paused;
        if (to < gameFrame && rewind.oldest() && rewind.oldest() <= to) showFrame(to);
        else {
            if (to < gameFrame) watchFromStart();
            struct Done { const ReplayFrame*& f; Again& a; ~Done() { f = nullptr; a = Again::No; } } done{feeding, again};
            while (gameFrame < to) {
                again = gameFrame + 1 < to ? Again::Blind : Again::Drawn;
                const ReplayFrame input = playback.frames[size_t(gameFrame)];
                feeding = &input;
                step({});
                keepPoint();
            }
            replayPos = size_t(gameFrame);
            refreshPicture();
        }
        watch.paused = paused;
        watch.ended = false;
        if (audio) SDL_ClearAudioStream(audio);
        restartClock();
    }
    void take(int side) {
        if (!(watch.about.humans >> side & 1)) { say(std::string(side ? "2P" : "1P") + " WAS THE COMPUTER: IT CANNOT BE TAKEN", 3000); return; }
        if (gameFrame >= playback.frames.size()) return;
        watch.from = moment();
        watch.side = side;
        takeAgain();
        say(std::string("YOU ARE ") + (side ? "2P" : "1P"), 1500);
    }
    void takeAgain() {
        go(watch.from);
        rewind.clear();
        watch.mine.assign(playback.frames.begin(), playback.frames.begin() + ptrdiff_t(gameFrame));
        watch.ready = SDL_GetTicks() + 1000;
        watch.held = 0;
        watch.paused = watch.ended = false;
        watch.shownUntil = SDL_GetTicks() + 6000;
    }
    // Once a turn of the program: what is pressed while watching. False: the picture does not move.
    bool watchTurn() {
        const uint64_t keys = headless ? 0 : input.sample(0) | input.sample(1), now = keys & ~watch.keys;
        watch.keys = keys;
        const auto still = [this] { restartClock(); return false; };
        if (blockActions) { if (!(keys & 0x3FFF)) blockActions = false; return !(watch.paused || watch.ended) || still(); }
        if (watch.side >= 0) {
            if (keys & startBit) {                   // let go: again from there; held: back to the replay
                if (!watch.held) watch.held = SDL_GetTicks();
                else if (SDL_GetTicks() - watch.held > 600) {
                    go(watch.from);
                    rewind.clear();
                    watch.side = -1; watch.ready = watch.held = 0; watch.paused = true;
                    blockActions = true;
                    watch.shownUntil = SDL_GetTicks() + 3000;
                    return still();
                }
            } else if (watch.held) { takeAgain(); return still(); }
            return true;
        }
        if (now & 0x3FFF) watch.shownUntil = SDL_GetTicks() + 3000;
        watch.fast = keys >> 6 & 1;
        if (now & startBit) { if (watch.ended) { watchFromStart(); watch.shownUntil = SDL_GetTicks() + 3000; } else watch.paused = !watch.paused; restartClock(); }
        else if (now & 1) seek(gameFrame + 300);
        else if (now & 2) seek(gameFrame > watchStart + 300 ? gameFrame - 300 : watchStart);
        else if (now >> 4 & 1) take(0);
        else if (now >> 5 & 1) take(1);
        else if (now >> 7 & 1) { stopWatching(); pause(); menuReturn = false; enterCategory(Replays); return false; }
        return !(watch.paused || watch.ended) || still();
    }
    // What the game receives in the next frame. False: there is nothing more.
    bool watchInput() {
        constexpr uint64_t held = 0x3FFF;            // directions and buttons; the rest are the options of then
        const size_t at = size_t(gameFrame);
        const bool more = at < playback.frames.size();
        if (watch.side < 0) {
            if (!more) {
                watch.ended = true;
                if (quitAfter) running = false;
                return false;
            }
            watch.frame = playback.frames[at];
            return true;
        }
        if (SDL_GetTicks() < watch.ready) return false;
        if (watch.ready) { watch.ready = 0; restartClock(); }
        watch.frame = more ? playback.frames[at] : playback.frames.back();
        if (!more) { watch.frame.p1 &= ~held; watch.frame.p2 &= ~held; }   // what the other did has ended: it stays still
        auto& own = watch.side ? watch.frame.p2 : watch.frame.p1;
        own = (own & ~held) | ((input.sample(0) | input.sample(1)) & held & ~startBit);
        watch.mine.resize(at);
        watch.mine.push_back(watch.frame);
        return true;
    }

    void step(rhk::net::Pads pads) {
        if (feeding) {
            pads.p1 = feeding->p1; pads.p2 = feeding->p2; blockActions = false;
            if (again == Again::No && !watch.on && !(pads.p1 & hypersfa::StageCheat::mask)) pads.p1 |= stage.bits();   // --stage, over a replay that doesn't choose one
        }
        else if (blockActions) {
            if (!((pads.p1 | pads.p2) & actionMask)) blockActions = false;
            else { pads.p1 &= ~actionMask; pads.p2 &= ~actionMask; }
        }
        if (!feeding) {
            practice.put(pads.p2, practiceAction);
            pads.p1 = (pads.p1 & hypersfa::TrainingOptions::keep) | config.rules.bits() | stage.bits() | more.bits(gameFrame, moreEvent);
            moreEvent = hypersfa::MoreOptions::NoEvent;
            stage.loadNow = stage.swapNow = false;
            practiceAction = hypersfa::TrainingOptions::None;
            // In Training, START opens the menu. With an attack held it goes to the game: there START is the taunt.
            if (hypersfa::Training::active(game->machine()))
                for (int side = 0; side < 2; ++side) {
                    auto& pad = side ? pads.p2 : pads.p1;
                    if (!(pad & startBit) || (pad & attackMask)) continue;
                    if (!((side ? lastPads.p2 : lastPads.p1) & startBit)) { openTraining = true; pausedBy = side + 1; }
                    pad &= ~startBit;
                    startHeld[side] = true;
                }
        }
        const auto pressed = (pads.p1 & ~lastPads.p1) | (pads.p2 & ~lastPads.p2);
        lastPads = pads;
        for (int side = 0; side < 2; ++side) if (startHeld[side]) { (side ? lastPads.p2 : lastPads.p1) |= startBit; startHeld[side] = false; }
        auto& m = game->machine();
        const bool wide = feeding && feeding != &botInput ? (feeding->flags & 1) != 0 : wideNow();   // a replay keeps its own
        // EXIT on the title (cursor 6): the game does not get to know, it is asked first (title_exit.h)
        if (m.Read16(0xFF8000) == 4 && m.Read8(assets->modeCursor()) == 6) {
            const bool chosen = pressed & (attackMask | startBit), asking = titleExit.on;
            if (chosen && feeding) { running = false; return; }
            if (chosen && asking && titleExit.yes) { log.write("EXIT, ON THE TITLE"); running = false; return; }
            if (chosen && asking) { titleExit.on = false; blockActions = true; }
            else if (chosen) titleExit.ask();
            else if (asking && (pressed & 0xF)) titleExit.yes = !titleExit.yes;
            if (chosen || asking) { constexpr uint64_t buttons = 0x3FFF; pads.p1 &= ~buttons; pads.p2 &= ~buttons; }
        } else titleExit.on = false;
        if (!replaying && again == Again::No) recording.frames.push_back({pads.p1, pads.p2, uint8_t(wide ? 1 : 0)});
        ++gameFrame;
        hyperIntermission = m.Read16(0xff8000) == 2 && m.Read16(0xff8004) == 4 && m.Read16(0xff8008) == 2;
        steppedWide = wide;
        game->wideGameplay(steppedWide);
        m.video.wide.side = 0;
        // On the select screen, sprites wait one frame for their colors (see widescreen_patch.py).
        cps2recomp::hypersfaDelaySprites = m.Read16(0xff8000) == 2 && m.Read16(0xff8004) == 2;
        hypersfa::GameOptions::apply(m, pads.p1, rulesBefore);
        // the frame drawn now still has the sprites and scroll of the previous one: the last picture stays for two frames
        const auto kept = meter;
        if (const auto* asked = hypersfa::StageCheat::asked(m, pads.p1); asked && hypersfa::StageSwap::run(*game, assets, *asked, pads.p1 & ~(hypersfa::StageCheat::mask | hypersfa::MoreOptions::mask | actionMask))) { swapHold = 2; meter = kept; if (again == Again::No) log.write("CHANGE STAGE NOW: " + stage.label() + ", frame " + std::to_string(gameFrame)); }
        m.drawing = !swapHold && again != Again::Blind;
        hypersfa::StageCheat::apply(m, pads.p1);
        const auto fed = training.before(m, pads);
        noteKeys(fed);
        sideInfo.before(m);
        auto out = swapHold ? game->step(fed) : again == Again::Blind ? alpha::hypersfaBlindStep(*game, fed) : scene.step(*game, fed);
        if (swapHold) --swapHold;
        sideInfo.after(m, fed.p1, fed.p2);
        training.after(m);
        if (!feeding && more.rival && hypersfa::Cheats::arcade(m) && m.Read16(0xFF8008) == 2 && hypersfa::Cheats::character(m, m.Read8(0xFF8903)) == more.rival - 1) more.rival = 0;   // here it is
        meter.step(m, m.Read8(0xFF8081));
        hitboxes.note(m);
        sceneFresh = true;
        hideLeftovers();
        // OPTION: the original PS2 menu is not integrated; the native task returns to the title.
        if (again != Again::No) return;
        queueAudio(out.audio);
        keepPoint();
        noteFight();
    }
    void noteKeys(const rhk::net::Pads& fed) {
        constexpr uint64_t shown = 0x3FF;   // directions and the 6 attacks
        keysNow = {fed.p1 & shown, fed.p2 & shown};
        if (keysLog.empty() || keysLog.front().first != keysNow[0]) keysLog.push_front({keysNow[0], 0});
        keysLog.front().second = std::min(keysLog.front().second + 1, 999);
        if (keysLog.size() > 14) keysLog.pop_back();
    }
    void queueAudio(std::vector<int16_t>& samples) {
        if (!audio || samples.empty()) return;
        alpha::ProcessAudioOutput(samples, false, 100);
        // Avoids building up latency if the audio falls behind (max. ~200 ms queued).
        if (SDL_GetAudioStreamQueued(audio) < 48000 * 4 / 5)
            SDL_PutAudioStreamData(audio, samples.data(), int(samples.size() * sizeof(int16_t)));
    }

    // Automatic review (--auto-fighter ID [--auto-fights N]): the inputs (a replay's, or our own) are only used to reach the
    // character select; there fighter ID (hex) is picked and it then plays by itself: P1 life fixed and a rival with 1 point,
    // to go through prologue, map, VS, fight and victory. Not meant for playing or for measuring damage.
    int botSeen = 0, botIdle = 0;
    ReplayFrame botInput;
    int botLast = -1;
    // --auto-from N: the game picks the first rival in its list who is not marked as beaten in $FF8540 (32 bits, words
    // swapped) and $FF8544 (from $20 on). Marking the first ones takes the Arcade to fight N after the current one.
    void skipRivals(int count) {
        auto& m = game->machine();
        uint32_t low = uint32_t(m.Read16(0xFF8542)) << 16 | m.Read16(0xFF8540), high = m.Read16(0xFF8544);
        for (int i = 0; i < count; ++i) {
            const unsigned id = m.Read8(0xFF4B2Eu + (unsigned(i) ^ 1));
            if (id < 0x20) low |= 1u << id; else if (id < 0x30) high |= 1u << (id - 0x20);
        }
        m.Write16(0xFF8540, uint16_t(low)); m.Write16(0xFF8542, uint16_t(low >> 16)); m.Write16(0xFF8544, uint16_t(high));
    }
    bool botFrame() {
        auto& m = game->machine();
        botInput = {};
        // the ID can also be an older version ($30-$7F): the character it belongs to comes from the program's own table
        const auto character = [&](unsigned version) { return m.Read8((0xD61C0 + (version & 0x7F)) ^ 1); };
        const auto id = uint8_t(botFighter);
        const unsigned main1 = m.Read16(0xFF8000), main2 = m.Read16(0xFF8004), phase = m.Read16(0xFF8008), sub = m.Read16(0xFF800C);
        const bool picking = main1 == 2 && main2 == 2;
        if (main1 == 2 && main2 == 4 && phase <= 4) {   // the select screen sets the version after choosing the style
            m.Write8(0xFF8503, id); m.Write8(0xFF8517, character(id));
            if (botRival >= 0) { m.Write8(0xFF8903, uint8_t(botRival)); m.Write8(0xFF8917, character(unsigned(botRival))); }
        }
        if (!botSeen && !(main1 == 2 && main2 == 4)) {
            if (replayPos < playback.frames.size()) botInput = playback.frames[replayPos++];
            if (picking && phase == 4 && ((m.Read16(0xFF8516) & 0xFF) || (botRival >= 0 && sub == 2))) { m.Write8(0xFF8503, id); m.Write8(0xFF8517, character(id)); }
            if (botRival >= 0 && picking && phase == 4 && sub == 2) { m.Write8(0xFF8903, uint8_t(botRival)); m.Write8(0xFF8917, character(unsigned(botRival))); }
            return true;
        }
        const int now = int(main2 << 8 | phase);
        if (main1 == 2 && main2 == 4 && phase == 2 && botLast != now) ++botSeen;
        botLast = now;
        if (botSeen > botFights || main1 != 2 || (botRival >= 0 && main2 != 4 && ++botIdle > 400)) return false;
        if (main2 == 4 && phase == 6 && sub == 6) {   // fight
            if (botFrom > 1 && m.Read8(0xFF4201) == 0) skipRivals(botFrom - 1);
            if (int16_t(m.Read16(0xFF8450)) >= 0) { m.Write16(0xFF8450, 144); m.Write16(0xFF8452, 144); }
            // the rival is player 2; in the fight against Juni and Juli they are the third and fourth fighters instead
            uint32_t rival = 0xFF8800;
            const bool pair = !m.Read8(0xFF8801);
            for (uint32_t at : {0xFF9000u, 0xFF8C00u, 0xFF8800u}) {
                if (!m.Read8(at + 1) || pair == (at == 0xFF8800u)) continue;
                if (int16_t(m.Read16(at + 0x50)) > 1) { m.Write16(at + 0x50, 1); m.Write16(at + 0x52, 1); }
                if (int16_t(m.Read16(at + 0x50)) >= 0) rival = at;
            }
            const int distance = int(int16_t(m.Read16(rival + 0x12))) - int(int16_t(m.Read16(0xFF8412)));
            const uint64_t toward = distance >= 0 ? 1 : 2, t = gameFrame % 48;
            static const uint64_t moves[] = {0x10, 0x40, 0x84, 0x44, 0x80, 0x14};
            if (std::abs(distance) > (botRival >= 0 ? 44 : 60)) botInput.p1 = toward | ((gameFrame / 48) % 3 == 2 ? 8 : 0);
            if (t % 12 < 3) botInput.p1 = (botInput.p1 & 3) | moves[(gameFrame / 12) % 6];
        }
        return true;
    }
    void runFrames() {
        const uint64_t elapsed = SDL_GetTicksNS() - epoch;
        unsigned steps = 0;
        auto stepOne = [&]() {
            rhk::net::Pads pads{input.sample(0), input.sample(1)};
            if (replaying && botFighter >= 0) {
                if (!botFrame()) { running = false; return false; }
                feeding = &botInput;
            } else if (watch.on) {
                if (!watchInput()) return false;
                feeding = &watch.frame;
            } else if (replaying) {
                if (replayPos >= playback.frames.size()) {
                    if (quitAfter) { running = false; return false; }
                    replaying = false;
                    onDisk = 0;
                    recording.frames = playback.frames;   // if it goes on live, the recording continues from here
                    if (!frozen) toggleFreeze();
                    say("REPLAY ENDED AT FRAME " + std::to_string(gameFrame) + " - F9: KEEP PLAYING LIVE", 8000);
                    return false;
                }
                feeding = &playback.frames[replayPos++];
            }
            struct Done { const ReplayFrame*& f; ~Done() { f = nullptr; } } done{feeding};
            try { step(pads); }
            catch (const std::exception& e) {
                closeGame();
                stop(std::string("GAME STOPPED: ") + e.what());
                return false;
            }
            ++totalFrames;
            return true;
        };
        if (rewindAsked()) { goBack(); if (rewinding) { watch.shownUntil = SDL_GetTicks() + 3000; return; } }
        else if (rewinding) letGo();
        if (watch.on && !watchTurn()) return;
        if (frozen) {   // F9: still; F8 asks for one frame
            if (!game || !stepOnce) return;
            stepOnce = false;
            if (!stepOne()) return;
        } else if (headless) {
            if (!stepOne()) return;
        } else {
            const bool fast = replaying && watch.side < 0 && (watch.fast || SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_TAB]);
            if (fast) {   // TAB in a replay: 8 frames per loop, without waiting for the clock
                for (int k = 0; k < (watch.on ? 4 : 8) && game && !frozen; ++k) { if (!stepOne()) return; if (replayPauseAt && gameFrame == replayPauseAt) { toggleFreeze(); break; } }
                restartClock();
            }
            while (!fast && game && screen == Screen::Game && !openTraining && alpha::gameTimeNs(frames + 1) <= elapsed && steps < 4) {
                if (!stepOne()) return;
                ++frames; ++steps;
                if (replaying && replayPauseAt && gameFrame == replayPauseAt) { toggleFreeze(); break; }
            }
            if (game && alpha::gameTimeNs(frames + 4) < elapsed) { epoch = SDL_GetTicksNS(); frames = 0; } // fell behind: resynchronize
        }
        if (game) {
            const bool now = hypersfa::Training::fighting(game->machine());
            if (now && !wasTraining && !trainingHint && !replaying) { trainingHint = true; say("START: PAUSE AND TRAINING MENU", 5000); }
            wasTraining = now;
            if (openTraining) { openTraining = false; pause(); screen = Screen::Training; page = Page::Pause; pageIndex[0] = 0; noticeUntil = 0; }
        }
        refreshPicture();
    }
    void refreshPicture() {
        if (game && sceneFresh) {
            sceneFresh = false;
            const bool authentic = !steppedWide || scene.originalIntro();
            if (authentic) {
                picture = alpha::ReadAuthenticFrame(*game, &scene);
                pictureWidth = alpha::sourceWidth;
            } else {
                picture = scene.picture().pixels;
                pictureWidth = alpha::wideWidth;
            }
            pictureHeight = alpha::sourceHeight;
            const bool booting = gameFrame < 16;   // board self-test: paints the screen blue (frames 3 to 12)
            if (booting || leftovers || leftoversShown) std::fill(picture.begin(), picture.end(), 0xFF000000u);
            for (auto& c : picture) c |= 0xFF000000;
            closingMessage.draw(*game, game->machine(), gameFrame, picture, pictureWidth, pictureHeight);
            titleExit.draw(game->data().rom.graphics, picture, pictureWidth, pictureHeight);
            if (config.rewind) rewind.note(gameFrame, closingMessage);
            remember();
        }
    }
    void remember() {
        if (pictureWidth != historyWidth || pictureHeight != historyHeight) history.clear();
        historyWidth = pictureWidth; historyHeight = pictureHeight;
        if (history.size() >= historyFrames) { auto reuse = std::move(history.front()); history.pop_front(); reuse = picture; history.push_back(std::move(reuse)); }
        else history.push_back(picture);
    }
    static std::string stamp() {
        char text[32];
        const std::time_t now = std::time(nullptr);
        std::strftime(text, sizeof text, "%Y%m%d_%H%M%S", std::localtime(&now));
        return text;
    }
    bool saveFrame(const std::vector<uint32_t>& pixels, int width, int height, const fs::path& file) {
        if (pixels.size() < size_t(width) * height || width <= 0) return false;
        auto* surface = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_ABGR8888, const_cast<uint32_t*>(pixels.data()), width * 4);
        if (!surface) return false;
        const bool ok = SDL_SaveBMP(surface, file.string().c_str());
        SDL_DestroySurface(surface);
        return ok;
    }
    void saveScreenshot() {   // F12: the frame as the game draws it (not scaled)
        std::error_code e;
        fs::create_directories(root / "screenshots", e);
        const auto name = "hypermax_" + stamp() + "_f" + std::to_string(gameFrame) + ".bmp";
        say(saveFrame(picture, pictureWidth, pictureHeight, root / "screenshots" / name) ? "SAVED screenshots/" + name : "SCREENSHOT FAILED", 4000);
    }
    void saveHistory() {      // F7: the last 3 s, one file per frame
        if (history.empty()) return;
        std::error_code e;
        const auto folder = root / "screenshots" / ("burst_" + stamp() + "_to_f" + std::to_string(gameFrame));
        fs::create_directories(folder, e);
        int n = 0;
        for (const auto& frame : history) {
            char file[16];
            std::snprintf(file, sizeof file, "%04d.bmp", ++n);
            saveFrame(frame, historyWidth, historyHeight, folder / file);
        }
        say("SAVED " + std::to_string(n) + " FRAMES TO screenshots/" + folder.filename().string(), 5000);
        restartClock();   // saving takes a while: the game must not try to catch up
    }
    void dumpObjects() {   // F6: upcoming sprite list (to diagnose wrong tiles)
        if (!game) return;
        std::error_code e;
        fs::create_directories(root / "screenshots", e);
        const auto name = "objects_f" + std::to_string(gameFrame) + ".txt";
        writeObjects(root / "screenshots" / name);
        say("SAVED screenshots/" + name, 4000);
    }
    void writeObjects(const fs::path& file) {
        auto& m = game->machine();
        const uint8_t* list = m.ObjectsToCome();
        const int bank = list == &m.objectRam[0x2000] ? 1 : 0;
        std::ofstream f(file);
        char line[128];
        std::snprintf(line, sizeof line, "frame %llu bank %d  ff8000 %04x ff8004 %04x ff8008 %04x ff800c %04x\n",
                      (unsigned long long)gameFrame, bank, m.Read16(0xff8000), m.Read16(0xff8004), m.Read16(0xff8008), m.Read16(0xff800c));
        f << line << "entry   x     y     tile  attr  extra\n";
        for (int n = 0; n < 0x400; ++n) {
            const uint8_t* q = list + n * 8;
            const unsigned w0 = q[0] << 8 | q[1], w1 = q[2] << 8 | q[3], w2 = q[4] << 8 | q[5], w3 = q[6] << 8 | q[7];
            if (w1 >= 0x8000 || w3 >= 0xFF00) break;
            std::snprintf(line, sizeof line, "%4d  %04x  %04x  %04x  %04x  %d\n", n, w0, w1, w2, w3, m.objectsFromExtra[bank][n]);
            f << line;
        }
    }

    // Automatic capture (--capture A-B, with --replay): frame (.bmp, game size) and sprites (.txt) for each
    // frame in the range, in screenshots/capture_<date>/. With --headless there is no window or sound and it runs at full
    // speed; with --quit it closes at the end of the range or of the replay.
    // Diagnostics: HYPERSFA_RAM_LOG=file with --headless stores the 64 KB at $FF0000-$FFFFFF of every frame.
    void logRam() {
        static const char* path = std::getenv("HYPERSFA_RAM_LOG");
        static const char* from = std::getenv("HYPERSFA_RAM_LOG_FROM");   // from this frame on
        if (!path || !headless || !game || gameFrame == lastRamLogged || (from && gameFrame < std::strtoull(from, nullptr, 10))) return;
        lastRamLogged = gameFrame;
        if (!ramLog.is_open()) ramLog.open(path, std::ios::binary | std::ios::trunc);
        std::vector<char> block(0x10000);
        auto& m = game->machine();
        for (uint32_t i = 0; i < 0x10000; i += 2) { const uint16_t v = m.Read16(0xFF0000 + i); block[i] = char(v >> 8); block[i + 1] = char(v); }
        ramLog.write(block.data(), block.size());
    }
    std::ofstream ramLog;
    uint64_t lastRamLogged = ~0ull;
    void captureFrame() {
        if (!captureEnd || !game || gameFrame < captureStart || gameFrame > captureEnd || gameFrame == lastCaptured) return;
        if ((gameFrame - captureStart) % captureEvery) return;
        lastCaptured = gameFrame;
        std::error_code e;
        if (captureDir.empty()) { captureDir = root / "screenshots" / ("capture_" + stamp()); fs::create_directories(captureDir, e); }
        char n[24];
        std::snprintf(n, sizeof n, "f%06llu", (unsigned long long)gameFrame);
        saveFrame(picture, pictureWidth, pictureHeight, captureDir / (std::string(n) + ".bmp"));
        writeObjects(captureDir / (std::string(n) + ".txt"));
        ++captured;
        if (gameFrame >= captureEnd && quitAfter) running = false;
    }
    void toggleFreeze() {
        frozen = !frozen;
        stepOnce = false;
        if (frozen) { if (audio) SDL_PauseAudioStreamDevice(audio); say("FROZEN AT FRAME " + std::to_string(gameFrame) + " - F9: RESUME  F8: NEXT  F12: SAVE FRAME  F7: LAST 3 S", 6000); }
        else { restartClock(); if (audio) SDL_ResumeAudioStreamDevice(audio); say("RESUMED", 1500); }
    }

    // ------------------------------------------------------------ dibujo
    void drawPicture(int w, int h) {
        if (picture.empty()) return;
        if (!texture || textureWidth != pictureWidth || textureHeight != pictureHeight) {
            SDL_DestroyTexture(texture);
            texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, pictureWidth, pictureHeight);
            textureWidth = pictureWidth; textureHeight = pictureHeight;
            applyVideo();
        }
        SDL_UpdateTexture(texture, nullptr, picture.data(), pictureWidth * 4);
        const float box = pictureWidth == alpha::wideWidth ? 16.f / 9 : 4.f / 3;
        float dw = float(w), dh = dw / box;
        if (dh > h) { dh = float(h); dw = dh * box; }
        SDL_FRect dst{(w - dw) / 2, (h - dh) / 2, dw, dh};
        // In 16:9 the scenes that are 4:3 keep their black sides: the panels would come and go.
        if (pictureWidth == alpha::wideWidth || !steppedWide) sidePanels.draw(renderer, dst, w, h, {config.sides, config.inputs, config.sidePlayers, config.sideFighters}, sideInfo);
        screenFilter.draw(renderer, texture, config.filter, dst);
        if (config.inputs == hypersfa::SidePanels::Always && sideInfo.live && !hypersfa::SidePanels::fits(dst, h)) hypersfa::SidePanels::drawOver(renderer, dst, sideInfo);
    }
    void loadSides() {   // PNG: the folder is there from the moment it is chosen
        if (config.sides != hypersfa::SidePanels::Png) return;
        std::error_code e;
        fs::create_directories(root / "overlays", e);
        const bool had = sidePanels.hasPicture();
        if (sidePanels.load(root / "overlays") && !had) log.write("side panels: a picture of overlays");
    }

    // HITBOXES, over the finished picture: the window's own dots, whatever the filter.
    void drawHitboxes(int w, int h) {
        if (!config.hitboxes || !game || pictureHeight <= 0) return;
        const float shape = pictureWidth == alpha::wideWidth ? 16.f / 9 : 4.f / 3, high = std::min(float(h), w / shape), wide = high * shape;
        const float sx = wide / pictureWidth, sy = high / pictureHeight, x0 = (w - wide) / 2 + (pictureWidth - alpha::sourceWidth) / 2 * sx, y0 = (h - high) / 2;
        const SDL_Rect inside{int((w - wide) / 2), int(y0), int(wide), int(high)};
        SDL_SetRenderClipRect(renderer, &inside);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        const float line = std::max(1.f, std::floor(high / 360));
        const auto fill = [&](float l, float t, float r, float b, SDL_Color c, uint8_t a) {
            SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, a);
            const SDL_FRect f{l, t, r - l, b - t};
            SDL_RenderFillRect(renderer, &f);
        };
        for (int kind = 0; kind <= hypersfa::Hitboxes::Stands; ++kind)
            for (const auto& b : hitboxes.shown()) {
                if (b.kind != kind) continue;
                const float l = std::floor(x0 + b.left * sx), t = std::floor(y0 + b.top * sy), r = std::floor(x0 + b.right * sx), d = std::floor(y0 + b.bottom * sy);
                if (kind == hypersfa::Hitboxes::Stands) {
                    fill(l - 5 * sx, t, l + 5 * sx, t + line, {255, 255, 255, 0}, 255);
                    fill(l, t - 5 * sy, l + line, t + 5 * sy, {255, 255, 255, 0}, 255);
                    continue;
                }
                static constexpr SDL_Color colors[]{{60, 210, 90, 0}, {70, 130, 255, 0}, {255, 50, 50, 0}};
                const auto c = colors[kind];
                fill(l, t, r, d, c, kind == hypersfa::Hitboxes::Push ? 30 : 70);
                fill(l, t, r, t + line, c, 255); fill(l, d - line, r, d, c, 255);
                fill(l, t, l + line, d, c, 255); fill(r - line, t, r, d, c, 255);
            }
        SDL_SetRenderClipRect(renderer, nullptr);
    }
    // The frame meter over the picture, with the measures of the author's other ports: it takes the same part of the picture in any window.
    void drawMeter(int w, int h) {
        if (!config.meter || !game || (screen != Screen::Game && screen != Screen::Training) || !hypersfa::Training::onScreen(game->machine())) return;
        if (!meter.count && !meter.move[0].there && !meter.move[1].there) return;
        using M = hypersfa::FrameMeter;
        static constexpr SDL_Color look[M::kinds]{{42, 45, 54, 230}, {106, 124, 150, 230}, {24, 176, 144, 230}, {232, 56, 56, 230}, {58, 120, 232, 230}, {240, 200, 40, 230}, {232, 128, 32, 230}};
        const auto s = stageOf(w, h);
        const int high = int(s.h), each = std::max(7, high * 7 / 480), line = std::max(1, each / 7), tall = std::max(10, high * 10 / 480), wide = each - line;
        const Text t{renderer, std::max(1, std::min(wide / 5, (tall - 1) / 7))};
        const Text large{renderer, std::max(t.k, high / 360)};   // the words; a move with many hits takes the small ones
        const int row = tall + line, head = 7 * large.k + 5 * line, edge = 4 * line, all = M::cells * each + 2 * edge - line, total = 2 * head + 2 * row - line;
        const float x0 = std::floor(s.x + (s.w - all) / 2), y0 = std::floor(s.y + (config.meter == 1 ? s.h * .885f - total : s.h * .185f));
        const auto box = [&](float x, float y, float bw, float bh, SDL_Color c) {
            SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
            const SDL_FRect r{x0 + x, y0 + y, bw, bh};
            SDL_RenderFillRect(renderer, &r);
        };
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        box(0, 0, float(all), float(total), {14, 15, 19, 178});
        for (int i = 0; i < 2; ++i) {
            const float y = float(head + i * row);
            const auto said = meter.text(i), result = meter.result(i);
            const auto fits = [&](const Text& f) { return (int(said.size() + result.size()) + 6) * Text::advance * f.k <= all - 2 * edge; };
            const Text& f = fits(large) ? large : t;
            const float words = (i ? y + tall : 0.f) + float((head - 7 * f.k) / 2);
            f.draw(x0 + edge, y0 + words, i ? "2P" : "1P", i ? SDL_Color{112, 160, 255, 255} : SDL_Color{255, 96, 120, 255});
            const int room = (all - 2 * edge) / (Text::advance * f.k) - 5 - int(result.size());
            f.draw(x0 + edge + 18 * f.k, y0 + words, Text::cut(said, size_t(std::max(4, room))), {255, 255, 255, 255});
            const auto& v = meter.move[i];
            f.draw(x0 + all - edge - f.width(result), y0 + words, result, !v.known || !v.advantage ? SDL_Color{255, 255, 255, 255} : v.advantage > 0 ? SDL_Color{110, 180, 255, 255} : SDL_Color{255, 110, 100, 255});
            for (int k = 0; k < M::cells; ++k) {
                const uint8_t c = k < meter.count ? meter.cell[i][k] : 0;
                SDL_Color color = k < meter.count ? look[c & M::does] : SDL_Color{42, 45, 54, 70};
                if (c & M::stopped) { color.r /= 2; color.g /= 2; color.b /= 2; }
                box(float(edge + k * each), y, float(wide), float(tall), color);
                if (c & M::safe) box(float(edge + k * each), y, float(wide), float(2 * line), {255, 255, 255, 230});
                if (c & M::shot) box(float(edge + k * each), y + tall - 2 * line, float(wide), float(2 * line), look[M::Active]);
            }
            for (int k = 0, n = 0; k < meter.count; ++k) {      // how long each run of cells is
                const uint8_t c = meter.cell[i][k] & M::does;
                n += !(meter.cell[i][k] & M::stopped);
                if (k + 1 < meter.count && (meter.cell[i][k + 1] & M::does) == c) continue;
                const auto number = std::to_string(n);
                if (c && n >= int(number.size()))
                    for (size_t d = 0; d < number.size(); ++d)
                        t.draw(x0 + edge + (k - int(number.size() - 1 - d)) * each + (wide - 5 * t.k + 1) / 2, y0 + y + (tall - 7 * t.k) / 2, number.substr(d, 1), c == M::Hit ? SDL_Color{16, 16, 16, 255} : SDL_Color{255, 255, 255, 255});
                n = 0;
            }
        }
    }

    // act(-1), act(1): left and right, which change a value; act(0): it was chosen
    struct Row {
        std::string label, value; std::function<void(int)> act; bool enabled = true;
        enum Kind { Value, Action, Title, Note, Bind, Fight } kind = Value;   // Fight: left and right change what is done with it
        std::string help{}, other{};     // other: the gamepad's column, in CONTROLS; elsewhere, a word beside the label
        bool gap = false, asks = false;  // a space before; it has to be chosen twice
        bool chosen() const { return kind != Title && kind != Note; }
    };

    std::vector<Row> menuRows(int page) {
        using G = hypersfa::GameOptions;
        auto& g = config.rules;
        const auto pick = [this](unsigned& v, unsigned n) { return [this, &v, n](int d) { v = (v + (d < 0 ? n - 1 : 1)) % n; saveConfig(); }; };
        const auto title = [](const char* name) { return Row{name, "", {}, false, Row::Title}; };
        const auto note = [](const char* name, const char* what) { return Row{name, what, {}, false, Row::Note}; };
        switch (page) {
        case Practice:
            return {
                title("ON THE SCREEN"),
                {"FRAME METER", hypersfa::Config::meterNames[config.meter], [this](int d) { config.meter = (config.meter + (d < 0 ? 2 : 1)) % 3; saveConfig(); }, true, Row::Value,
                 "WHAT EACH FIGHTER DOES, A CELL A FRAME, AND WHAT EACH MOVE TAKES. IN ANY FIGHT. ALSO WITH F3."},
                {"HITBOXES", config.hitboxes ? "ON" : "OFF", [this](int) { config.hitboxes = !config.hitboxes; saveConfig(); }, true, Row::Value,
                 "RED: IT HITS. BLUE: IT CAN BE HIT. GREEN: THE BODY, THAT PUSHES. THE CROSS IS WHERE IT STANDS. ALSO WITH SHIFT + F3."},
                title("THE METER'S COLORS"),
                note("GREEN", "STARTUP"),
                note("RED", "IT HITS"),
                note("BLUE", "RECOVERY"),
                note("YELLOW", "IT WAS HIT"),
                note("ORANGE", "IT GUARDS A HIT"),
                note("GREY", "IT JUMPS"),
                note("RED LINE BELOW", "ITS PROJECTILE CAN HIT"),
                note("WHITE LINE ABOVE", "NOTHING CAN HIT IT"),
                note("DARKER", "THE HIT STOPS ONLY THAT ONE"),
                note("HIT +2, GUARD -3", "IT ACTS 2 BEFORE, 3 AFTER")};
        case Video:
            return {
                title("THE PICTURE"),
                {"SCREEN", !config.wide ? "4:3 ORIGINAL" : config.arcadeWide ? "16:9, ALL MODES" : "16:9, ARCADE IN 4:3", [this](int d) {
                    const int now = ((!config.wide ? 0 : config.arcadeWide ? 2 : 1) + (d < 0 ? 2 : 1)) % 3;
                    config.wide = now > 0;
                    if (now) config.arcadeWide = now == 2;
                    saveConfig(); }, true, Row::Value, "4:3 IS THE GAME AS IT WAS. 16:9 SHOWS MORE OF THE STAGE AT THE SIDES. F2 CHANGES IT TOO, WITH THE FIGHT IN PROGRESS."},
                {"FILTER", hypersfa::ScreenFilter::names[config.filter], [this](int d) { constexpr unsigned n = hypersfa::ScreenFilter::kinds; config.filter = (config.filter + (d < 0 ? n - 1 : 1)) % n; saveConfig(); }, true, Row::Value, hypersfa::ScreenFilter::help[config.filter]},
                {"FULL SCREEN", config.fullscreen ? "ON" : "OFF", [this](int) { config.fullscreen = !config.fullscreen; applyVideo(); saveConfig(); }, true, Row::Value, "ALSO WITH F11 OR ALT + ENTER."},
                {"VSYNC", config.vsync ? "ON" : "OFF", [this](int) { config.vsync = !config.vsync; applyVideo(); saveConfig(); }, true, Row::Value, "ON: THE PICTURE NEVER TEARS. OFF: THE BUTTONS ANSWER A LITTLE SOONER."},
                title("THE SIDES, IN 4:3"),
                {"SIDE PANELS", hypersfa::SidePanels::names[config.sides], [this](int d) { config.sides = (config.sides + (d < 0 ? 2 : 1)) % 3; loadSides(); saveConfig(); }, true, Row::Value,
                 config.sides == 0 ? "BLACK, AS THEY WERE." : config.sides == 1 ? "DRAWN BY THE PORT." : sidePanels.hasPicture() ? "YOUR PICTURE, FROM THE OVERLAYS FOLDER." : "PUT A 16:9 PICTURE, HYPERMAX.PNG, IN THE OVERLAYS FOLDER NEXT TO THE GAME."},
                {"1P / 2P AND WINS", config.sidePlayers ? "ON" : "OFF", [this](int) { config.sidePlayers = !config.sidePlayers; saveConfig(); }, config.sides != 0, Row::Value, "THE FIGHTS EACH SIDE HAS WON. THEY GO BACK TO 0 ON THE TITLE SCREEN."},
                {"CHARACTER AND COMBO", config.sideFighters ? "ON" : "OFF", [this](int) { config.sideFighters = !config.sideFighters; saveConfig(); }, config.sides != 0, Row::Value, "WHO FIGHTS, IN WHAT STYLE, AND THE LAST COMBO: HITS, DAMAGE AND HOW MUCH OF THE LIFE IT WAS."},
                {"INPUT HISTORY", hypersfa::SidePanels::inputNames[config.inputs], [this](int d) { config.inputs = (config.inputs + (d < 0 ? 2 : 1)) % 3; saveConfig(); }, true, Row::Value,
                 "WHAT EACH ONE PRESSES, AND FOR HOW MANY FRAMES. ALWAYS: OVER THE GAME IF THERE IS NO ROOM AT THE SIDES. ALSO WITH F6."},
                title("THE SOUND"),
                {"VOLUME", std::to_string(config.volume) + "%", [this](int d) {
                    config.volume = d ? std::clamp(config.volume + d * 10, 0, 100) : (config.volume >= 100 ? 0 : config.volume + 10);
                    applyVolume(); saveConfig(); }, true, Row::Value, "MUSIC, VOICES AND EFFECTS, ALL TOGETHER."}};
        case Game:
            return {
                title("THE FIGHT"),
                {"DIFFICULTY", std::to_string(g.difficulty + 1) + " / 8", pick(g.difficulty, 8), true, Row::Value, "HOW WELL THE COMPUTER FIGHTS. 1 IS THE EASIEST."},
                {"DAMAGE LEVEL", std::to_string(g.damage + 1) + " / 4", pick(g.damage, 4), true, Row::Value, "HOW MUCH LIFE EVERY HIT TAKES."},
                {"TIMER SPEED", G::timerNames[g.timer], pick(g.timer, 5), true, Row::Value, "HOW FAST THE ROUND'S CLOCK RUNS."},
                {"SPEED SELECT", G::speedNames[g.speed], pick(g.speed, 5), true, Row::Value, "THE SPEED OF THE GAME."},
                {"MAX ROUND", G::roundNames[g.rounds], pick(g.rounds, 3), true, Row::Value, "HOW MANY ROUNDS A MATCH HAS."},
                title("VERSUS"),
                {"PLAYER 1", g.com1 ? "COMPUTER" : "HUMAN", pick(g.com1, 2), true, Row::Value, "WHO PLAYS THE 1P SIDE IN VERSUS."},
                {"PLAYER 2", g.com2 ? "COMPUTER" : "HUMAN", pick(g.com2, 2), true, Row::Value, "WHO PLAYS THE 2P SIDE IN VERSUS. BOTH IN COMPUTER: THEY FIGHT ALONE."},
                title("ARCADE"),
                {"ARCADE MODE", config.arcade ? "ON" : "OFF", [this](int) { config.arcade = !config.arcade; saveConfig(); }, true, Row::Value, "THE ARCADE WITH ITS RIVALS, STORIES AND ENDINGS. IT CHANGES WHEN THE GAME RESTARTS.", "RESTART"},
                {"FACTORY SETTINGS", "", [this](int d) { if (!d) { config.rules = {}; saveConfig(); say("GAME: FACTORY SETTINGS"); } }, true, Row::Action, "EVERY OPTION OF THE FIGHT AND OF VERSUS, AS THEY CAME.", "", true, true}};
        case Controls: return controlRows();
        case Replays: return fightRows();
        case Cheats: {
            const bool fighting = game && hypersfa::StageCheat::fighting(game->machine());
            const std::string own = " IT GOES OFF WHEN THE PROGRAM IS CLOSED.";
            const auto both = [](const bool (&v)[2]) { return v[0] ? v[1] ? "BOTH" : "PLAYER 1" : v[1] ? "PLAYER 2" : "OFF"; };
            const auto sides = [](bool (&v)[2]) { return [&v](int d) { const int n = (int(v[0]) + 2 * int(v[1]) + (d < 0 ? 3 : 1)) & 3; v[0] = n & 1; v[1] = n & 2; }; };
            using Fits = hypersfa::Cheats::Fits;
            const auto fits = !game || !more.rival ? Fits::Yes : hypersfa::Cheats::fits(game->machine(), more.rival - 1);
            const char* rivalHelp = !more.rival ? "WHO COMES NEXT IN THE ARCADE. AUTO: WHOM THE GAME WANTS." :
                fits == Fits::NotNow ? "IT IS DECIDED DURING A FIGHT OF THE ARCADE, FOR THE NEXT ONE." :
                fits == Fits::Later ? "THE NEXT FIGHT BELONGS TO THE STORY: IT WILL BE THE ONE AFTER." :
                fits == Fits::Story ? "THE STORY KEEPS THIS ONE FOR LATER: CHOOSE ANOTHER." :
                fits == Fits::Here ? "THIS ONE IS FIGHTING NOW: CHOOSE ANOTHER." : "YOUR NEXT RIVAL. THEN IT GOES BACK TO AUTO.";
            const bool playable = game && hypersfa::StageCheat::playable(game->machine(), stage.choice), now = game && hypersfa::StageCheat::showing(game->machine());
            return {
                title("GAUGES"),
                {"LIFE", both(more.life), sides(more.life), true, Row::Value, "WHOSE LIFE NEVER GOES DOWN. IN TRAINING IT COMES BACK BY ITSELF." + own},
                {"SUPER GAUGE", both(more.super), sides(more.super), true, Row::Value, "WHOSE SUPER COMBO GAUGE IS ALWAYS FULL." + own},
                {"CUSTOM COMBO", both(more.custom), sides(more.custom), true, Row::Value, "WHOSE CUSTOM COMBOS DO NOT END." + own},
                {"GUARD GAUGE", both(more.guard), sides(more.guard), true, Row::Value, "WHOSE GUARD NEVER BREAKS." + own},
                title("TIME"),
                {"ROUND'S CLOCK", more.time ? "STOPPED" : "NORMAL", [this](int) { more.time = !more.time; }, true, Row::Value, "STOPPED: THE ROUND HAS NO TIME LIMIT." + own},
                {"REWIND", config.rewind ? "ON" : "OFF", [this](int) { config.rewind = !config.rewind; rewind.clear(); saveConfig(); }, true, Row::Value,
                 "HOLD " + rewindName() + " TO GO BACK, UP TO A MINUTE. LET GO AND THE FIGHT GOES ON FROM THERE."},
                title("RIVAL AND STAGE"),
                {"NEXT RIVAL", hypersfa::rivalName(more.rival), [this](int d) { constexpr unsigned n = hypersfa::rivalCount + 1; const unsigned at = (hypersfa::rivalPlace(more.rival) + (d < 0 ? n - 1 : 1)) % n; more.rival = at ? hypersfa::rivals[at - 1].id + 1 : 0; }, true, Row::Value, rivalHelp},
                {"STAGE", stage.label(), [this](int d) { constexpr unsigned n = hypersfa::StageCheat::count + 1; stage.choice = (stage.choice + (d < 0 ? n - 1 : 1)) % n; }, true, Row::Value,
                 "WHERE THE NEXT FIGHTS ARE HELD. AUTO: WHERE THE GAME WANTS. IT GOES BACK TO AUTO WHEN THE PROGRAM IS CLOSED."},
                {"CHANGE STAGE NOW", "", [this, now](int d) { if (!d) { stage.swapNow = now; resume(); } }, playable, Row::Action,
                 !stage.choice ? "FIRST CHOOSE A STAGE, IN THE LINE ABOVE." : !playable ? "THIS STAGE IS ONLY FOR VERSUS AND TRAINING." :
                 now ? "THE STAGE CHANGES AND THE FIGHT GOES ON AS IT WAS." : "READY FOR THE NEXT FIGHT."},
                {"LOAD STAGE NOW", "", [this](int d) { if (!d) { stage.loadNow = true; resume(); } }, fighting, Row::Action,
                 fighting ? "THE MATCH STARTS AGAIN, IN THE CHOSEN STAGE." : "ONLY DURING A FIGHT."}};
        }
        default:
            return {
                title("KEYS"),
                note("F1, ESC", "THIS MENU, OPEN AND CLOSE"),
                note("SELECT + START, GUIDE", "GAMEPAD: THE SAME"),
                note("F2", "4:3 OR 16:9"),
                note("F3, SHIFT + F3", "FRAME METER, HITBOXES"),
                {rewindName(), "HOLD: REWIND", {}, false, Row::Note},
                note("F11, ALT + ENTER", "FULL SCREEN"),
                note("F12", "SAVES THE PICTURE"),
                note("F7", "SAVES THE LAST 3 SECONDS"),
                note("F9, F8", "FREEZE, ONE FRAME MORE"),
                note("F5", "SAVES THE FIGHT IN REPLAYS"),
                note("F6", "INPUT HISTORY"),
                note("START IN TRAINING", "ITS OWN MENU"),
                title("THIS PORT"),
                note("VERSION", versionText),
                note("BY", "LETRAM CHI"),
                note("ON THE WEB", "GITHUB.COM/LETRAMCHI/HYPERMAX"),
                note("LICENSE", "GPL-3.0")};
        }
    }
    // Training pause menu: the one from the PS2 version, rebuilt by the port (there it was console code).
    // Measured on the original, over a 4:3 picture 32 letters wide.
    struct TrainingPage { std::string title; float titleX, titleY, labelX; std::vector<Row> rows; };
    TrainingPage trainingPage() {
        using T = hypersfa::TrainingOptions;
        using M = hypersfa::MoreOptions;
        const auto turn = [](unsigned& v, int d, unsigned n) { v = (v + (d < 0 ? n - 1 : 1)) % n; };
        const auto go = [this](T::Action a) { practiceAction = a; resume(); };
        const auto open = [this](Page p) { return [this, p](int d) { if (!d) { page = p; pageIndex[int(p)] = 0; } }; };
        const auto flag = [](std::string label, bool& v, const char* on, const char* off) { return Row{std::move(label), v ? on : off, [&v](int) { v = !v; }}; };
        const Row exit{"EXIT", "", [this](int d) { if (!d) page = Page::Pause; }};
        switch (page) {
        case Page::Training:
            return {"TRAINING MENU", .305f, .333f, .194f, {
                flag("SP GAUGE", practice.super, "INFINITY", "NORMAL"),
                flag("GUARD GAUGE", practice.guardGauge, "INFINITY", "NORMAL"),
                flag("CUSTOM GAUGE", practice.custom, "INFINITY", "NORMAL"),
                {"STUN", T::stunNames[practice.stun], [this, turn](int d) { turn(practice.stun, d, 3); }},
                flag("ATTACK DATA", attackData, "ON", "OFF"),
                {"KEY INPUT", keyInput == 0 ? "OFF" : keyInput == 1 ? "TYPE A" : "TYPE B", [this](int d) { keyInput = (keyInput + (d < 0 ? 2 : 1)) % 3; }},
                {"RESTART AT", M::placeNames[more.place], [this, turn](int d) { turn(more.place, d, 4); }},
                {"SAVE POSITION", "", [this](int d) { if (!d) { moreEvent = M::SavePlace; more.place = M::Saved; say("POSITION SAVED: RESTART GOES BACK HERE"); resume(); } }},
                exit}};
        case Page::Dummy:
            return {"DUMMY SETTINGS", .305f, .333f, .133f, {
                {"ACTION", T::dummyNames[practice.dummy], [this, turn](int d) { turn(practice.dummy, d, 7); }},
                {"GUARD", T::guardNames[practice.guard], [this, turn](int d) { turn(practice.guard, d, 4); }},
                flag("DEFENSIVE ROLL", practice.roll, "ON", "OFF"),
                flag("THROW ESCAPE", practice.escape, "ON", "OFF"),
                flag("BREAK FALL", practice.fall, "ON", "OFF"),
                exit}};
        case Page::Response: {
            const auto slot = [this](unsigned n) { return n >= M::slots ? std::string("RANDOM") : "SLOT " + std::to_string(n + 1) + (training.has(n) ? "" : " EMPTY"); };
            return {"DUMMY RESPONSE", .305f, .311f, .133f, {
                {"GUARD HEIGHT", M::heightNames[more.height], [this, turn](int d) { turn(more.height, d, 4); }},
                flag("COUNTER HIT", more.counter, "ON", "OFF"),
                {"REVERSAL", M::reversalNames[more.reversal], [this, turn](int d) { turn(more.reversal, d, M::reversals); }},
                flag("  ON WAKE UP", more.onWakeUp, "ON", "OFF"),
                flag("  AFTER GUARD", more.onGuard, "ON", "OFF"),
                flag("  AFTER HIT", more.onHit, "ON", "OFF"),
                {"RECORD TO", slot(more.recordTo), [this, turn](int d) { turn(more.recordTo, d, M::slots); }},
                {"PLAYBACK OF", slot(more.play), [this, turn](int d) { turn(more.play, d, M::slots + 1); }},
                exit}};
        }
        case Page::Extra: {
            TrainingPage p{"EXTRA OPTION " + std::to_string(extraPage + 1) + "/3", .305f, .289f, .133f, {}};
            for (const auto& e : hypersfa::extraOptions)
                if (e.page == extraPage)
                    p.rows.push_back({e.label, practice.extra >> e.bit & 1 ? e.on : e.off, [this, bit = e.bit](int) { practice.extra ^= 1u << bit; }});
            p.rows.push_back({"NEXT PAGE", "", [this](int d) { extraPage = (extraPage + (d < 0 ? 2 : 1)) % 3; pageIndex[int(Page::Extra)] = int(trainingPage().rows.size()) - 3; }});
            p.rows.push_back({"DEFAULT", "", [this](int d) { if (!d) practice.extra = 0; }});
            p.rows.push_back(exit);
            return p;
        }
        default:
            return {std::to_string(pausedBy) + "P PAUSE", .386f, .289f, .224f, {
                {"CONTINUE", "", [this](int d) { if (!d) resume(); }},
                {"RESTART", "", [go](int d) { if (!d) go(T::Positions); }},
                {"TRAINING MENU", "", open(Page::Training)},
                {"DUMMY SETTINGS", "", open(Page::Dummy)},
                {"DUMMY RESPONSE", "", open(Page::Response)},
                {"EXTRA OPTION", "", [this](int d) { if (!d) { page = Page::Extra; extraPage = 0; pageIndex[int(Page::Extra)] = 0; } }},
                {"CHARACTER CHANGE", "", [go](int d) { if (!d) go(T::Select); }},
                {"QUIT", "", [go](int d) { if (!d) go(T::Title); }}}};
        }
    }
    struct Stage { float x, y, w, h; };   // the game's 4:3 picture inside the window
    static Stage stageOf(int w, int h) {
        const float high = std::min(float(h), w * .75f), wide = high * 4 / 3;
        return {(w - wide) / 2, (h - high) / 2, wide, high};
    }
    void drawTraining(int w, int h) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 178);
        const SDL_FRect all{0, 0, float(w), float(h)};
        SDL_RenderFillRect(renderer, &all);
        const auto s = stageOf(w, h);
        const auto p = trainingPage();
        const float high = s.h * .033f, step = s.w * .03135f, line = s.h * .0451f;
        const auto put = [&](float x, float y, const std::string& text, SDL_Color c) { font.draw(s.x + s.w * x, y - high / 2, text, high, step, c); };
        float y = s.y + s.h * p.titleY;
        put(p.titleX, y, p.title, {0, 240, 240, 255});
        y += line * 2;
        for (size_t i = 0; i < p.rows.size(); ++i, y += line) {
            const SDL_Color c = int(i) == pageIndex[int(page)] ? SDL_Color{255, 255, 0, 255} : SDL_Color{255, 255, 255, 255};
            put(p.labelX, y, p.rows[i].label, c);
            put(.602f, y, p.rows[i].value, c);
        }
    }
    static std::string keysText(uint64_t keys) {   // arrow and attacks
        const int x = int(keys & 1) - int(keys >> 1 & 1), y = int(keys >> 2 & 1) - int(keys >> 3 & 1);
        static constexpr char arrows[3][3]{{5, 1, 6}, {3, ' ', 4}, {7, 2, 8}};
        std::string text(1, arrows[y + 1][x + 1]);
        static constexpr const char* names[]{"LP", "MP", "HP", "LK", "MK", "HK"};
        for (int i = 0; i < 6; ++i) if (keys >> (4 + i) & 1) { text += ' '; text += names[i]; }
        return text;
    }
    void drawCheats(int w, int h) {   // under the clock, in every fight that is not Training
        if (screen != Screen::Game || !game) return;
        auto& m = game->machine();
        if (m.Read16(0xFF8000) != 2 || m.Read16(0xFF8004) != 4 || m.Read16(0xFF8008) != 6 || m.Read8(0xFF4201) == 4) return;
        const auto text = training.options().active();
        if (text.empty()) return;
        const auto s = stageOf(w, h);
        const float high = s.h * .02f, step = s.w * .0145f;
        const float wide = step * float(text.size()), x = s.x + (s.w - wide) / 2, y = s.y + s.h * (config.meter == 2 ? .345f : .205f);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 150);
        const SDL_FRect strip{x - step * .7f, y - high * .35f, wide + step * 1.4f, high * 1.7f};
        SDL_RenderFillRect(renderer, &strip);
        font.draw(x, y, text, high, step, {255, 170, 60, 255});
    }
    // The viewer's bar: how far it is, and what each button does. It goes away by itself.
    void drawWatch(int w, int h) {
        if (!watch.on || screen != Screen::Game) return;
        const auto s = stageOf(w, h);
        const Text t{renderer, std::max(1, h / 360)}, big{renderer, std::max(2, h / 150)};
        const float middle = s.x + s.w / 2;
        const auto name = [this](unsigned i) { const std::string n = padLast ? buttonName(input.binding(0, i)) : keyName(input.key(0, i)); return n == "RETURN" ? std::string("ENTER") : n; };
        const auto box = [&](float x, float y, float bw, float bh, SDL_Color c) {
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
            const SDL_FRect r{x, y, bw, bh};
            SDL_RenderFillRect(renderer, &r);
        };
        if (watch.side >= 0 && watch.ready) {
            const std::string ready = std::string("GET READY, ") + (watch.side ? "2P" : "1P");
            const float wide = big.width(ready) + 10 * big.k, y = s.y + s.h * .4f;
            box(middle - wide / 2, y - 5 * big.k, wide, 17.f * big.k, {10, 10, 16, 210});
            big.center(middle, y, ready, look.title);
        }
        const bool still = watch.paused || watch.ended;
        if (!still && !watch.ready && SDL_GetTicks() >= watch.shownUntil && !rewinding) return;
        std::vector<std::string> lines;
        const auto start = name(10);
        if (watch.side >= 0) lines = {start + ": AGAIN FROM HERE", "HOLD " + start + ": BACK TO THE REPLAY"};
        else {
            lines = {(padLast ? "LEFT / RIGHT" : keyName(input.key(0, 1)) + " / " + keyName(input.key(0, 0))) + ": 5 SECONDS   " + name(6) + ": FASTER   " + start + (watch.ended ? ": FROM THE START" : watch.paused ? ": GO ON" : ": PAUSE"),
                     name(4) + ": TAKE 1P   " + name(5) + ": TAKE 2P   " + name(7) + ": BACK TO THE LIST"};
        }
        const float wide = std::min(s.w * .96f, 420.f * t.k), high = (watch.side < 0 ? 46.f : 26.f) * t.k, x = middle - wide / 2, y = s.y + s.h - high - s.h * .16f;
        box(x, y, wide, high, {10, 10, 16, 215});
        box(x, y, wide, float(t.k), look.accent);
        float at = y + 6 * t.k;
        if (watch.side < 0) {
            const uint64_t all = playback.frames.size() - watchStart, now = gameFrame - watchStart;
            const std::string left = timeOf(now), right = timeOf(all);
            t.draw(x + 6 * t.k, at, left, look.text);
            t.draw(x + wide - 6 * t.k - t.width(right), at, right, look.grey);
            const float from = x + 12 * t.k + t.width(left), room = wide - 24 * t.k - t.width(left) - t.width(right);
            box(from, at + 2 * t.k, room, 3.f * t.k, look.rule);
            box(from, at + 2 * t.k, room * float(now) / float(std::max<uint64_t>(1, all)), 3.f * t.k, look.accent);
            at += 15 * t.k;
        }
        for (const auto& line : lines) { t.center(middle, at, line, look.text); at += 11 * t.k; }
    }
    void drawTrainingInfo(int w, int h) {
        if (screen != Screen::Game || !game || !hypersfa::Training::fighting(game->machine())) return;
        const auto s = stageOf(w, h);
        const float high = s.h * .024f, step = s.w * .0175f, line = s.h * .034f;
        const SDL_Color white{255, 255, 255, 255}, yellow{255, 255, 0, 255};
        const float top = config.meter == 2 ? .34f : .19f;   // under the frame meter
        if (attackData) {
            const std::pair<const char*, int> rows[]{{"DAMAGE", training.damage}, {"HITS", training.combo}, {"MAX", training.best}};
            float y = s.y + s.h * top;
            for (const auto& [label, value] : rows) {
                const auto number = std::to_string(value);
                font.draw(s.x + s.w * .76f, y, label, high, step, white);
                font.draw(s.x + s.w * .97f - step * number.size(), y, number, high, step, yellow);
                y += line;
            }
        }
        if (keyInput == 1) {
            font.draw(s.x + s.w * .05f, s.y + s.h * (config.meter == 1 ? .72f : .83f), keysText(keysNow[0]), high, step, white);
            font.draw(s.x + s.w * .55f, s.y + s.h * (config.meter == 1 ? .72f : .83f), keysText(keysNow[1]), high, step, white);
        } else if (keyInput == 2) {
            float y = s.y + s.h * top;
            for (size_t i = 0; i < keysLog.size(); ++i, y += line) {
                auto count = std::to_string(keysLog[i].second);
                font.draw(s.x + s.w * .03f, y, std::string(3 - count.size(), ' ') + count + "  " + keysText(keysLog[i].first), high, step, i ? white : yellow);
            }
        }
        if (practice.dummy == hypersfa::TrainingOptions::Record) {
            char text[24];
            std::snprintf(text, sizeof text, "SLOT %u %02d/60", more.recordTo + 1, int(training.recorded() / 60));
            font.draw(s.x + s.w * .5f - step * 6, s.y + s.h * top, text, high, step, {255, 90, 80, 255});
        }
    }
    // REPLAYS (fight_replay.h)
    hypersfa::FightList fights;
    int fightDoes = 0;                   // with the chosen one: 0 watch, 1 save, 2 delete
    int fightPage = 0;
    static constexpr int fightsAPage = 10;
    static std::string dateOf(const std::string& when, bool year) {   // 20261229_160112
        static constexpr const char* months[]{"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
        if (when.size() < 13) return "";
        const int month = std::clamp(std::atoi(when.substr(4, 2).c_str()), 1, 12);
        return when.substr(6, 2) + " " + months[month - 1] + (year ? " " + when.substr(0, 4) : "") + " " + when.substr(9, 2) + ":" + when.substr(11, 2);
    }
    static std::string timeOf(uint64_t frames) {
        char t[16];
        std::snprintf(t, sizeof t, "%u:%02u", unsigned(frames / 3600), unsigned(frames / 60 % 60));
        return t;
    }
    std::vector<Row> fightRows() {
        std::vector<Row> rows;
        if (watch.on) rows.push_back({"BACK TO YOUR GAME", "", [this](int d) { if (!d) { stopWatching(); resume(); } }, true, Row::Action, "IT IS AS YOU LEFT IT."});
        rows.push_back({"SAVE FIGHTS", hypersfa::FightList::names[config.fights], [this](int d) { constexpr unsigned n = hypersfa::FightList::ways; config.fights = (config.fights + (d < 0 ? n - 1 : 1)) % n; saveConfig(); }, true, Row::Value,
                        "WHICH ONES ARE KEPT WHEN THEY END. THE ONES YOU SAVE, HERE OR WITH F5, ALWAYS STAY. TRAINING ONLY WITH F5."});
        const int count = int(fights.items.size()), pages = std::max(1, (count + fightsAPage - 1) / fightsAPage);
        fightPage = std::clamp(fightPage, 0, pages - 1);
        if (pages > 1) rows.push_back({"PAGE", std::to_string(fightPage + 1) + " / " + std::to_string(pages), [this, pages](int d) { fightPage = (fightPage + (d < 0 ? pages - 1 : 1)) % pages; }, true, Row::Value, "THE NEWEST FIGHTS ARE ON THE FIRST ONE."});
        rows.push_back({count ? std::to_string(count) + (count == 1 ? " FIGHT" : " FIGHTS") : "NO FIGHTS YET", "", {}, false, Row::Title});
        if (!count) rows.push_back({"THEY WILL BE HERE WHEN THEY END", "", {}, false, Row::Note});
        for (int i = fightPage * fightsAPage; i < std::min(count, (fightPage + 1) * fightsAPage); ++i) {
            const auto& item = fights.items[size_t(i)];
            const auto& a = item.about;
            const auto who = [&](int s) { return a.names[s] + (a.styles[s].empty() ? "" : " (" + a.styles[s] + ")"); };
            rows.push_back({a.title(), dateOf(a.when, false), [this, i](int d) {
                if (d) { fightDoes = (fightDoes + (d < 0 ? 2 : 1)) % 3; return; }
                const auto chosen = fights.items[size_t(i)];
                if (!fightDoes) { watchFight(chosen.file); return; }
                std::error_code e;
                if (fightDoes == 1) {
                    if (chosen.saved) { say("IT WAS ALREADY SAVED"); return; }
                    fs::rename(chosen.file, root / "replays" / chosen.file.filename(), e);
                    say(e ? "IT COULD NOT BE SAVED" : "SAVED: IT WILL ALWAYS STAY");
                } else say(fs::remove(chosen.file, e) ? "DELETED" : "IT COULD NOT BE DELETED");
                fightDoes = 0;
                fights.look(root / "replays");
            }, true, Row::Fight, who(0) + " VS " + who(1) + ". " + (a.winner ? std::to_string(a.winner) + "P WINS. " : "") + timeOf(a.length) + ", " + dateOf(a.when, true) + (item.saved ? ". SAVED." : "."),
                item.saved ? "*" : "", false, fightDoes == 2});
        }
        return rows;
    }
    std::vector<Row> controlRows() {
        std::vector<Row> rows;
        rows.push_back({"PLAYER", std::to_string(remapPlayer + 1), [this](int) { remapPlayer ^= 1; }, true, Row::Value, "WHOSE CONTROLS ARE SHOWN BELOW."});
        rows.push_back({"GAMEPAD", upper(input.device_name(remapPlayer)), [this](int) {
            auto list = input.devices();
            if (list.empty()) return;
            auto* current = input.device(remapPlayer);
            auto id = current ? padhub::GetGamepadID(current) : 0;
            size_t next = 0;
            for (size_t i = 0; i < list.size(); ++i) if (list[i].id == id) next = (i + 1) % list.size();
            input.select_device(remapPlayer, list[next].id);
        }, !input.devices().empty(), Row::Value, input.devices().empty() ? "THERE IS NO GAMEPAD CONNECTED." : "WHICH ONE THIS PLAYER USES."});
        rows.push_back({"", "KEYBOARD", {}, false, Row::Title, "", "GAMEPAD"});
        const auto ask = [this](unsigned i) { return [this, i](int d) {
            if (d) return;
            input.capture(menuBox ? rhk::ui::Capture::Gamepad : rhk::ui::Capture::Keyboard, remapPlayer, i);
            asking = i;
            if (!input.capturing()) say(input.notice());
        }; };
        const char* help = "ENTER, AND THEN THE NEW KEY OR BUTTON. IF ANOTHER ACTION HAD IT, THEY ARE SWAPPED. IT IS KEPT IN CONTROLS.INI.";
        for (unsigned i = 0; i < input.count(); ++i)
            rows.push_back({input.action(i).name, keyName(input.key(remapPlayer, i)), ask(i), true, Row::Bind, help, buttonName(input.binding(remapPlayer, i))});
        rows.push_back({"REWIND (BOTH)", keyName(rewindKeys.key), [this](int d) { if (!d) askingRewind = true; }, true, Row::Bind, "HELD, IT GOES BACK IN TIME. THE SAME KEY AND BUTTON FOR BOTH PLAYERS.", buttonName(rewindKeys.button)});
        rows.push_back({"FACTORY SETTINGS", "", [this](int d) { if (!d) { input.reset(); rewindKeys = {}; saveInput(); say("CONTROLS: FACTORY SETTINGS"); } }, true, Row::Action, "THE KEYS AND BUTTONS OF BOTH PLAYERS, AS THEY CAME.", "", false, true});
        return rows;
    }
    unsigned asking = 0;                 // the action that waits for its key
    // The rewind has a key and a button of its own, the same for both players: the engine's list of actions stays as it is.
    hypersfa::RewindKeys rewindKeys;
    bool askingRewind = false;
    bool keyTaken(int key) const {   // somebody plays with it: F1 is then not the menu's
        for (unsigned p = 0; p < 2; ++p) for (unsigned a = 0; a < input.count(); ++a) if (input.key(p, a) == key) return true;
        return rewindKeys.key == key;
    }
    static std::string upper(std::string s) { for (char& c : s) c = char(std::toupper((unsigned char)c)); return s; }
    static std::string keyName(int key) { return key ? upper(hypersfa::ControlsFile::keyName(key)) : "NOT SET"; }
    static std::string buttonName(const rhk::ui::Binding& b) { return b.kind == rhk::ui::PadKind::None ? "NOT SET" : hypersfa::ControlsFile::buttonName(b); }
    std::string rewindName() const {
        const bool pad = rewindKeys.button.kind != rhk::ui::PadKind::None;
        return !rewindKeys.key && pad ? buttonName(rewindKeys.button) : keyName(rewindKeys.key) + (pad ? " OR " + buttonName(rewindKeys.button) : "");
    }
    void askRewind(const SDL_Event& e) {
        int key = 0;
        rhk::ui::Binding button{};
        if (e.type == SDL_EVENT_KEY_DOWN) {
            if (e.key.repeat) return;
            if (e.key.scancode == SDL_SCANCODE_ESCAPE || menuBox) { askingRewind = false; return; }
            key = e.key.scancode;
            if ((key >= SDL_SCANCODE_F1 && key <= SDL_SCANCODE_F12 && key != SDL_SCANCODE_F4) || key == SDL_SCANCODE_TAB) { say(keyName(key) + " HAS ANOTHER USE"); return; }
        } else if (menuBox && e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) button = {rhk::ui::PadKind::Button, e.gbutton.button};
        else if (menuBox && e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && e.gaxis.axis >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER && e.gaxis.value > input.deadzone()) button = {rhk::ui::PadKind::AxisPositive, e.gaxis.axis};
        else return;
        for (unsigned p = 0; p < 2; ++p) for (unsigned a = 0; a < input.count(); ++a)
            if (key ? input.key(p, a) == key : input.binding(p, a) == button) {
                say((key ? keyName(key) : buttonName(button)) + " IS " + input.action(a).name + " OF PLAYER " + std::to_string(p + 1));
                return;
            }
        if (key) rewindKeys.key = key; else rewindKeys.button = button;
        askingRewind = false;
        saveInput();
    }
    void saveInput() {
        if (const auto error = controls.write(hypersfa::ControlsFile::text(input, rewindKeys)); !error.empty()) say("CANNOT SAVE controls.ini: " + error);
    }

#ifdef HYPERSFA_DEV
    static constexpr const char* versionText = "V" APP_VERSION " DEV";
#else
    static constexpr const char* versionText = "V" APP_VERSION;
#endif
    // The menu, as in the author's other ports: a panel in the middle, what can be done on the left, the options of the
    // category on the right, and below what the chosen line does and the keys of the moment.
    static constexpr int panelW = 440, panelH = 300, lineH = 12, listTop = 34, optionsAt = 144, padAt = 356;
    struct Entry { const char* name; const char* help; };
    static Entry entry(int i) {
        static constexpr Entry list[entries]{
            {"RESUME", "BACK TO THE GAME."},
            {"TRAINING", "WHAT IS SEEN OF THE FIGHT, IN ANY MODE."},
            {"VIDEO & SOUND", "THE SHAPE OF THE SCREEN, THE WINDOW AND THE VOLUME."},
            {"GAME", "DIFFICULTY, DAMAGE, TIME, ROUNDS, AND WHO PLAYS IN VERSUS."},
            {"CONTROLS", "THE KEYS AND THE GAMEPAD'S BUTTONS OF BOTH PLAYERS."},
            {"CHEATS", "LIFE, GAUGES AND TIME, AND WHO COMES NEXT AND WHERE."},
            {"REPLAYS", "YOUR LAST FIGHTS: WATCH THEM, AND TAKE THE CONTROLS IN THE MIDDLE OF ONE."},
            {"HELP", "WHAT EVERY KEY DOES, AND ABOUT THIS PORT."},
            {"RESTART GAME", "TURNS THE GAME OFF AND ON AGAIN. THE FIGHT IN PROGRESS IS LOST."},
            {"QUIT GAME", "CLOSES THE PROGRAM. THE OPTIONS ARE ALREADY SAVED."}};
        return list[i];
    }
    bool padLast = false;                // the last thing used was a gamepad: the keys below are its buttons
    void drawMenu(int w, int h) {
        const int k = std::max(1, int(std::min(w * .98f / panelW, h * .98f / panelH)));
        const float x0 = std::floor((w - panelW * k) / 2.f), y0 = std::floor((h - panelH * k) / 2.f);
        const Text t{renderer, k};
        const auto box = [&](float x, float y, float bw, float bh, SDL_Color c) {
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
            const SDL_FRect r{x0 + x * k, y0 + y * k, bw * k, bh * k};
            SDL_RenderFillRect(renderer, &r);
            return r;
        };
        const auto write = [&](float x, float y, const std::string& s, SDL_Color c) { t.draw(x0 + x * k, y0 + y * k, s, c); };
        const auto wide = [](const std::string& s) { return float(s.size() * Text::advance); };
        spots.clear();
        box(0, 0, panelW, panelH, look.panel);
        box(0, 0, panelW, 2, look.accent);
        write(12, 11, "HYPER STREET FIGHTER ALPHA MAX", look.text);
        write(12 + 32 * 6, 11, versionText, look.grey);
        box(10, 25, panelW - 20, 1, look.rule);

        // left
        float y = listTop;
        for (int i = 0; i < entries; ++i) {
            if (i == First || i == Restart) { box(12, y, optionsAt - 34, 1, look.rule); y += 7; }
            const bool here = i == menuLeft;
            const auto place = box(7, y - 2, optionsAt - 22, lineH, here ? menuRight ? look.accentDim : look.accent : SDL_Color{0, 0, 0, 0});
            const bool really = here && sure == i && (i == Restart || i == Quit);
            write(12, y, really ? i == Quit ? "REALLY QUIT?" : "REALLY RESTART?" : entry(i).name, here ? menuRight ? look.title : look.onAccent : look.grey);
            spots.push_back({place, false, i, 0});
            y += lineH;
            if (i == Resume || i == Restart - 1) y += 2;
        }
        box(optionsAt - 9, listTop, 1, 206, look.rule);

        // right
        const auto rows = menuRows(menuPage);
        const bool faint = menuLeft == Resume || menuLeft >= Restart;   // no category is chosen: only the last one seen
        if (!faint || menuRight) settleRow(rows);
        const float right = panelW - 12;
        y = listTop;
        for (int i = 0; i < int(rows.size()); ++i) {
            const Row& row = rows[i];
            if (row.gap) y += 6;
            const bool here = menuRight && i == menuRow[menuPage];
            const SDL_Color name = faint || !row.enabled && row.kind != Row::Note ? look.off : here ? look.text : look.grey;
            if (row.kind == Row::Title) {
                write(optionsAt, y, row.label, faint ? look.off : look.title);
                const float from = optionsAt + wide(row.label) + (row.label.empty() ? 0 : 4);
                if (row.other.empty()) box(from, y + 3, right - from, 1, look.rule);
                else { write(padAt - 86, y, row.value, faint ? look.off : look.title); write(padAt, y, row.other, faint ? look.off : look.title); }
            } else if (row.kind == Row::Bind) {
                if (here) box(optionsAt - 5, y - 2, right + 5 - (optionsAt - 5), lineH, look.accentDim);
                const bool waits = here && (input.capturing() || askingRewind);
                for (int b = 0; b < 2; ++b) {
                    const float at = b ? padAt : padAt - 86;
                    const bool mine = here && menuBox == b;
                    const auto place = box(at - 4, y - 2, b ? right + 5 - (at - 4) : 86, lineH, mine ? look.accent : SDL_Color{0, 0, 0, 0});
                    const auto& value = b ? row.other : row.value;
                    write(at, y, mine && waits ? "PRESS IT" : Text::cut(value, b ? 12 : 13), faint ? look.off : mine ? look.onAccent : value == "NOT SET" ? look.off : here ? look.text : look.grey);
                    spots.push_back({place, true, i, b});
                }
                write(optionsAt, y, row.label, name);
            } else {
                const auto place = box(optionsAt - 5, y - 2, right + 5 - (optionsAt - 5), lineH, here ? look.accentDim : SDL_Color{0, 0, 0, 0});
                if (here) box(optionsAt - 5, y - 2, 2, lineH, row.enabled ? look.accent : look.off);
                write(optionsAt, y, row.label, name);
                if (!row.other.empty()) write(optionsAt + wide(row.label) + 12, y, row.other, faint ? look.off : look.title);
                std::string value = Text::cut(row.value, size_t((right - optionsAt - wide(row.label)) / Text::advance) - (row.kind == Row::Note ? 1 : 6));
                if (row.kind == Row::Action) value = here && sure == -1 ? "AGAIN TO CONFIRM" : "";
                else if (here && row.kind == Row::Fight) value = sure == -1 ? "AGAIN TO DELETE" : std::string("< ") + (fightDoes == 0 ? "WATCH" : fightDoes == 1 ? "SAVE" : "DELETE") + " >";
                else if (here && row.enabled) value = "< " + value + " >";
                else if (row.kind == Row::Value) value += "  ";
                write(right - wide(value), y, value, faint || !row.enabled && row.kind != Row::Note ? look.off : here ? sure == -1 ? look.warn : look.title : look.text);
                if (row.chosen()) spots.push_back({place, true, i, 0});
            }
            y += lineH;
        }

        // below
        box(10, 247, panelW - 20, 1, look.rule);
        std::string help, keys;
        SDL_Color shade = look.text;
        const std::string ok = padLast ? "A" : "ENTER", back = padLast ? "B" : "BACKSPACE", close = padLast ? "START: BACK TO THE GAME" : "ESC: BACK TO THE GAME";
        if (input.capturing() || askingRewind) {
            help = std::string("PRESS THE ") + (menuBox ? "BUTTON" : "KEY") + " FOR " + (askingRewind ? "REWIND" : input.action(asking).name + ", PLAYER " + std::to_string(remapPlayer + 1)) + ".";
            shade = look.title;
            keys = "ESC: LEAVE IT AS IT WAS";
        } else if (menuRight) {
            const Row& row = rows[menuRow[menuPage]];
            help = row.help;
            if (!row.enabled) shade = look.warn;
            keys = std::string(row.kind == Row::Bind ? ok + ": CHANGE   " : row.kind == Row::Action ? ok + ": CHOOSE   " : row.kind == Row::Fight ? ok + ": DO IT   < >: PICK   " : "LEFT/RIGHT: CHANGE   ") + back + ": BACK   " + close;
        } else {
            help = sure ? sure == Quit ? "CHOOSE IT AGAIN AND THE PROGRAM CLOSES. ANYTHING ELSE: NO." : "CHOOSE IT AGAIN AND THE GAME STARTS OVER. ANYTHING ELSE: NO." : entry(menuLeft).help;
            if (sure) shade = look.warn;
            keys = "UP/DOWN: MOVE   " + (menuLeft == First + Help ? "" : ok) + (menuLeft == First + Help ? "" : menuLeft > Resume && menuLeft < First + Help ? ": ITS OPTIONS   " : ": CHOOSE   ") + close;
        }
        y = 254;
        for (const auto& line : Text::wrap(help, 69)) { write(12, y, line, shade); y += 10; if (y > 274) break; }
        write(12, 287, keys, look.grey);
    }

    void drawStopped(int w, int h) {
        const Text big{renderer, std::max(1, h / 240)}, small{renderer, std::max(1, h / 360)};
        big.center(w / 2.f, h * 0.36f, "HYPER STREET FIGHTER ALPHA MAX", look.title);
        small.center(w / 2.f, h * 0.5f, stopped, {220, 110, 90, 255});
        small.center(w / 2.f, h - 40.f * small.k, "ENTER / A: TRY AGAIN    ESC: QUIT", look.grey);
    }

    // If one turn of the program takes more than 1/4 of a second, the log says where the time went.
    unsigned padsSeen = 0;
    void notePause(Uint64 events, Uint64 emulation, Uint64 drawing) {
        const Uint64 pads = padhub::hub().takeSlowestOver(250);
        if (events + emulation + drawing < 250 && !pads) return;
        log.write("slow: events " + std::to_string(events) + " ms, game " + std::to_string(emulation) + " ms, drawing " + std::to_string(drawing) + " ms" +
                  (pads ? ", controller scan " + std::to_string(pads) + " ms (on its own thread, does not stop the game)" : "") + "; " + state());
    }
    void render() {
        int w, h;
        SDL_GetRenderOutputSize(renderer, &w, &h);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        if (screen == Screen::Stopped) drawStopped(w, h);
        else { drawPicture(w, h); drawHitboxes(w, h); drawTrainingInfo(w, h); drawCheats(w, h); drawMeter(w, h); drawWatch(w, h); }
        if (screen == Screen::Training) drawTraining(w, h);
        if (screen == Screen::Pause) drawMenu(w, h);
        if (showState && game) {
            auto& m = game->machine();
            char line[96];
            std::snprintf(line, sizeof line, "8000=%04X 8004=%04X 8008=%04X 800C=%04X 4201=%02X",
                          m.Read16(0xFF8000), m.Read16(0xFF8004), m.Read16(0xFF8008), m.Read16(0xFF800C),
                          m.Read8(0xFF4201));
            Text t{renderer, std::max(1, h / 360)};
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 200);
            SDL_FRect box{0, h - 8 * t.k * 2.2f, float(w), 8 * t.k * 2.2f};
            SDL_RenderFillRect(renderer, &box);
            t.draw(8 * t.k, h - 8 * t.k * 1.6f, line, {120, 255, 160, 255});
        }
        if (rewinding && game) {
            char line[64];
            std::snprintf(line, sizeof line, "<< REWIND  -%.1f S%s", double(rewoundFrom - gameFrame) / 60, gameFrame <= rewind.oldest() ? "  NO MORE" : rewindSpeed == 4 ? "  X4" : rewindSpeed == 2 ? "  X2" : "");
            Text t{renderer, std::max(1, h / 300)};
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 170);
            const float u = 8.f * t.k;
            SDL_FRect box{w / 2.f - 12 * u, h * .955f - u, 24 * u, 3 * u};
            SDL_RenderFillRect(renderer, &box);
            t.center(w / 2.f, h * .955f, line, {255, 230, 120, 255});
        }
        if (!notice.empty() && SDL_GetTicks() < noticeUntil) {
            Text t{renderer, std::max(1, h / 360)};
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 170);
            SDL_FRect box{0, 0, float(w), 8 * t.k * 2.2f};
            SDL_RenderFillRect(renderer, &box);
            t.draw(8 * t.k, 8 * t.k * 0.6f, notice, {255, 230, 120, 255});
        }
        SDL_RenderPresent(renderer);
    }

    // ------------------------------------------------------------ eventos
    std::string place() const {          // where it is, for the log
        static constexpr const char* screens[]{"stopped", "game", "menu", "training menu"};
        std::string t = screens[int(screen)];
        if (screen == Screen::Pause) t += std::string(" ") + entry(menuLeft).name + (menuRight ? " > line " + std::to_string(menuRow[menuPage]) : "") + (sure ? " (asking)" : "");
        if (input.capturing() || askingRewind) t += ", waiting for a key";
        if (rewinding) t += ", rewinding";
        if (frozen) t += ", frozen with F9";
        return t;
    }
    std::string state() const {
        std::string t = place() + ", frame " + std::to_string(gameFrame);
        if (!game) return t;
        auto& m = const_cast<alpha::NativeGame&>(*game).machine();
        char line[160];
        std::snprintf(line, sizeof line, ", mode %d, phase %X/%X/%X/%X, fighters %02X %02X, stage %d (asked %u), %s, frame meter %u, hitboxes %d",
                      m.Read8(0xFF4201), m.Read16(0xFF8000), m.Read16(0xFF8004), m.Read16(0xFF8008), m.Read16(0xFF800C), m.Read8(0xFF8517), m.Read8(0xFF8917),
                      m.Read16(0xFF8100) / 2, stage.choice, wideNow() ? "16:9" : "4:3", config.meter, int(config.hitboxes));
        return t + line;
    }
    void pause() {
        titleExit.on = false; screen = Screen::Pause; sure = 0;
        menuRight = false;
        menuLeft = Resume;
        if (menuReturn) enterCategory(menuPage);                         // where it was left, if it was among the options
        heldNav = padHeld().first; heldNext = SDL_GetTicks() + 400;
        if (audio) SDL_PauseAudioStreamDevice(audio);
        log.write("menu opened: " + state());
        keepOnDisk(true);
    }
    void settleRow(const std::vector<Row>& rows) {   // the cursor stays on a line that can be chosen
        int& row = menuRow[menuPage];
        row = std::clamp(row, 0, int(rows.size()) - 1);
        for (size_t i = 0; i < rows.size() && !rows[row].chosen(); ++i) row = (row + 1) % int(rows.size());
    }
    void enterCategory(int page) {
        if (page == Replays) { fights.look(root / "replays"); fightDoes = 0; }
        menuPage = page;
        menuLeft = First + page;
        const auto rows = menuRows(page);
        menuRight = std::any_of(rows.begin(), rows.end(), [](const Row& r) { return r.chosen(); });   // HELP is only read
        if (menuRight) settleRow(rows);
    }
    void moveLeft(int to) { menuLeft = to; sure = 0; if (to >= First && to < Restart) menuPage = to - First; }
    static const char* navName(Nav n) {
        static constexpr const char* names[]{"none", "up", "down", "left", "right", "accept", "back", "menu", "category before", "category after"};
        return names[int(n)];
    }
    void menu(Nav n) {
        log.step(std::string("menu: ") + navName(n) + ", in " + place());
        if (n == Nav::Before || n == Nav::After) {
            const bool in = menuRight;
            moveLeft(First + (menuPage + (n == Nav::After ? 1 : categories - 1)) % categories);
            menuRight = false;
            if (in) enterCategory(menuPage);
            return;
        }
        if (n != Nav::Accept) {
            const bool asked = sure != 0;
            sure = 0;
            if (asked && n == Nav::Back) return;
        }
        if (!menuRight) {
            if (n == Nav::Up || n == Nav::Down) moveLeft((menuLeft + (n == Nav::Up ? entries - 1 : 1)) % entries);
            else if (n == Nav::Back) resume();
            else if (menuLeft >= First && menuLeft < Restart) { if (n == Nav::Accept || n == Nav::Right) enterCategory(menuLeft - First); }
            else if (n == Nav::Accept) {
                if (menuLeft == Resume) resume();
                else if (sure != menuLeft) sure = menuLeft;
                else if (menuLeft == Quit) { log.write("QUIT GAME"); running = false; }
                else { sure = 0; log.write("RESTART GAME"); closeGame(); launch(); }
            }
            return;
        }
        const auto rows = menuRows(menuPage);
        settleRow(rows);
        int& at = menuRow[menuPage];
        const Row& row = rows[at];
        if (n == Nav::Up || n == Nav::Down) {
            const int by = n == Nav::Up ? int(rows.size()) - 1 : 1;
            fightDoes = 0;
            for (size_t tries = 0; tries < rows.size(); ++tries) if (rows[at = (at + by) % int(rows.size())].chosen()) break;
        } else if (n == Nav::Back) menuRight = false;
        else if (row.kind == Row::Bind && n != Nav::Accept) {
            if (n == Nav::Left && !menuBox) menuRight = false;
            else menuBox = n == Nav::Right;
        } else if (row.kind == Row::Action && n != Nav::Accept) { if (n == Nav::Left) menuRight = false; }
        else if (!row.enabled) { if (n == Nav::Left) menuRight = false; }
        else if (row.asks && !sure && n == Nav::Accept) sure = -1;
        else { sure = 0; row.act(n == Nav::Left ? -1 : n == Nav::Right ? 1 : 0); }
    }
    void mouse(SDL_Event e) {
        if (e.type != SDL_EVENT_MOUSE_MOTION && e.type != SDL_EVENT_MOUSE_BUTTON_DOWN) return;
        SDL_ConvertEventToRenderCoordinates(renderer, &e);
        const bool click = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        const SDL_FPoint p = click ? SDL_FPoint{e.button.x, e.button.y} : SDL_FPoint{e.motion.x, e.motion.y};
        for (const auto spot : spots) {
            if (!SDL_PointInRectFloat(&p, &spot.at)) continue;
            if (spot.right) {
                if (!menuRight || menuRow[menuPage] != spot.index) sure = 0;
                menuRight = true; menuLeft = First + menuPage; menuRow[menuPage] = spot.index; menuBox = spot.box;
            } else if (click || !menuRight) {                            // passing over the left does not take the cursor out of the options
                if (menuLeft != spot.index) moveLeft(spot.index);
                menuRight = false;
            }
            if (click) log.step("menu: click");
            if (click && e.button.button == SDL_BUTTON_LEFT) menu(Nav::Accept);
            else if (click && e.button.button == SDL_BUTTON_RIGHT && spot.right) {
                const auto rows = menuRows(menuPage);
                if (rows[spot.index].kind == Row::Value) menu(Nav::Left);
            }
            return;
        }
    }
    std::pair<Nav, bool> padHeld() const {   // the direction held on a gamepad, and whether it is the stick
        for (unsigned p = 0; p < 2; ++p) {
            auto* pad = input.device(p);
            if (!pad) continue;
            static constexpr std::pair<SDL_GamepadButton, Nav> dpad[]{{SDL_GAMEPAD_BUTTON_DPAD_UP, Nav::Up}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, Nav::Down}, {SDL_GAMEPAD_BUTTON_DPAD_LEFT, Nav::Left}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, Nav::Right}};
            for (const auto& [button, nav] : dpad) if (padhub::GetGamepadButton(pad, button)) return {nav, false};
            const int x = padhub::GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX), y = padhub::GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
            if (std::max(std::abs(x), std::abs(y)) < 20000) continue;
            return {std::abs(y) >= std::abs(x) ? y < 0 ? Nav::Up : Nav::Down : x < 0 ? Nav::Left : Nav::Right, true};
        }
        return {Nav::None, false};
    }
    void holdNav() {   // in a menu: the stick moves as the d-pad does, and both repeat while they are held
        if ((screen != Screen::Pause && screen != Screen::Training) || input.capturing() || askingRewind) return;
        const auto [nav, stick] = padHeld();
        const uint64_t now = SDL_GetTicks();
        if (nav != heldNav) {
            heldNav = nav; heldNext = now + 400;
            if (stick) { padLast = true; go(nav); }
        } else if (nav != Nav::None && now >= heldNext) { heldNext = now + 90; go(nav); }
    }
    void go(Nav n) {
        if (screen == Screen::Pause) menu(n);
        else if (screen == Screen::Training) moveMenu(n, trainingPage().rows, pageIndex[int(page)]);
    }
    void resume() {
        log.write("back to the game");
        if (screen == Screen::Training) saveConfig();   // its options are in config.ini too
        saveTakes();
        menuReturn = screen == Screen::Pause && menuRight;
        screen = Screen::Game; restartClock(); blockActions = true;
        sure = 0;
        padMenuReady = true;
        for (unsigned p = 0; p < 2; ++p) if (auto* pad = input.device(p)) padMenuReady &= !padhub::GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START) && !padhub::GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK);
        if (audio) SDL_ResumeAudioStreamDevice(audio);
    }
    void moveMenu(Nav n, std::vector<Row> rows, int& index) {
        const int count = int(rows.size());
        if ((n == Nav::Accept || n == Nav::Left || n == Nav::Right) && !rows[index].enabled) return;
        if (n == Nav::Up) index = (index + count - 1) % count;
        else if (n == Nav::Down) index = (index + 1) % count;
        else if (n == Nav::Accept) rows[index].act(0);
        else if (n == Nav::Left) rows[index].act(-1);
        else if (n == Nav::Right) rows[index].act(1);
    }

    void handle(const SDL_Event& e) {
        if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) readEdited();
        if (e.type == SDL_EVENT_QUIT) { log.write("the window is closed"); running = false; return; }
        // Control capture: the mapper consumes the events until it finishes.
        if (input.capturing()) {
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE) { input.cancel(); return; }
            if (input.event(e) == rhk::ui::InputEvent::Changed) saveInput();
            return;
        }
        if (askingRewind) { input.event(e); askRewind(e); return; }
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_UP && (e.gbutton.button == SDL_GAMEPAD_BUTTON_START || e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK))
            if (auto* pad = padhub::GetGamepadFromID(e.gbutton.which))
                padMenuReady |= !padhub::GetGamepadButton(pad, e.gbutton.button == SDL_GAMEPAD_BUTTON_START ? SDL_GAMEPAD_BUTTON_BACK : SDL_GAMEPAD_BUTTON_START);
        input.event(e); // controllers being connected and disconnected
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.scancode >= SDL_SCANCODE_F1 && e.key.scancode <= SDL_SCANCODE_F12) log.step(std::string("key ") + SDL_GetScancodeName(e.key.scancode) + ", in " + place());
        if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) log.step("another window is in front");
        if (e.type == SDL_EVENT_RENDER_DEVICE_RESET || e.type == SDL_EVENT_RENDER_DEVICE_LOST) { log.write("THE GRAPHICS CARD WAS RESET"); screenFilter.forget(); sidePanels.forget(); }
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
            const bool altEnter = e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT);
            if (e.key.scancode == SDL_SCANCODE_F11 || altEnter) { config.fullscreen = !config.fullscreen; applyVideo(); saveConfig(); return; }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F10) { showState = !showState; return; }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F12) { saveScreenshot(); return; }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F7) { saveHistory(); return; }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F9) { toggleFreeze(); return; }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F8) { if (!frozen) toggleFreeze(); else stepOnce = true; return; }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F6 && !keyTaken(SDL_SCANCODE_F6)) {
                if (e.key.mod & SDL_KMOD_SHIFT) { dumpObjects(); return; }
                config.inputs = (config.inputs + 1) % 3;
                saveConfig();
                say(std::string("INPUT HISTORY: ") + hypersfa::SidePanels::inputNames[config.inputs]);
                return;
            }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F5) { if (replaying) say("PLAYING A REPLAY: NOTHING NEW TO SAVE"); else if (e.key.mod & SDL_KMOD_SHIFT) saveReplay(false); else saveFight(); return; }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F3 && !keyTaken(SDL_SCANCODE_F3)) {
                if (e.key.mod & SDL_KMOD_SHIFT) {
                    config.hitboxes = !config.hitboxes;
                    saveConfig();
                    say(config.hitboxes ? "HITBOXES: ON" : "HITBOXES: OFF");
                    return;
                }
                config.meter = (config.meter + 1) % 3;
                saveConfig();
                say(std::string("FRAME METER: ") + hypersfa::Config::meterNames[config.meter]);
                return;
            }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F2) {   // same three choices as DISPLAY in the menu
                const int now = ((!config.wide ? 0 : config.arcadeWide ? 2 : 1) + 1) % 3;
                config.wide = now > 0;
                if (now) config.arcadeWide = now == 2;
                saveConfig();
                say(now == 0 ? "4:3 ORIGINAL" : now == 1 ? "16:9 WIDE, ARCADE IN 4:3" : "16:9 WIDE, ALL MODES");
                return;
            }
        }
        if (e.type == SDL_EVENT_KEY_DOWN && e.key.repeat && screen == Screen::Game) return;
        if (screen == Screen::Game) {
            const bool escape = e.type == SDL_EVENT_KEY_DOWN && (e.key.scancode == SDL_SCANCODE_ESCAPE || (e.key.scancode == SDL_SCANCODE_F1 && !keyTaken(SDL_SCANCODE_F1)));
            bool padMenu = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE;
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && (e.gbutton.button == SDL_GAMEPAD_BUTTON_START || e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK)) {
                if (auto* pad = padhub::GetGamepadFromID(e.gbutton.which))
                    padMenu = padhub::GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START) && padhub::GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK);
            }
            if (padMenu && e.gbutton.button != SDL_GAMEPAD_BUTTON_GUIDE) { padMenu = padMenuReady; padMenuReady = false; }
            if (titleExit.on && escape && e.key.scancode == SDL_SCANCODE_ESCAPE) { titleExit.on = false; blockActions = true; return; }   // no
            if (escape || padMenu) pause();
            return;
        }
        if (screen == Screen::Pause) mouse(e);
        const Nav n = navFromEvent(e);
        if (n == Nav::None || (n == Nav::Accept && e.type == SDL_EVENT_KEY_DOWN && e.key.repeat)) return;
        padLast = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        if (screen == Screen::Stopped) {
            if (n == Nav::Accept || (n == Nav::Menu && e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)) launch();
            else if (n == Nav::Back || (n == Nav::Menu && e.key.scancode != SDL_SCANCODE_F1)) running = false;
        } else if (n == Nav::Menu) {
            resume();                                                    // from any page
        } else if (screen == Screen::Pause) {
            menu(n);
        } else if (screen == Screen::Training) {
            if (n == Nav::Back && page == Page::Pause) resume();
            else if (n == Nav::Back) page = Page::Pause;
            else moveMenu(n, trainingPage().rows, pageIndex[int(page)]);
        }
    }

public:
    App(SDL_Window* w, SDL_Renderer* r, fs::path base) : window(w), renderer(r), root(std::move(base)), font(r) {
        settings.path = root / "config.ini";
        controls.path = root / "controls.ini";
        readSettings();
        if (fs::exists(controls.path)) readControls();
        else {   // the first time, or the first one with this file: input.cfg had them before
            std::string error;
            if (const auto old = root / "input.cfg"; fs::exists(old) && !input.load(old, error)) say("input.cfg IGNORED: " + error, 6000);
            saveInput();
        }
        SDL_SetWindowSize(window, config.windowWidth, config.windowHeight);
        SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        applyVideo();
    }
    void readSettings() {
        if (const auto problem = config.parse(settings.read()); !problem.empty()) say("config.ini: " + problem, 8000);
        loadSides();
    }
    void readControls() {
        if (const auto problem = hypersfa::ControlsFile::parse(controls.read(), input, rewindKeys); !problem.empty()) say("controls.ini: " + problem, 8000);
    }
    // Somebody edited them with the game open: it notices on coming back to its window, and before closing.
    void readEdited() {
        if (headless || input.capturing() || askingRewind) return;
        loadSides();
        if (settings.changed()) {
            say("config.ini READ AGAIN");
            const int width = config.windowWidth, height = config.windowHeight;
            readSettings();
            if (!config.rewind) rewind.clear();
            applyVideo();
            applyVolume();
            if (!config.fullscreen && (width != config.windowWidth || height != config.windowHeight)) SDL_SetWindowSize(window, config.windowWidth, config.windowHeight);
        }
        if (controls.changed()) { say("controls.ini READ AGAIN"); readControls(); }
    }
    ~App() {
        alpha::hypersfaStep = nullptr;
        screenFilter.forget();
        sidePanels.forget();
        SDL_DestroyTexture(texture);
        SDL_DestroyAudioStream(audio);
    }
    fs::path screenshot; // --screenshot: saves one frame and exits (diagnostics)
    fs::path replayFile;  // --replay FILE
    uint64_t replayPauseArg = 0;  // --replay-pause-at N
    void run() {
        if (!headless) {
            log.open(root / "log.txt", appTitle);
            int w = 0, h = 0;
            SDL_GetRenderOutputSize(renderer, &w, &h);
            log.write("window " + std::to_string(w) + "x" + std::to_string(h) + (config.fullscreen ? ", full screen" : "") + ", drawn with " + SDL_GetRendererName(renderer) +
                      ", vsync " + (config.vsync ? "on" : "off") + ", rewind " + (config.rewind ? "on" : "off") + ", SDL " + std::to_string(SDL_GetVersion()));
            if (!notice.empty()) log.write("notice: " + notice);   // about config.ini or controls.ini, from before the log was open
            findUnfinished();
        }
        if (!replayFile.empty()) startReplay(replayFile, replayPauseArg);
        else if (botFighter >= 0) startAlone();
        else launch();
        while (running) {
            SDL_Event e;
            const Uint64 t0 = SDL_GetTicks();
            if (!headless) log.alive(state());
            log.doing("attending the keys and the window");
            if (const unsigned g = padhub::hub().generation(); g != padsSeen) {   // the controller thread opened or closed one
                padsSeen = g;
                SDL_Event change{};
                change.type = SDL_EVENT_GAMEPAD_ADDED;
                input.event(change);
                log.write("controllers: 1P " + input.device_name(0) + ", 2P " + input.device_name(1));
            }
            while (SDL_PollEvent(&e)) handle(e);
            holdNav();
            const Uint64 t1 = SDL_GetTicks();
            log.doing(rewinding ? "going back in time" : "running the game");
            if (screen == Screen::Game) { runFrames(); captureFrame(); logRam(); }
            const Uint64 t2 = SDL_GetTicks();
            keepOnDisk();
            log.doing("drawing");
            if (headless) { if (!game) running = false; continue; }
            if (!screenshot.empty() && screen == Screen::Game && totalFrames < 900) { render(); continue; }
            if (!screenshot.empty()) {
                render();
                if (auto* s = SDL_RenderReadPixels(renderer, nullptr)) { SDL_SaveBMP(s, screenshot.string().c_str()); SDL_DestroySurface(s); }
                break;
            }
            render();
            notePause(t1 - t0, t2 - t1, SDL_GetTicks() - t2);
            if (screen != Screen::Game && !config.vsync) SDL_Delay(8);
        }
        stopWatching();
        if (game && !replaying) { saveReplay(true); training.keep(); saveTakes(); }
        if (captured) {
            std::ofstream(root / "screenshots" / "capture_last.txt") << captureDir.string() << "\n" << captured << " frames\n";
            std::printf("capture: %llu frames -> %s\n", (unsigned long long)captured, captureDir.string().c_str());
        }
        if (!headless) { readEdited(); saveConfig(); }
        log.doing("closing");
        log.write("closed well");
        log.close();
    }
};
} // namespace

int main(int argc, char** argv) try {
    const char* base = SDL_GetBasePath();
    if (!base) throw std::runtime_error("Cannot locate the application folder");
    const fs::path root = fs::path(reinterpret_cast<const char8_t*>(base));
    fs::path shot, replay;
    uint64_t pauseAt = 0;
    bool headless = false, quit = false;
    int autoFighter = -1, autoRival = -1, autoFights = 1, autoFrom = 0;
    unsigned stage = 0;
    uint64_t captureA = 0, captureB = 0, captureN = 1;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if ((a == "--version" || a == "--exit") && i + 1 < argc) ++i;   // from when there was a selector: accepted, and they do nothing
        else if (a == "--screenshot" && i + 1 < argc) shot = argv[++i];
        else if (a == "--replay" && i + 1 < argc) replay = fs::path(reinterpret_cast<const char8_t*>(argv[++i]));
        else if (a == "--replay-pause-at" && i + 1 < argc) pauseAt = std::strtoull(argv[++i], nullptr, 10);
        else if (a == "--headless") headless = true;
        else if (a == "--auto-fighter" && i + 1 < argc) autoFighter = int(std::strtoul(argv[++i], nullptr, 16) & 0xFF);
        else if (a == "--auto-rival" && i + 1 < argc) autoRival = int(std::strtoul(argv[++i], nullptr, 16) & 0xFF);
        else if (a == "--auto-fights" && i + 1 < argc) autoFights = std::max(1, std::atoi(argv[++i]));
        else if (a == "--stage" && i + 1 < argc) {
            stage = hypersfa::StageCheat::find(argv[++i]);
            if (!stage) throw std::runtime_error(std::string("--stage: there is no stage \"") + argv[i] + "\"; the codes are in README.md");
        }
        else if (a == "--auto-from" && i + 1 < argc) autoFrom = std::clamp(std::atoi(argv[++i]), 0, 10);
        else if (a == "--quit") quit = true;
        else if (a == "--capture-every" && i + 1 < argc) captureN = std::max<uint64_t>(1, std::strtoull(argv[++i], nullptr, 10));
        else if (a == "--capture" && i + 1 < argc) {
            const std::string r = argv[++i];
            if (r == "all") { captureA = 0; captureB = ~0ull - 1; continue; }
            const auto dash = r.find('-');
            captureA = std::strtoull(r.c_str(), nullptr, 10);
            captureB = dash == std::string::npos ? captureA : std::strtoull(r.c_str() + dash + 1, nullptr, 10);
        }
    }
    if (headless && replay.empty()) throw std::runtime_error("--headless needs --replay FILE (and usually --capture A-B)");
    if (headless) pauseAt = 0;   // without a window nobody can unfreeze it
    if (!headless) SDL_SetHint(SDL_HINT_RENDER_VSYNC, "1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) throw std::runtime_error(SDL_GetError());
    auto* window = SDL_CreateWindow(appTitle, 1280, 720, headless ? SDL_WINDOW_HIDDEN : SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE);   // App shows it once config.ini has been read
    if (!window) throw std::runtime_error(SDL_GetError());
    SDL_SetWindowMinimumSize(window, 640, 360);
    const char* driver = nullptr;
#ifdef _WIN32
    driver = "direct3d11";
#endif
    auto* renderer = SDL_CreateRenderer(window, driver);
    if (!renderer) renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer) throw std::runtime_error(SDL_GetError());
    if (!headless && hypersfa::SetupScreen::needed(root, dataFolder(root))) {
        SDL_SetWindowTitle(window, appTitle);
        if (!hypersfa::SetupScreen(window, renderer, root).run()) {
            SDL_DestroyRenderer(renderer);
            SDL_DestroyWindow(window);
            SDL_Quit();
            return 0;
        }
    }
    if (!headless) padhub::hub().start();
    {
        App app(window, renderer, root);
        app.screenshot = shot;
        app.replayFile = replay.empty() || replay.is_absolute() ? replay : fs::current_path() / replay;
        app.replayPauseArg = pauseAt;
        app.headless = headless;
        if (!headless) app.showWindow();
        app.botFighter = autoFighter;
        app.botFights = autoFights;
        app.botRival = autoRival;
        app.botFrom = autoFrom;
        app.stage.choice = stage;
        app.quitAfter = quit || headless;   // without a window there is no way to close it: --headless implies --quit
        app.captureStart = captureA;
        app.captureEnd = captureB;
        app.captureEvery = captureN;
        app.run();
    }
    padhub::hub().stop();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, appTitle, e.what(), nullptr);
    return 2;
}
