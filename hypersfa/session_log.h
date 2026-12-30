// log.txt, next to the exe: what happened in each session, to be able to help when something goes wrong.
//
// What matters is written at once. The small steps (each key in the menu) are only remembered, and written if they are of
// use: a thread of its own watches that the program answers, and if it stops doing so, or closes on its own, the log says
// where it was and what had just been done. There is nothing personal in it.
#pragma once
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <SDL3/SDL.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>

namespace hypersfa {

class SessionLog {
    std::mutex guard;                       // of the file and of the small steps
    std::filesystem::path file;
    std::deque<std::string> steps;
    std::string where;
    std::thread watcher;
    std::atomic<bool> quit{false};
    std::atomic<Uint64> beat{0};
    std::atomic<const char*> phase{"starting"};
    static constexpr Uint64 patience = 4000;
    static constexpr size_t remembered = 40, largest = 512 * 1024;

    static std::string clock(const char* format) {
        const std::time_t now = std::time(nullptr);
        std::tm t{};
#ifdef _WIN32
        localtime_s(&t, &now);
#else
        localtime_r(&now, &t);
#endif
        char text[32]{};
        std::strftime(text, sizeof text, format, &t);
        return text;
    }
    void put(const std::string& line) {     // with the guard taken
        if (file.empty()) return;
        std::ofstream(file, std::ios::app) << clock("%H:%M:%S") << "  " << line << "\n";
    }
    void tell(const std::string& what) {
        put(what);
        put("    it was: " + std::string(phase.load()) + "; " + where);
        put("    the last steps, the newest one at the end:");
        for (const auto& s : steps) put("      " + s);
    }
    void watch() {
        bool frozen = false;
        Uint64 since = 0;
        while (!quit) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            const Uint64 last = beat, now = SDL_GetTicks();
            if (!frozen && last && now > last + patience) {
                frozen = true;
                since = last;
                std::lock_guard lock(guard);
                tell("NOT ANSWERING for " + std::to_string(patience / 1000) + " seconds");
            } else if (frozen && last != since) {
                frozen = false;
                std::lock_guard lock(guard);
                put("it answers again, after " + std::to_string((last - since) / 1000) + " seconds");
            }
        }
    }
#ifdef _WIN32
    static inline SessionLog* self = nullptr;
    static LONG WINAPI crashed(EXCEPTION_POINTERS* e) {
        if (self && self->guard.try_lock()) {
            char text[96];
            std::snprintf(text, sizeof text, "CLOSED BY AN ERROR %08lX at exe+%llX", (unsigned long)e->ExceptionRecord->ExceptionCode,
                          (unsigned long long)((const char*)e->ExceptionRecord->ExceptionAddress - (const char*)GetModuleHandleW(nullptr)));
            self->tell(text);
            self->guard.unlock();
        }
        return EXCEPTION_CONTINUE_SEARCH;
    }
#endif

public:
    ~SessionLog() { close(); }
    void open(const std::filesystem::path& path, const std::string& title) {
        std::error_code e;
        if (std::filesystem::file_size(path, e) > largest && !e) {   // the old ones, in log_old.txt
            auto old = path;
            old.replace_filename("log_old.txt");
            std::filesystem::remove(old, e);
            std::filesystem::rename(path, old, e);
        }
        std::lock_guard lock(guard);
        file = path;
        std::ofstream(file, std::ios::app) << "\n==== " << clock("%Y-%m-%d %H:%M:%S") << "  " << title << "\n";
#ifdef _WIN32
        self = this;
        SetUnhandledExceptionFilter(crashed);
#endif
        beat = SDL_GetTicks();
        watcher = std::thread([this] { watch(); });
    }
    void close() {
        if (!watcher.joinable()) return;
        quit = true;
        watcher.join();
#ifdef _WIN32
        SetUnhandledExceptionFilter(nullptr);
        self = nullptr;
#endif
    }
    void write(const std::string& line) {
        std::lock_guard lock(guard);
        put(line);
        step(line, false);
    }
    void step(const std::string& what, bool lock = true) {
        std::unique_lock held(guard, std::defer_lock);
        if (lock) held.lock();
        steps.push_back(clock("%H:%M:%S") + "  " + what);
        if (steps.size() > remembered) steps.pop_front();
    }
    void doing(const char* what) { phase = what; }
    void alive(const std::string& state) {   // once per turn of the program
        beat = SDL_GetTicks();
        std::lock_guard lock(guard);
        where = state;
    }
};

} // namespace hypersfa
