#pragma once
#include "Bridge.h"

namespace virgil {
// Exercise the WinMM boundary without sending packets to the user's DAW.
struct TestMidi : WindowsMidiService::Transport,WindowsMidiService::Configuration {
    enum class Fault { none, unavailable, activation, init, update, noReply, rejected, open, prepare, send };
    static inline Fault fault{};
    static inline bool busy=false, havePort=false;
    static inline int resets=0, closes=0, sends=0, shutdowns=0, refs=0;
    static inline SongCommand::Packet packet;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID,void**)override{return E_NOINTERFACE;}
    ULONG STDMETHODCALLTYPE AddRef()override{return ++refs;}
    ULONG STDMETHODCALLTYPE Release()override{return --refs;}
    static HRESULT WINAPI activate(REFCLSID,IUnknown*,DWORD,REFIID,void** out){
        static TestMidi mock;
        if(fault==Fault::unavailable)return E_FAIL;
        *out=static_cast<Transport*>(&mock);mock.AddRef();return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Activate(REFIID,void** out)override{
        if(fault==Fault::activation)return E_FAIL;
        *out=static_cast<Configuration*>(this);AddRef();return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Initialize(GUID,IUnknown*,IUnknown*)override{
        return fault==Fault::init?E_FAIL:S_OK;
    }
    HRESULT STDMETHODCALLTYPE UpdateConfiguration(LPCWSTR json,LPWSTR* out)override{
        if(fault==Fault::update||!wcsstr(json,L"VIRGIL Send")||!wcsstr(json,L"VIRGIL FL"))return E_FAIL;
        if(fault==Fault::noReply)return S_OK;
        auto reply=fault==Fault::rejected?LR"({"success":false})":LR"({"success":true})";
        const auto size=(wcslen(reply)+1)*sizeof(wchar_t);
        *out=static_cast<LPWSTR>(CoTaskMemAlloc(size));memcpy(*out,reply,size);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Shutdown()override{++shutdowns;return S_OK;}
    static UINT WINAPI count(){return 3;}
    static MMRESULT WINAPI caps(UINT_PTR index,MIDIOUTCAPSW* caps,UINT){
        if(!index)return MMSYSERR_BADDEVICEID;
        auto name=index==2&&havePort?L"VIRGIL Send":L"VIRGIL Send 2";
        std::copy_n(name,wcslen(name)+1,caps->szPname);
        return 0;
    }
    static MMRESULT WINAPI open(HMIDIOUT* p,UINT index,DWORD_PTR,DWORD_PTR,DWORD){
        if(index!=2||fault==Fault::open)return MMSYSERR_ALLOCATED;
        *p=reinterpret_cast<HMIDIOUT>(&packet);return 0;
    }
    static MMRESULT WINAPI prepare(HMIDIOUT,MIDIHDR*,UINT){
        return fault==Fault::prepare?MMSYSERR_NOMEM:0;
    }
    static MMRESULT WINAPI send(HMIDIOUT,MIDIHDR* header,UINT){
        if(fault==Fault::send||header->dwBufferLength!=packet.size())return MMSYSERR_ERROR;
        ++sends;
        memcpy(packet.data(),header->lpData,packet.size());return 0;
    }
    static MMRESULT WINAPI release(HMIDIOUT,MIDIHDR*,UINT){return busy?MIDIERR_STILLPLAYING:0;}
    static MMRESULT WINAPI reset(HMIDIOUT){busy=false;++resets;return 0;}
    static MMRESULT WINAPI close(HMIDIOUT){++closes;return 0;}
    static void attach(WindowsTransport& wire){
        fault=Fault::none;busy=havePort=false;
        sends=resets=closes=shutdowns=0;
        wire.api={activate,count,caps,open,prepare,send,release,reset,close};
    }
};

inline int linkTests(){
    using M=TestMidi;
    using F=M::Fault;
    WindowsTransport wire;
    M::attach(wire);
    for(auto error:{F::unavailable,F::activation,F::init,F::update,F::noReply,F::rejected}){
        M::fault=error;
        if(wire.setup()||M::refs)return fail("Service fault");
    }
    M::fault=F::none;
    if(!wire.setup()||M::refs||M::shutdowns!=4||wire.open()||wire.send({},0))return fail("Missing device");
    M::havePort=true;M::fault=F::open;
    if(!wire.setup()||wire.open())return fail("Device in use");
    M::fault=F::prepare;
    if(!wire.open()||!wire.open()||wire.send({},0))return fail("Prepare fault");
    M::fault=F::send;
    if(wire.send({},0))return fail("Send fault");
    M::fault=F::none;
    if(!wire.send({Action::play,2000},173318076)||
       M::packet!=SongCommand::Packet{240,125,86,82,71,1,60,63,82,82,2,80,15,0,0,247})return fail("Play wire format");
    M::busy=true;
    if(wire.ready()||wire.send({},0)||M::sends!=1)return fail("Header reused early");
    wire.close();
    if(M::resets!=1||M::closes!=1||!wire.ready())return fail("Release of MIDI port");

    LocalTransport t;
    PlaybackRequests r(t);
    auto& link=t.link;
    if(link.active()||link.start()||link.halt()||link.pause()||link.seek(1))return fail("Unexpected default link");
    link.reset(true);
    int errors=0;
    auto expect=[&](Action action,uint32_t ms,double anchor=2,double song=3,double length=8){
        const auto cmd=link.take(anchor,song,length);
        if(cmd.action!=action||cmd.ms!=ms)++errors;
    };
    r.requestStartPlayback();r.requestSetPlaybackPosition(2.3457);
    expect(Action::play,4346);expect(Action::none,0);
    r.requestSetPlaybackPosition(5);r.requestSetPlaybackPosition(0);r.requestStartPlayback();
    expect(Action::play,2000);
    r.requestStartPlayback();expect(Action::play,3000);
    r.requestStartPlayback();expect(Action::play,2000,2,0);
    r.requestStartPlayback();expect(Action::play,2000,2,10);
    r.requestStartPlayback();r.requestStopPlayback();expect(Action::stop,0);
    link.pause();expect(Action::stopAt,3124,2,3.1238);
    link.pause();expect(Action::stopAt,0,2,0);
    link.pause();expect(Action::stopAt,94400000,2,94400);
    for(double time:{-1.,94400.01,double(NAN)}){
        link.pause();expect(Action::none,0,2,time);
    }
    link.seek(1);link.pause();expect(Action::stopAt,11100,2,11.1);
    link.pause();link.seek(1);expect(Action::stopAt,3000);
    link.pause();link.start();expect(Action::play,3000);
    link.pause();link.reset(true);expect(Action::none,0);
    r.requestStopPlayback();r.requestSetPlaybackPosition(99);expect(Action::stopAt,10000);
    r.requestSetPlaybackPosition(-1);expect(Action::seek,2000);
    r.requestSetPlaybackPosition(NAN);expect(Action::none,0);
    r.requestStartPlayback();expect(Action::none,0,-1);
    r.requestStartPlayback();expect(Action::none,0,86401);
    r.requestStartPlayback();expect(Action::none,0,0,0,0);
    r.requestSetPlaybackPosition(8001);expect(Action::seek,94400000,86400,0,8000);
    if(t.requested())return fail("Linked command started solo");
    t.start();r.requestSetPlaybackPosition(0.25);r.requestStopPlayback();
    if(t.requested()||t.next(64,48000,48000,false).start!=12000)return fail("Solo priority");
    expect(Action::none,0);
    r.requestStartPlayback();link.reset(false);link.reset(true);expect(Action::none,0);
    std::thread producer([&]{for(int i=0;i<20000;++i)link.start();});
    for(int i=0;i<20000;++i)link.seek(i/10000.);
    producer.join();
    expect(Action::play,4000);
    if(errors)return fail("Linked command coalescing");
    puts("PASS  song offset, ARA transport, MIDI protocol, service and driver failures");
    return 0;
}
}
