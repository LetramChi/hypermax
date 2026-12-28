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
#include "config_file.h"
#include "controls_file.h"
#include "stages.h"
#include "training.h"
#include "menu_font.h"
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
#define APP_VERSION "0.1.0"   // also in the window's title and the menu; CHANGELOG.md says what each one brings
#ifdef HYPERSFA_DEV   // build_hypersfa.py --dev
constexpr const char* appTitle = "Hyper Street Fighter Alpha MAX v" APP_VERSION " - DEV";
#else
constexpr const char* appTitle = "Hyper Street Fighter Alpha MAX v" APP_VERSION;
#endif
constexpr uint64_t actionMask = 0x3FF0;   // 6 buttons + Start (catalog bits 4..13)
constexpr uint64_t startBit = 0x400, attackMask = 0x3F0;

// ---------------------------------------------------------------- data
constexpr const char* versionId = "hyper-max";   // folder in data/ and name stored in the replays
constexpr const char* dataFiles[] = {"program.bin", "program_extra.bin", "graphics.bin", "tables/carte.txt"};

std::string missingFile(const fs::path& data) {
    for (const auto* f : dataFiles) {
        std::error_code e;
        if (!fs::is_regular_file(data / f, e)) return f;
    }
    return {};
}

// ---------------------------------------------------------------- texto
// SDL's 8x8 debug font, scaled; enough for the menus.
struct Text {
    SDL_Renderer* r;
    float scale = 3;
    void draw(float x, float y, const std::string& s, SDL_Color c = {230, 230, 230, 255}) const {
        SDL_SetRenderScale(r, scale, scale);
        SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
        SDL_RenderDebugText(r, x / scale, y / scale, s.c_str());
        SDL_SetRenderScale(r, 1, 1);
    }
    float width(const std::string& s) const { return s.size() * 8 * scale; }
    void center(float cx, float y, const std::string& s, SDL_Color c = {230, 230, 230, 255}) const {
        draw(cx - width(s) / 2, y, s, c);
    }
};

enum class Nav { None, Up, Down, Left, Right, Accept, Back, Menu };   // Menu: the one that opens the menu; there, it closes it

Nav navFromEvent(const SDL_Event& e) {
    if (e.type == SDL_EVENT_KEY_DOWN) {
        switch (e.key.scancode) {
        case SDL_SCANCODE_UP: return Nav::Up;
        case SDL_SCANCODE_DOWN: return Nav::Down;
        case SDL_SCANCODE_LEFT: return Nav::Left;
        case SDL_SCANCODE_RIGHT: return Nav::Right;
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_Z: return Nav::Accept;
        case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_X: return Nav::Back;
        case SDL_SCANCODE_ESCAPE: return Nav::Menu;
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
    hypersfa::Editable settings, controls;   // config.ini and controls.ini
    rhk::ui::InputMapper input{alpha::controlActions()};
    SDL_AudioStream* audio = nullptr;
    SDL_Texture* texture = nullptr;
    int textureWidth = 0, textureHeight = 0;

    enum class Screen { Stopped, Game, Pause, Controls, Training } screen = Screen::Stopped;
    std::string stopped;   // why there is no game on screen (Screen::Stopped)
    int pauseIndex = 0, controlsIndex = 0;
    // Training menu (START in Training). The options last while the program stays open.
    hypersfa::Training training;
    hypersfa::TrainingOptions practice;
    hypersfa::TrainingOptions::Action practiceAction = hypersfa::TrainingOptions::None;
    enum class Page { Pause, Training, Dummy, Extra } page = Page::Pause;
    int pageIndex[4]{}, extraPage = 0;
    enum class PausePage { Main, Game, Display, Cheats, Reset, Exit } pausePage = PausePage::Main;   // pages of the exe's menu
    unsigned rulesBefore = 0;
    hypersfa::MenuFont font;
    bool attackData = false;             // ATTACK DATA
    int keyInput = 0;                    // KEY INPUT: 0 off, 1 type A (held right now), 2 type B (history)
    std::array<uint64_t, 2> keysNow{};
    std::deque<std::pair<uint64_t, int>> keysLog;   // player 1: combination and how many frames it lasted
    int pausedBy = 1;
    bool titleExit = false;              // EXIT, on the title: it is asked too
    bool padMenuReady = true;            // SELECT + START opens the menu once, until both are let go
    bool wasTraining = false, trainingHint = false;
    unsigned remapPlayer = 0;
    bool remapKeyboard = true;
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
    struct ReplayFrame { uint64_t p1, p2; uint8_t flags; };   // flags: 1 = 16:9
    struct Replay {
        std::string version;
        uint8_t arcade = 1;
        std::array<int32_t, 4> themes{};
        std::vector<uint16_t> eeprom;   // always empty; the format keeps it from when there were other versions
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
        if (words > 4096) { error = "BAD REPLAY HEADER"; return false; }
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
        if (!last) say(ok ? "SAVED replays/" + name + " (" + std::to_string(recording.frames.size()) + " FRAMES)" : "REPLAY SAVE FAILED", 5000);
    }
public:
    // --replay FILE
    void startReplay(const fs::path& file, uint64_t pauseAt) {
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

    void say(std::string text, uint64_t ms = 3000) { if (headless) std::fprintf(stderr, "%s\n", text.c_str()); notice = std::move(text); noticeUntil = SDL_GetTicks() + ms; }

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
        if (texture) SDL_SetTextureScaleMode(texture, config.linear ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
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

    // ------------------------------------------------------------ game
    void stop(const std::string& why) {   // no game: explains why; ENTER retries
        if (headless) std::fprintf(stderr, "%s\n", why.c_str());
        stopped = why;
        screen = Screen::Stopped;
    }
    void launch() {
        const auto data = root / "data" / versionId;
        if (auto m = missingFile(data); !m.empty()) { stop(std::string("MISSING data/") + versionId + "/" + m); return; }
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
            recording.version = versionId;
            recording.arcade = alpha::hypersfaArcade ? 1 : 0;
            for (size_t i = 0; i < 4; ++i) recording.themes[i] = int32_t(alpha::hypersfaThemes[i]);
            gameFrame = 0;
            history.clear();
            rewind.clear();
            rewinding = false;
            frozen = false;
            training = {};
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
        if (game && !replaying) saveReplay(true);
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
    struct Session {   // what the port knows of the game outside it
        rhk::net::Pads lastPads;
        int swapHold;
        unsigned rulesBefore;
        hypersfa::Training training;
        std::array<uint64_t, 2> keysNow;
        std::deque<std::pair<uint64_t, int>> keysLog;
        bool leftovers, leftoversShown, wasStory;
        uint64_t leftoverList;
    };
    hypersfa::Rewind<Session> rewind;
    enum class Again { No, Blind, Drawn } again = Again::No;   // frames played before: neither recorded nor heard
    bool rewinding = false;
    uint64_t rewoundFrom = 0;
    int rewindShown = 0, rewindSpeed = 1;
    Session session() const { return {lastPads, swapHold, rulesBefore, training, keysNow, keysLog, leftovers, leftoversShown, wasStory, leftoverList}; }
    void session(Session&& s) {
        lastPads = s.lastPads; swapHold = s.swapHold; rulesBefore = s.rulesBefore; training = std::move(s.training);
        keysNow = s.keysNow; keysLog = std::move(s.keysLog);
        leftovers = s.leftovers; leftoversShown = s.leftoversShown; wasStory = s.wasStory; leftoverList = s.leftoverList;
    }
    const std::vector<ReplayFrame>& played() const { return replaying ? playback.frames : recording.frames; }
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
        blockActions = true;
        restartClock();
    }

    void step(rhk::net::Pads pads) {
        if (feeding) {
            pads.p1 = feeding->p1; pads.p2 = feeding->p2; blockActions = false;
            if (again == Again::No && !(pads.p1 & hypersfa::StageCheat::mask)) pads.p1 |= stage.bits();   // --stage, over a replay that doesn't choose one
        }
        else if (blockActions) {
            if (!((pads.p1 | pads.p2) & actionMask)) blockActions = false;
            else { pads.p1 &= ~actionMask; pads.p2 &= ~actionMask; }
        }
        if (!feeding) {
            practice.put(pads.p2, practiceAction);
            pads.p1 = (pads.p1 & hypersfa::TrainingOptions::keep) | config.rules.bits() | stage.bits();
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
        // EXIT on the title (cursor 6): the game does not get to know, it is asked first
        if (m.Read16(0xFF8000) == 4 && (pressed & 0x7F0) && m.Read8(assets->modeCursor()) == 6) { if (feeding) running = false; else titleExit = true; return; }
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
        if (const auto* asked = hypersfa::StageCheat::asked(m, pads.p1); asked && hypersfa::StageSwap::run(*game, assets, *asked, pads.p1 & ~(hypersfa::StageCheat::mask | actionMask))) swapHold = 2;
        m.drawing = !swapHold && again != Again::Blind;
        hypersfa::StageCheat::apply(m, pads.p1);
        const auto fed = training.before(m, pads);
        noteKeys(fed);
        auto out = swapHold ? game->step(fed) : again == Again::Blind ? alpha::hypersfaBlindStep(*game, fed) : scene.step(*game, fed);
        if (swapHold) --swapHold;
        training.after(m);
        sceneFresh = true;
        hideLeftovers();
        // OPTION: the original PS2 menu is not integrated; the native task returns to the title.
        if (game->takeOriginalOptionRequest()) say("ORIGINAL OPTION MENU NOT AVAILABLE YET");
        if (again != Again::No) return;
        queueAudio(out.audio);
        keepPoint();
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
            } else if (replaying) {
                if (replayPos >= playback.frames.size()) {
                    if (quitAfter) { running = false; return false; }
                    replaying = false;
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
        if (rewindAsked()) { goBack(); if (rewinding) return; }
        else if (rewinding) letGo();
        if (frozen) {   // F9: still; F8 asks for one frame
            if (!game || !stepOnce) return;
            stepOnce = false;
            if (!stepOne()) return;
        } else if (headless) {
            if (!stepOne()) return;
        } else {
            const bool fast = replaying && SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_TAB];
            if (fast) {   // TAB in a replay: 8 frames per loop, without waiting for the clock
                for (int k = 0; k < 8 && game && !frozen; ++k) { if (!stepOne()) return; if (replayPauseAt && gameFrame == replayPauseAt) { toggleFreeze(); break; } }
                restartClock();
            }
            while (!fast && game && screen == Screen::Game && !openTraining && !titleExit && alpha::gameTimeNs(frames + 1) <= elapsed && steps < 4) {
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
            if (titleExit) { pause(); titleExit = true; pausePage = PausePage::Exit; }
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
        SDL_RenderTexture(renderer, texture, nullptr, &dst);
    }

    struct Row { std::string label, value; std::function<void(int)> act; bool enabled = true; };

    std::vector<Row> pauseRows() {
        using G = hypersfa::GameOptions;
        const auto open = [this](PausePage p) { return [this, p](int d) { if (!d) { pausePage = p; pauseIndex = 0; } }; };
        const Row back{"BACK", "", [this](int d) { if (!d) leavePausePage(); }};
        auto& g = config.rules;
        const auto pick = [this](unsigned& v, unsigned n) { return [this, &v, n](int d) { v = (v + (d < 0 ? n - 1 : 1)) % n; saveConfig(); }; };
        switch (pausePage) {
        case PausePage::Game:
            return {
                {"DIFFICULTY", std::to_string(g.difficulty + 1) + " / 8", pick(g.difficulty, 8)},
                {"DAMAGE LEVEL", std::to_string(g.damage + 1) + " / 4", pick(g.damage, 4)},
                {"TIMER SPEED", G::timerNames[g.timer], pick(g.timer, 5)},
                {"SPEED SELECT", G::speedNames[g.speed], pick(g.speed, 5)},
                {"MAX ROUND", G::roundNames[g.rounds], pick(g.rounds, 3)},
                {"VS MODE 1P", g.com1 ? "COM" : "HUMAN", pick(g.com1, 2)},
                {"VS MODE 2P", g.com2 ? "COM" : "HUMAN", pick(g.com2, 2)},
                {"ARCADE MODE", std::string(config.arcade ? "ON" : "OFF") + " - APPLIES ON RESET", [this](int) { config.arcade = !config.arcade; saveConfig(); }},
                {"DEFAULT", "", [this](int d) { if (!d) { config.rules = {}; saveConfig(); } }},
                back};
        case PausePage::Display:
            return {
                {"DISPLAY", !config.wide ? "4:3 ORIGINAL" : config.arcadeWide ? "16:9 WIDE, ALL MODES" : "16:9 WIDE, ARCADE IN 4:3", [this](int d) {
                    const int now = ((!config.wide ? 0 : config.arcadeWide ? 2 : 1) + (d < 0 ? 2 : 1)) % 3;
                    config.wide = now > 0;
                    if (now) config.arcadeWide = now == 2;
                    saveConfig(); }},
                {"FILTER", config.linear ? "LINEAR" : "NEAREST", [this](int) { config.linear = !config.linear; applyVideo(); saveConfig(); }},
                {"FULLSCREEN", config.fullscreen ? "ON" : "OFF", [this](int) { config.fullscreen = !config.fullscreen; applyVideo(); saveConfig(); }},
                {"VSYNC", config.vsync ? "ON" : "OFF", [this](int) { config.vsync = !config.vsync; applyVideo(); saveConfig(); }},
                back};
        case PausePage::Cheats: {
            const bool fighting = game && hypersfa::StageCheat::fighting(game->machine());
            const bool playable = game && hypersfa::StageCheat::playable(game->machine(), stage.choice), now = game && hypersfa::StageCheat::showing(game->machine());
            return {
                {"REWIND", config.rewind ? "ON - HOLD " + rewindName() : "OFF", [this](int) { config.rewind = !config.rewind; rewind.clear(); saveConfig(); }},
                {"STAGE", stage.label(), [this](int d) { constexpr unsigned n = hypersfa::StageCheat::count + 1; stage.choice = (stage.choice + (d < 0 ? n - 1 : 1)) % n; }},
                {"CHANGE STAGE NOW", !stage.choice ? "CHOOSE A STAGE" : !playable ? "VS/TRAINING ONLY" : now ? "THE FIGHT GOES ON" : "READY FOR THE NEXT FIGHT", [this, now](int d) { if (!d) { stage.swapNow = now; resume(); } }, playable},
                {"LOAD STAGE NOW", fighting ? "RESTARTS THE MATCH" : "ONLY IN A FIGHT", [this](int d) { if (!d) { stage.loadNow = true; resume(); } }, fighting},
                back};
        }
        case PausePage::Reset:
            return {{"NO", "", [this](int d) { if (!d) leavePausePage(); }}, {"YES", "", [this](int d) { if (!d) { closeGame(); launch(); } }}};
        case PausePage::Exit:
            return {{"NO", "", [this](int d) { if (!d) leavePausePage(); }}, {"YES", "", [this](int d) { if (!d) running = false; }}};
        default:
            return {
                {"RESUME", "", [this](int d) { if (!d) resume(); }},
                {"GAME OPTION", "", open(PausePage::Game)},
                {"DISPLAY ADJUST", "", open(PausePage::Display)},
                {"CHEATS", "", open(PausePage::Cheats)},
                {"VOLUME", std::to_string(config.volume) + "%", [this](int d) {
                    config.volume = d ? std::clamp(config.volume + d * 10, 0, 100) : (config.volume >= 100 ? 0 : config.volume + 10);
                    applyVolume(); saveConfig(); }},
                {"CONTROLS", "", [this](int d) { if (!d) { screen = Screen::Controls; controlsIndex = 0; } }},
                {"RESET GAME", "", open(PausePage::Reset)},
                {"EXIT GAME", "", open(PausePage::Exit)}};
        }
    }
    void leavePausePage() {   // back to the main menu, with the page it came from highlighted
        if (titleExit) { resume(); return; }
        static constexpr int rows[]{0, 1, 2, 3, 6, 7};
        pauseIndex = rows[int(pausePage)];
        pausePage = PausePage::Main;
    }
    // Training pause menu: the one from the PS2 version, rebuilt by the port (there it was console code).
    // Measured on the original, over a 4:3 picture 32 letters wide.
    struct TrainingPage { std::string title; float titleX, titleY, labelX; std::vector<Row> rows; };
    TrainingPage trainingPage() {
        using T = hypersfa::TrainingOptions;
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
                exit}};
        case Page::Dummy:
            return {"DUMMY SETTINGS", .305f, .333f, .133f, {
                {"ACTION", T::dummyNames[practice.dummy], [this, turn](int d) { turn(practice.dummy, d, 7); }},
                {"GUARD", T::guardNames[practice.guard], [this, turn](int d) { turn(practice.guard, d, 4); }},
                flag("DEFENSIVE ROLL", practice.roll, "ON", "OFF"),
                flag("THROW ESCAPE", practice.escape, "ON", "OFF"),
                flag("BREAK FALL", practice.fall, "ON", "OFF"),
                exit}};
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
    void drawTrainingInfo(int w, int h) {
        if (screen != Screen::Game || !game || !hypersfa::Training::fighting(game->machine())) return;
        const auto s = stageOf(w, h);
        const float high = s.h * .024f, step = s.w * .0175f, line = s.h * .034f;
        const SDL_Color white{255, 255, 255, 255}, yellow{255, 255, 0, 255};
        if (attackData) {
            const std::pair<const char*, int> rows[]{{"DAMAGE", training.damage}, {"HITS", training.combo}, {"MAX", training.best}};
            float y = s.y + s.h * .19f;
            for (const auto& [label, value] : rows) {
                const auto number = std::to_string(value);
                font.draw(s.x + s.w * .76f, y, label, high, step, white);
                font.draw(s.x + s.w * .97f - step * number.size(), y, number, high, step, yellow);
                y += line;
            }
        }
        if (keyInput == 1) {
            font.draw(s.x + s.w * .05f, s.y + s.h * .83f, keysText(keysNow[0]), high, step, white);
            font.draw(s.x + s.w * .55f, s.y + s.h * .83f, keysText(keysNow[1]), high, step, white);
        } else if (keyInput == 2) {
            float y = s.y + s.h * .19f;
            for (size_t i = 0; i < keysLog.size(); ++i, y += line) {
                auto count = std::to_string(keysLog[i].second);
                font.draw(s.x + s.w * .03f, y, std::string(3 - count.size(), ' ') + count + "  " + keysText(keysLog[i].first), high, step, i ? white : yellow);
            }
        }
        if (practice.dummy == hypersfa::TrainingOptions::Record) {
            char text[24];
            std::snprintf(text, sizeof text, "RECORD %02d/60", int(training.recorded() / 60));
            font.draw(s.x + s.w * .5f - step * 6, s.y + s.h * .19f, text, high, step, {255, 90, 80, 255});
        }
    }
    std::vector<Row> controlRows() {
        std::vector<Row> rows;
        rows.push_back({"PLAYER", std::to_string(remapPlayer + 1), [this](int) { remapPlayer ^= 1; }});
        rows.push_back({"DEVICE", remapKeyboard ? "KEYBOARD" : "GAMEPAD", [this](int) { remapKeyboard = !remapKeyboard; }});
        if (!remapKeyboard)
            rows.push_back({"CONTROLLER", input.device_name(remapPlayer), [this](int) {
                auto list = input.devices();
                if (list.empty()) return;
                auto* current = input.device(remapPlayer);
                auto id = current ? padhub::GetGamepadID(current) : 0;
                size_t next = 0;
                for (size_t i = 0; i < list.size(); ++i) if (list[i].id == id) next = (i + 1) % list.size();
                input.select_device(remapPlayer, list[next].id);
            }});
        for (unsigned i = 0; i < input.count(); ++i) {
            auto value = remapKeyboard ? keyName(input.key(remapPlayer, i)) : buttonName(input.binding(remapPlayer, i));
            rows.push_back({input.action(i).name, value, [this, i](int d) {
                if (!d) input.capture(remapKeyboard ? rhk::ui::Capture::Keyboard : rhk::ui::Capture::Gamepad, remapPlayer, i);
            }});
        }
        rows.push_back({"REWIND (BOTH PLAYERS)", askingRewind ? "PRESS IT NOW" : remapKeyboard ? keyName(rewindKeys.key) : buttonName(rewindKeys.button), [this](int d) { if (!d) askingRewind = true; }});
        rows.push_back({"RESET ALL TO DEFAULTS", "", [this](int d) { if (!d) { input.reset(); rewindKeys = {}; saveInput(); say("CONTROLS RESET"); } }});
        rows.push_back({"BACK", "", [this](int d) { if (!d) screen = Screen::Pause; }});
        return rows;
    }
    // The rewind has a key and a button of its own, the same for both players: the engine's list of actions stays as it is.
    hypersfa::RewindKeys rewindKeys;
    bool askingRewind = false;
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
            if (e.key.scancode == SDL_SCANCODE_ESCAPE || !remapKeyboard) { askingRewind = false; return; }
            key = e.key.scancode;
            if ((key >= SDL_SCANCODE_F1 && key <= SDL_SCANCODE_F12 && key != SDL_SCANCODE_F1 && key != SDL_SCANCODE_F3 && key != SDL_SCANCODE_F4) || key == SDL_SCANCODE_TAB) { say(keyName(key) + " HAS ANOTHER USE"); return; }
        } else if (!remapKeyboard && e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) button = {rhk::ui::PadKind::Button, e.gbutton.button};
        else if (!remapKeyboard && e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && e.gaxis.axis >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER && e.gaxis.value > input.deadzone()) button = {rhk::ui::PadKind::AxisPositive, e.gaxis.axis};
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

    void drawMenu(int w, int h, const std::string& title, const std::vector<Row>& rows, int index, const std::string& hint) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 190);
        SDL_FRect all{0, 0, float(w), float(h)};
        SDL_RenderFillRect(renderer, &all);
        Text t{renderer, std::max(1.5f, h / 360.f)};
        const float line = 8 * t.scale * 1.6f;
        float y = std::max(line, (h - line * (rows.size() + 3)) / 2);
        t.center(w / 2.f, y, title, {255, 200, 60, 255});
        y += line * 1.8f;
        for (size_t i = 0; i < rows.size(); ++i) {
            const bool sel = int(i) == index;
            SDL_Color c = !rows[i].enabled ? SDL_Color{110, 110, 110, 255} : sel ? SDL_Color{255, 255, 255, 255} : SDL_Color{170, 170, 170, 255};
            std::string text = (sel ? "> " : "  ") + rows[i].label;
            if (!rows[i].value.empty()) {
                const size_t pad = 26;
                if (text.size() < pad) text.append(pad - text.size(), ' ');
                text += rows[i].value;
            }
            t.draw(w / 2.f - t.width(std::string(44, ' ')) / 2, y, text, c);
            y += line;
        }
        Text small{renderer, std::max(1.f, h / 540.f)};
        small.center(w / 2.f, h - 8 * small.scale * 3, hint, {140, 140, 140, 255});
#ifdef HYPERSFA_DEV
        const std::string version = "v" APP_VERSION " DEV";
#else
        const std::string version = "v" APP_VERSION;
#endif
        small.draw(w - small.width(version) - 8 * small.scale, h - 8 * small.scale * 1.5f, version, {110, 110, 110, 255});
    }

    void drawStopped(int w, int h) {
        Text big{renderer, std::max(1.5f, h / 300.f)}, small{renderer, std::max(1.f, h / 540.f)};
        big.center(w / 2.f, h * 0.36f, "HYPER STREET FIGHTER ALPHA MAX", {255, 200, 60, 255});
        small.center(w / 2.f, h * 0.5f, stopped, {220, 110, 90, 255});
        small.center(w / 2.f, h - 8 * small.scale * 4.5f, "ENTER / A: TRY AGAIN    ESC: QUIT", {140, 140, 140, 255});
    }

    // Freezes: if one loop of the program takes more than 1/4 of a second, pauses.log says where the time went.
    unsigned padsSeen = 0;
    void notePause(Uint64 events, Uint64 emulation, Uint64 drawing) {
        const Uint64 pads = padhub::hub().takeSlowestOver(250);
        if (events + emulation + drawing < 250 && !pads) return;
        std::ofstream out(root / "pauses.log", std::ios::app);
        const std::time_t now = std::time(nullptr);
        char when[32]{};
        std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", std::localtime(&now));
        out << when << "  frame " << totalFrames << "  events " << events << " ms, game " << emulation << " ms, drawing " << drawing
            << " ms";
        if (pads) out << "  | controller scan " << pads << " ms (on its own thread, does not stop the game)";
        out << "\n";
    }
    void render() {
        int w, h;
        SDL_GetRenderOutputSize(renderer, &w, &h);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        if (screen == Screen::Stopped) drawStopped(w, h);
        else { drawPicture(w, h); drawTrainingInfo(w, h); }
        if (screen == Screen::Training) drawTraining(w, h);
        if (screen == Screen::Pause) {
            static constexpr const char* titles[]{"PAUSE", "GAME OPTION", "DISPLAY ADJUST", "CHEATS", "RESET THE GAME?", "EXIT THE GAME?"};
            const bool ask = pausePage == PausePage::Reset || pausePage == PausePage::Exit;
            drawMenu(w, h, titles[int(pausePage)], pauseRows(), pauseIndex, ask ? "ENTER / A: CHOOSE   ESC / START: CLOSE THE MENU" :
                     pausePage == PausePage::Main ? "LEFT/RIGHT/ENTER: CHANGE   ESC / START: CLOSE THE MENU" : "LEFT/RIGHT/ENTER: CHANGE   BACKSPACE / B: BACK   ESC / START: CLOSE THE MENU");
        }
        if (screen == Screen::Controls) {
            auto hint = askingRewind ? std::string("PRESS THE ") + (remapKeyboard ? "KEY" : "BUTTON") + " FOR REWIND  (ESC CANCELS)" : input.capturing() ? input.notice() + "  (ESC CANCELS)" : "ENTER: REMAP   LEFT/RIGHT: CHANGE   BACKSPACE / B: BACK   ESC / START: CLOSE THE MENU";
            drawMenu(w, h, "CONTROLS", controlRows(), controlsIndex, hint);
        }
        if (showState && game) {
            auto& m = game->machine();
            char line[96];
            std::snprintf(line, sizeof line, "8000=%04X 8004=%04X 8008=%04X 800C=%04X 4201=%02X",
                          m.Read16(0xFF8000), m.Read16(0xFF8004), m.Read16(0xFF8008), m.Read16(0xFF800C),
                          m.Read8(0xFF4201));
            Text t{renderer, std::max(1.f, h / 540.f)};
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 200);
            SDL_FRect box{0, h - 8 * t.scale * 2.2f, float(w), 8 * t.scale * 2.2f};
            SDL_RenderFillRect(renderer, &box);
            t.draw(8 * t.scale, h - 8 * t.scale * 1.6f, line, {120, 255, 160, 255});
        }
        if (rewinding && game) {
            char line[64];
            std::snprintf(line, sizeof line, "<< REWIND  -%.1f S%s", double(rewoundFrom - gameFrame) / 60, gameFrame <= rewind.oldest() ? "  NO MORE" : rewindSpeed == 4 ? "  X4" : rewindSpeed == 2 ? "  X2" : "");
            Text t{renderer, std::max(1.5f, h / 360.f)};
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 170);
            SDL_FRect box{w / 2.f - 14 * 8 * t.scale, h * .955f - 8 * t.scale, 28 * 8 * t.scale, 24 * t.scale};
            SDL_RenderFillRect(renderer, &box);
            t.center(w / 2.f, h * .955f, line, {255, 230, 120, 255});
        }
        if (!notice.empty() && SDL_GetTicks() < noticeUntil) {
            Text t{renderer, std::max(1.f, h / 540.f)};
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 170);
            SDL_FRect box{0, 0, float(w), 8 * t.scale * 2.2f};
            SDL_RenderFillRect(renderer, &box);
            t.draw(8 * t.scale, 8 * t.scale * 0.6f, notice, {255, 230, 120, 255});
        }
        SDL_RenderPresent(renderer);
    }

    // ------------------------------------------------------------ eventos
    void pause() { titleExit = false; screen = Screen::Pause; pauseIndex = 0; pausePage = PausePage::Main; if (audio) SDL_PauseAudioStreamDevice(audio); }
    void resume() {
        screen = Screen::Game; restartClock(); blockActions = true;
        titleExit = false;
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
        if (e.type == SDL_EVENT_QUIT) { running = false; return; }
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
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
            const bool altEnter = e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT);
            if (e.key.scancode == SDL_SCANCODE_F11 || altEnter) { config.fullscreen = !config.fullscreen; applyVideo(); saveConfig(); return; }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F10) { showState = !showState; return; }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F12) { saveScreenshot(); return; }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F7) { saveHistory(); return; }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F9) { toggleFreeze(); return; }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F8) { if (!frozen) toggleFreeze(); else stepOnce = true; return; }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F6) { dumpObjects(); return; }
            if (screen == Screen::Game && e.key.scancode == SDL_SCANCODE_F5) { if (replaying) say("PLAYING A REPLAY: NOTHING NEW TO SAVE"); else saveReplay(false); return; }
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
            const bool escape = e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE;
            bool padMenu = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE;
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && (e.gbutton.button == SDL_GAMEPAD_BUTTON_START || e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK)) {
                if (auto* pad = padhub::GetGamepadFromID(e.gbutton.which))
                    padMenu = padhub::GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START) && padhub::GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK);
            }
            if (padMenu && e.gbutton.button != SDL_GAMEPAD_BUTTON_GUIDE) { padMenu = padMenuReady; padMenuReady = false; }
            if (escape || padMenu) pause();
            return;
        }
        const Nav n = navFromEvent(e);
        if (n == Nav::None || (n == Nav::Accept && e.type == SDL_EVENT_KEY_DOWN && e.key.repeat)) return;
        if (screen == Screen::Stopped) {
            if (n == Nav::Accept || (n == Nav::Menu && e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)) launch();
            else if (n == Nav::Back || n == Nav::Menu) running = false;
        } else if (n == Nav::Menu) {
            resume();                                                    // from any page
        } else if (screen == Screen::Pause) {
            if (n == Nav::Back) { if (pausePage == PausePage::Main) resume(); else leavePausePage(); }
            else moveMenu(n, pauseRows(), pauseIndex);
        } else if (screen == Screen::Training) {
            if (n == Nav::Back && page == Page::Pause) resume();
            else if (n == Nav::Back) page = Page::Pause;
            else moveMenu(n, trainingPage().rows, pageIndex[int(page)]);
        } else if (screen == Screen::Controls) {
            if (n == Nav::Back) screen = Screen::Pause;
            else { auto rows = controlRows(); moveMenu(n, rows, controlsIndex); controlsIndex = std::min<int>(controlsIndex, int(controlRows().size()) - 1); }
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
    }
    void readControls() {
        if (const auto problem = hypersfa::ControlsFile::parse(controls.read(), input, rewindKeys); !problem.empty()) say("controls.ini: " + problem, 8000);
    }
    // Somebody edited them with the game open: it notices on coming back to its window, and before closing.
    void readEdited() {
        if (headless || input.capturing() || askingRewind) return;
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
        SDL_DestroyTexture(texture);
        SDL_DestroyAudioStream(audio);
    }
    fs::path screenshot; // --screenshot: saves one frame and exits (diagnostics)
    fs::path replayFile;  // --replay FILE
    uint64_t replayPauseArg = 0;  // --replay-pause-at N
    void run() {
        if (!replayFile.empty()) startReplay(replayFile, replayPauseArg);
        else if (botFighter >= 0) startAlone();
        else launch();
        while (running) {
            SDL_Event e;
            const Uint64 t0 = SDL_GetTicks();
            if (const unsigned g = padhub::hub().generation(); g != padsSeen) {   // the controller thread opened or closed one
                padsSeen = g;
                SDL_Event change{};
                change.type = SDL_EVENT_GAMEPAD_ADDED;
                input.event(change);
            }
            while (SDL_PollEvent(&e)) handle(e);
            const Uint64 t1 = SDL_GetTicks();
            if (screen == Screen::Game) { runFrames(); captureFrame(); logRam(); }
            const Uint64 t2 = SDL_GetTicks();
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
        if (game && !replaying) saveReplay(true);
        if (captured) {
            std::ofstream(root / "screenshots" / "capture_last.txt") << captureDir.string() << "\n" << captured << " frames\n";
            std::printf("capture: %llu frames -> %s\n", (unsigned long long)captured, captureDir.string().c_str());
        }
        if (!headless) { readEdited(); saveConfig(); }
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
