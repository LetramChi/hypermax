// Rewind: hold F4 (or the button chosen in CONTROLS) and the game goes back, up to a minute; let go to play on from there.
//
// Every ten frames a point is kept: the whole state of the game, plus what the port keeps outside it (Session). To show a
// frame, the nearest point before it is loaded and the inputs that came after are played again: the frames in between are not
// drawn. The game repeats itself exactly, so what is seen is what happened.
// A state is about 1.7 MB, but little of it changes in ten frames: it is cut in 4 KB pages, and equal ones are shared.
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <deque>
#include <memory>
#include <vector>
#include "closing_message.h"
#include "native_game.h"

namespace alpha {   // widescreen_patch.py
std::vector<uint8_t> hypersfaSceneSave();
void hypersfaSceneLoad(const std::vector<uint8_t>&);
std::array<int, 3> hypersfaSceneNote();
void hypersfaSceneNote(const std::array<int, 3>&);
rhk::net::Output hypersfaBlindStep(NativeGame&, rhk::net::Pads);
}

namespace hypersfa {

template <class Session> class Rewind {
public:
    static constexpr uint64_t every = 10;
    static constexpr size_t limit = 60 * 60 / every;                    // one minute

    void clear() { points.clear(); notes.clear(); }
    // What only the drawing knows, of every frame: a frame that was not drawn again would lack it
    struct Note { uint64_t frame; ClosingMessage::State closing; std::array<int, 3> scene; };
    void note(uint64_t frame, const ClosingMessage& closing) {
        while (!notes.empty() && notes.back().frame >= frame) notes.pop_back();
        notes.push_back({frame, closing.state(), alpha::hypersfaSceneNote()});
        if (notes.size() > limit * every + 2 * every) notes.pop_front();
    }
    void recall(uint64_t frame, ClosingMessage& closing) const {
        const auto at = std::lower_bound(notes.begin(), notes.end(), frame, [](const Note& n, uint64_t f) { return n.frame < f; });
        if (at == notes.end() || at->frame != frame) return;
        closing.state(at->closing);
        alpha::hypersfaSceneNote(at->scene);
    }
    void take(uint64_t frame, const alpha::NativeGame& game, Session session) {
        forget(frame - 1);
        game.snapshot(work);
        Point p{frame, work.bytes.size(), {}, {}, alpha::hypersfaSceneSave(), std::move(session)};
        const Point* before = points.empty() ? nullptr : &points.back();
        for (size_t at = 0, n = 0; at < work.bytes.size(); at += pageSize, ++n) {
            const size_t size = std::min(pageSize, work.bytes.size() - at);
            if (before && n < before->pages.size() && at + size <= before->size && !std::memcmp(before->pages[n]->data(), work.bytes.data() + at, size)) { p.pages.push_back(before->pages[n]); continue; }
            auto page = std::make_shared<Page>();
            std::memcpy(page->data(), work.bytes.data() + at, size);
            p.pages.push_back(std::move(page));
        }
        auto bytes = std::move(work.bytes);
        p.rest = work;
        work.bytes = std::move(bytes);
        points.push_back(std::move(p));
        if (points.size() > limit) points.pop_front();
    }
    void forget(uint64_t after) { while (!points.empty() && points.back().frame > after) points.pop_back(); }
    // The first frame it can go back to; 0 if none. Two after a point: some drawings need the frame before.
    uint64_t oldest() const { return points.empty() ? 0 : points.front().frame + 2; }
    // Loads the last point that serves to show a frame. Returns its number, and the session of then.
    uint64_t load(uint64_t frame, alpha::NativeGame& game, Session& session) {
        size_t n = points.size() - 1;
        while (n && points[n].frame + 2 > frame) --n;
        const auto& p = points[n];
        work = p.rest;
        work.bytes.resize(p.size);
        for (size_t at = 0, k = 0; at < p.size; at += pageSize, ++k) std::memcpy(work.bytes.data() + at, p.pages[k]->data(), std::min(pageSize, p.size - at));
        game.restore(work);
        alpha::hypersfaSceneLoad(p.scene);
        session = p.session;
        return p.frame;
    }
    size_t count() const { return points.size(); }
    double megabytes() const {                                          // of its own, without the pages shared
        size_t pages = 0;
        for (size_t n = 0; n < points.size(); ++n)
            for (size_t k = 0; k < points[n].pages.size(); ++k) pages += !n || k >= points[n - 1].pages.size() || points[n - 1].pages[k] != points[n].pages[k];
        return double(pages * pageSize) / (1 << 20);
    }

private:
    static constexpr size_t pageSize = 4096;
    using Page = std::array<uint8_t, pageSize>;
    struct Point {
        uint64_t frame;
        size_t size;
        std::vector<std::shared_ptr<const Page>> pages;
        alpha::NativeGame::Snapshot rest;                               // its bytes are in the pages
        std::vector<uint8_t> scene;
        Session session;
    };
    std::deque<Point> points;
    std::deque<Note> notes;
    alpha::NativeGame::Snapshot work;
};

}
