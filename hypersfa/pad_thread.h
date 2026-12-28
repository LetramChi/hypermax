// Controllers on their own thread.
//
// SDL looks for, opens and reads controllers inside SDL_PollEvent, that is, on the game's thread and holding a lock. When one is
// connected or removed, Windows walks through every device again (DirectInput, XInput, HID), and meanwhile the game does not
// advance. Here a dedicated thread does that work; the game's thread only reads a copy of the state and never calls SDL's
// controller functions, because it would end up waiting for that same lock.
#pragma once
#include <SDL3/SDL.h>
#include <atomic>
#include <array>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
// Declared by hand so windows.h (and its macros) stays out of the game's code.
extern "C" __declspec(dllimport) long __stdcall CoInitializeEx(void*, unsigned long);
extern "C" __declspec(dllimport) void __stdcall CoUninitialize(void);
#endif

namespace padhub {
struct Pad {
    SDL_JoystickID id = 0;
    SDL_Gamepad* real = nullptr;   // only the controller thread touches it
    std::string name;
    std::atomic<bool> connected{true};
    std::array<std::atomic<bool>, SDL_GAMEPAD_BUTTON_COUNT> buttons{};
    std::array<std::atomic<Sint16>, SDL_GAMEPAD_AXIS_COUNT> axes{};
};

class Hub {
    std::mutex guard;                          // protects `pads`; never held during a call to SDL
    std::vector<std::unique_ptr<Pad>> pads;    // not deleted until closing: the game may hold the pointer
    std::thread worker;
    std::atomic<bool> quit{false};
    std::atomic<Uint64> beat{0}, slowest{0};
    std::atomic<unsigned> changes{0};

    void loop() {
#ifdef _WIN32
        const bool com = CoInitializeEx(nullptr, 0) >= 0;
#endif
        while (!quit) {
            const Uint64 start = SDL_GetTicks();
            SDL_UpdateJoysticks();
            bool changed = false;
            int count = 0;
            SDL_JoystickID* ids = SDL_GetGamepads(&count);
            for (int i = 0; i < count; ++i) {
                bool known = false;
                { std::lock_guard lock(guard); for (auto& p : pads) known |= p->id == ids[i]; }
                if (known) continue;
                auto pad = std::make_unique<Pad>();
                pad->id = ids[i];
                pad->real = SDL_OpenGamepad(ids[i]);
                if (!pad->real) pad->connected = false;   // could not be opened: noted, so it is not retried on every loop
                else if (const char* n = SDL_GetGamepadName(pad->real)) pad->name = n;
                std::lock_guard lock(guard);
                pads.push_back(std::move(pad));
                changed = true;
            }
            SDL_free(ids);
            // Only this thread changes the list, so it can walk it without the lock.
            for (auto& p : pads) {
                if (!p->real) continue;
                if (!SDL_GamepadConnected(p->real)) {
                    p->connected = false;
                    SDL_CloseGamepad(p->real);
                    p->real = nullptr;
                    for (auto& b : p->buttons) b = false;
                    for (auto& a : p->axes) a = 0;
                    changed = true;
                    continue;
                }
                for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b) p->buttons[b] = SDL_GetGamepadButton(p->real, SDL_GamepadButton(b));
                for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; ++a) p->axes[a] = SDL_GetGamepadAxis(p->real, SDL_GamepadAxis(a));
            }
            const Uint64 end = SDL_GetTicks();
            if (end - start > slowest) slowest = end - start;
            beat = end;
            if (changed) ++changes;
            SDL_DelayNS(1000000);
        }
        for (auto& p : pads) if (p->real) { SDL_CloseGamepad(p->real); p->real = nullptr; }
#ifdef _WIN32
        if (com) CoUninitialize();
#endif
    }

public:
    void start() {
        SDL_SetHint(SDL_HINT_AUTO_UPDATE_JOYSTICKS, "0");   // SDL_PollEvent no longer touches them
        beat = SDL_GetTicks();
        worker = std::thread([this] { loop(); });
    }
    void stop() { quit = true; if (worker.joinable()) worker.join(); }
    ~Hub() { stop(); }
    unsigned generation() const { return changes; }
    Uint64 takeSlowestOver(Uint64 ms) { return slowest >= ms ? slowest.exchange(0) : 0; }
    // If the thread is busy scanning, the last reading is stale: everything is released, so nobody keeps walking on their own.
    bool stale() const { const Uint64 b = beat, now = SDL_GetTicks(); return now > b && now - b > 200; }
    SDL_JoystickID* list(int* count) {
        std::lock_guard lock(guard);
        auto* out = static_cast<SDL_JoystickID*>(SDL_calloc(pads.size() + 1, sizeof(SDL_JoystickID)));
        int n = 0;
        for (auto& p : pads) if (p->connected && out) out[n++] = p->id;
        if (count) *count = n;
        return out;
    }
    Pad* find(SDL_JoystickID id) {
        std::lock_guard lock(guard);
        for (auto& p : pads) if (p->id == id && p->connected) return p.get();
        return nullptr;
    }
};
inline Hub& hub() { static Hub h; return h; }

// The same SDL functions the game uses, but over the copy. The SDL_Gamepad* they hand out is really a Pad*.
inline Pad* of(SDL_Gamepad* p) { return reinterpret_cast<Pad*>(p); }
inline SDL_JoystickID* GetGamepads(int* count) { return hub().list(count); }
inline SDL_Gamepad* OpenGamepad(SDL_JoystickID id) { return reinterpret_cast<SDL_Gamepad*>(hub().find(id)); }
inline SDL_Gamepad* GetGamepadFromID(SDL_JoystickID id) { return OpenGamepad(id); }
inline void CloseGamepad(SDL_Gamepad*) {}
inline bool GamepadConnected(SDL_Gamepad* p) { return p && of(p)->connected; }
inline SDL_JoystickID GetGamepadID(SDL_Gamepad* p) { return p ? of(p)->id : 0; }
inline const char* GetGamepadName(SDL_Gamepad* p) { return p && !of(p)->name.empty() ? of(p)->name.c_str() : nullptr; }
inline bool GetGamepadButton(SDL_Gamepad* p, SDL_GamepadButton b) {
    return p && b >= 0 && b < SDL_GAMEPAD_BUTTON_COUNT && !hub().stale() && of(p)->buttons[b];
}
inline Sint16 GetGamepadAxis(SDL_Gamepad* p, SDL_GamepadAxis a) {
    return p && a >= 0 && a < SDL_GAMEPAD_AXIS_COUNT && !hub().stale() ? of(p)->axes[a].load() : Sint16(0);
}
} // namespace padhub
