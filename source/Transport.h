#pragma once
#include "TransportLink.h"
#include <atomic>
#include <cstdint>

namespace virgil {
// Producers may call the commands concurrently. Only the audio thread calls next().
// Commands apply at the next block boundary; seconds are clamped to 0..8000.
// A cycle shorter than 64 project frames is ignored. maxFrames must be positive.
class LocalTransport {
public:
    TransportLink link;
    struct Part { bool playing; int64_t start; int count; };
    void start() noexcept { update([](uint64_t s) { return s | playingBit; }); }
    void stop() noexcept { update([](uint64_t s) { return s & ~playingBit; }); }
    void seek(double seconds) noexcept {
        const auto p = encode(seconds, 500000.0);
        update([p](uint64_t s) { return ((s + seekStep) & ~positionMask) | p; });
    }
    void cancel() noexcept {
        update([](uint64_t s) { return ((s + seekStep) & ~(positionMask | playingBit)); });
    }
    void setCycle(double startSeconds, double durationSeconds) noexcept {
        const double a = clampSeconds(startSeconds);
        const double d = clampSeconds(durationSeconds);
        const auto first = encode(a, 500000.0);
        const auto last = encode(std::min(8000.0, a + d), 500000.0);
        cycle.store((uint64_t(first) << 32) | last);
    }
    void enableCycle(bool enabled) noexcept { cycling.store(enabled); }
    bool requested() const noexcept { return (control.load() & playingBit) != 0; }
    // Audio thread only. Resume from the last frame heard in the song.
    void follow(int64_t nextFrame) noexcept {
        cursor = nextFrame;
        seenSeek = control.load() & seekMask;
    }
    Part next(int maxFrames, double hz, int64_t totalFrames, bool hostPlaying) noexcept {
        auto state = control.load();
        if (hostPlaying) {
            // One attempt only: a concurrent command is never overwritten.
            if (state & playingBit)
                control.compare_exchange_strong(state, bump(state & ~playingBit));
            return {false, 0, maxFrames};
        }
        const auto seekVersion = state & seekMask;
        if (seekVersion != seenSeek && totalFrames > 0) {
            const auto frame = frameAt(double(state & positionMask) / 500000.0, hz);
            cursor = std::clamp<int64_t>(frame, 0, totalFrames);
            seenSeek = seekVersion;
        }
        if (!(state & playingBit) || maxFrames <= 0 || !validHz(hz) || totalFrames <= 0)
            return {false, cursor, maxFrames};
        if (cursor >= totalFrames) cursor = 0;
        int64_t end = totalFrames, loopStart = 0;
        bool looping = false;
        if (cycling.load()) {
            const auto value = cycle.load();
            const auto a = frameAt(double(uint32_t(value >> 32)) / 500000.0, hz);
            const auto b = frameAt(double(uint32_t(value)) / 500000.0, hz);
            if (a < totalFrames && b > a) {
                end = std::min(b, totalFrames);
                if (end - a >= 64) { looping = true; loopStart = a; }
                else end = totalFrames;
            }
        }
        if (looping && cursor >= end) cursor = loopStart;
        const auto count = int(std::min<int64_t>(maxFrames, end - cursor));
        const auto startFrame = cursor;
        cursor += count;
        if (looping && cursor == end) cursor = loopStart;
        else if (cursor == totalFrames) {
            // Failure means a newer producer command wins.
            control.compare_exchange_strong(state, bump(state & ~playingBit));
        }
        return {true, startFrame, count};
    }
private:
    static constexpr uint64_t positionMask = (uint64_t(1) << 32) - 1;
    static constexpr uint64_t playingBit = uint64_t(1) << 32;
    static constexpr uint64_t commandStep = uint64_t(1) << 33;
    static constexpr uint64_t seekStep = uint64_t(1) << 49;
    static constexpr uint64_t seekMask = ~((uint64_t(1) << 49) - 1);
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    static double clampSeconds(double s) noexcept {
        return std::isfinite(s) ? std::clamp(s, 0.0, 8000.0) : 0.0;
    }
    static uint32_t encode(double s, double scale) noexcept {
        return uint32_t(std::llround(clampSeconds(s) * scale));
    }
    static uint64_t bump(uint64_t s) noexcept {
        constexpr uint64_t mask = ((uint64_t(1) << 16) - 1) << 33;
        return (s & ~mask) | ((s + commandStep) & mask);
    }
    template<class F> void update(F f) noexcept {
        auto old = control.load();
        while (!control.compare_exchange_weak(old, bump(f(old)))) {}
    }
    std::atomic<uint64_t> control{0}, cycle{0};
    std::atomic<bool> cycling{false};
    uint64_t seenSeek = 0;
    int64_t cursor = 0;
};
}
