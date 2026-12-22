#pragma once
#include "Timeline.h"
#include <array>
#include <atomic>

namespace virgil {
enum class Action : uint8_t { none, seek, play, stop, stopAt, insert };
struct SongCommand {
    Action action{};
    uint32_t ms{};
    using Packet = std::array<uint8_t,16>;
    // Non-commercial SysEx, "VRG", version, instance, command, absolute ms.
    Packet encode(uint32_t instance) const noexcept {
        Packet data{0xf0,0x7d,'V','R','G',1};
        for(int i=0;i<4;++i){
            data[6+i]=(instance>>(7*i))&127;
            data[11+i]=(ms>>(7*i))&127;
        }
        data[10]=uint8_t(action);
        data[15]=0xf7;
        return data;
    }
};

// ARA callbacks publish only intent. A single exchange on the message thread
// takes the latest position and the latest run state as one coherent request.
class TransportLink {
    static constexpr uint64_t enabled=1ull<<26, play=1ull<<24, stop=1ull<<25;
    static constexpr uint64_t position=play-1, pauseAtCursor=play|stop, state=play|stop, epoch=enabled<<1;
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    std::atomic<uint64_t> pending{0};
    bool post(uint64_t mask,uint64_t bits) noexcept {
        auto old=pending.load();
        if(!(old&enabled))return false;
        const auto generation=old/epoch;
        while(!pending.compare_exchange_weak(old,(old&~mask)|bits))
            if(old/epoch!=generation)return true; // cancelled, do not replay locally
        return true;
    }
public:
    bool active() const noexcept {return (pending.load()&enabled)!=0;}
    void reset(bool on) noexcept {
        const auto next=(pending.load()&~(epoch-1))+epoch;
        pending.store(next|(on?enabled:0));
    }
    bool start() noexcept {return post(state,play);}
    bool halt() noexcept {return post(state,stop);}
    bool pause() noexcept {return post(state|position,pauseAtCursor);}
    bool seek(double seconds) noexcept {
        if(!std::isfinite(seconds))return active();
        // Code zero means "no locate". Time zero is a valid explicit seek.
        return post(position,1+uint64_t(std::llround(std::clamp(seconds,0.,8000.)*1000)));
    }
    SongCommand take(double anchor,double song,double length) noexcept {
        const auto request=pending.fetch_and(~(state|position));
        const auto seekCode=request&position;
        if(!(request&(state|position))||!(anchor>=0 && anchor<=86400)||!(length>0))return {};
        // Reuse FL's stop-and-locate command. Plain Stop rewinds in FL.
        if((request&state)==pauseAtCursor && !seekCode){
            if(!(song>=0 && song<=94400))return {};
            return {Action::stopAt,uint32_t(std::llround(song*1000.))};
        }
        if((request&stop)&&!seekCode)return {Action::stop};
        double local=song-anchor;
        if(!(local>=0 && local<length))local=0;
        if(seekCode)local=std::min(double(seekCode-1)/1000.,length);
        const auto action=(request&stop)?Action::stopAt:(request&play)?Action::play:Action::seek;
        return {action,uint32_t(std::llround((anchor+local)*1000.))};
    }
};
}
