#pragma once
#include "Transport.h"
#include <atomic>

namespace virgil {
// The message thread publishes a fully prepared renderer. Neither thread
// waits for the other. The owner of a running call releases it on scope exit.
class RendererGate {
    enum State { suspended, available, rendering };
    static_assert(std::atomic<State>::is_always_lock_free);
    std::atomic<State> state{suspended};
public:
    void resume() noexcept { state = available; }
    bool busy() const noexcept { return state == rendering; }
    bool trySuspend() noexcept {
        auto expected = available;
        return state.compare_exchange_strong(expected, suspended) || expected == suspended;
    }
    template<class Process>
    void run(Process&& process) {
        auto expected = available;
        if (!state.compare_exchange_strong(expected, rendering)) return;
        struct Release {
            RendererGate& gate;
            ~Release() { gate.resume(); }
        } release{*this};
        process();
    }
};

enum class Route { input, editor, local, original, edit, missingAnchor, missingPosition, waiting };

// Render the editor on a silent scratch bus. During a song only the pinned
// interval may replace the input. During Stop, preserve unrelated live inputs.
template<class Renderer, class Buffer>
Route routeAudio(Renderer& renderer, Buffer& input, bool playing, bool realtime,
                 bool edit, bool known, int64_t at, int64_t anchor) {
    auto& transport = renderer.transport;
    const auto frames = input.getNumSamples();
    const bool linked = realtime && transport.link.active() && known && anchor >= 0;
    if (linked && !playing && !transport.requested())
        transport.follow(at <= anchor ? 0 : std::min(at - anchor, renderer.renderFrames));
    if (playing || !realtime) {
        transport.next(frames, renderer.renderRate, renderer.renderFrames, true);
        if (!playing) return Route::input;
        if (!known) return Route::missingPosition;
        if (anchor < 0) return Route::missingAnchor;
        const auto part = overlap(at, frames, anchor, renderer.renderFrames);
        for (int i = 0; i < part.count; i += Renderer::block) {
            const int n = std::min(part.count - i, Renderer::block);
            renderer.process(part.local + i, n, true);
            if (edit)
                for (int ch = 0; ch < input.getNumChannels(); ++ch)
                    input.copyFrom(ch, part.offset + i, renderer.bus, ch, 0, n);
        }
        if (!part.count) {
            // Stop the editor clock outside the source without mixing its bus.
            if (linked && frames > 0)
                renderer.process(at < anchor ? 0 : renderer.renderFrames,
                                 std::min(frames, Renderer::block), false);
            return Route::input;
        }
        transport.follow(part.local + part.count);
        return edit ? Route::edit : Route::original;
    }

    auto result = Route::editor;
    for (int i = 0; i < frames;) {
        const auto part = transport.next(std::min(frames - i, Renderer::block),
                                         renderer.renderRate, renderer.renderFrames, false);
        renderer.process(part.start, part.count, part.playing);
        if (part.playing) result = Route::local;
        for (int ch = 0; ch < input.getNumChannels(); ++ch)
            input.addFrom(ch, i, renderer.bus, ch, 0, part.count);
        i += part.count;
    }
    return result;
}
}
