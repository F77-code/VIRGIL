#pragma once
#include "Session.h"
#include <cstdio>

namespace virgil {
struct TestRenderer {
    static constexpr int block=64;
    LocalTransport transport;
    AudioBuffer<float> bus{2,block};
    double renderRate=48000;
    int64_t renderFrames=99;
    int calls=0;
    int64_t last=-1;
    bool active=false;
    void process(int64_t start,int n,bool playing){
        ++calls;last=start;active=playing;
        bus.clear();
        for(int i=0;i<n;++i)
            for(int c=0;c<2;++c)
                bus.setSample(c,i,playing?float(start+i+1+c):0.25f);
    }
};
}

static int playbackTests(){
    using namespace virgil;
    TestRenderer r;
    AudioBuffer<float> in(2,150);
    auto run=[&](bool play,bool edit,int64_t at,int64_t anchor,bool known=true,bool realtime=true){
        for(int c=0;c<2;++c)std::fill_n(in.getWritePointer(c),150,-1.0f);
        return routeAudio(r,in,play,realtime,edit,known,at,anchor);
    };
    RendererGate gate;
    int called=0;
    auto visit=[&]{++called;};
    gate.run(visit);
    gate.resume();
    bool excluded=false;
    gate.run([&]{excluded=gate.busy()&&!gate.trySuspend();gate.run(visit);});
    gate.run(visit);
    if(!gate.trySuspend())return fail("Gate did not suspend");
    gate.run(visit);
    if(called!=1||gate.busy()||!excluded)return fail("Gate exclusion");
    if(run(true,true,0,0,false)!=Route::missingPosition||run(true,true,0,-1)!=Route::missingAnchor||
       run(true,true,99,0)!=Route::input||r.calls)return fail("Unknown position or end");
    if(run(true,false,0,7)!=Route::original||in.getSample(0,7)!=-1||r.calls!=2)return fail("Original");
    if(run(true,true,0,7)!=Route::edit)return fail("Edit");
    for(int c=0;c<2;++c)
        for(int i=0;i<150;++i)
            if(in.getSample(c,i)!=(i>=7&&i<106?float(i-6+c):-1.f))return fail("Partial block");
    if(run(false,false,0,-1)!=Route::editor||in.getSample(1,149)!=-0.75f)return fail("Stopped editor");
    PlaybackRequests controller(r.transport);
    controller.requestSetPlaybackPosition(90./48000);
    controller.requestSetCycleRange(0,99./48000);
    controller.requestEnableCycle(true);
    controller.requestStartPlayback();
    if(run(false,false,0,-1)!=Route::local||in.getSample(0,0)!=90||in.getSample(0,9)!=0)
        return fail("Local seek and loop");
    controller.requestStopPlayback();
    controller.requestEnableCycle(false);
    if(run(false,false,0,-1)!=Route::editor)return fail("Local stop");
    controller.requestStartPlayback();
    if(run(true,true,98,0)!=Route::edit||in.getSample(0,0)!=99||in.getSample(0,1)!=-1||
       r.transport.requested())return fail("Host takes over");
    controller.requestStartPlayback();
    if(run(false,true,1,1,true,false)!=Route::input||r.transport.requested())return fail("Offline isolation");
    if(run(true,true,0,110)!=Route::edit)return fail("Follow block");
    r.transport.start();
    if(run(false,false,0,0)!=Route::local||in.getSample(0,0)!=40)return fail("Resume after FL");
    r.transport.link.reset(true);
    if(run(true,true,0,200)!=Route::input||r.active||r.last!=0||in.getSample(0,0)!=-1)
        return fail("Before linked region");
    if(run(true,true,299,200)!=Route::input||r.active||r.last!=99)
        return fail("After linked region");
    if(run(false,true,228,200)!=Route::editor||r.last!=28||r.active)return fail("Follow stopped song");
    if(run(false,true,100,200)!=Route::editor||r.last!=0)return fail("Follow stopped pre-roll");
    r.transport.start();
    // At local sample zero the test renderer adds +1 to the input of -1.
    if(run(false,true,214,200)!=Route::local||in.getSample(0,0)!=0)return fail("Solo cursor");
    run(false,true,0,-1);
    run(true,true,0,0,false);
    AudioBuffer<float> empty(2,0);
    if(routeAudio(r,empty,true,true,true,true,0,1)!=Route::input)return fail("Empty linked block");
    puts("PASS  editor preview, local transport, FL sync, overlap and exclusive rendering");
    return 0;
}
