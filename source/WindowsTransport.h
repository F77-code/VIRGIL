#pragma once
#include "TransportLink.h"
#include <windows.h>
#include <mmsystem.h>
#include "WindowsMidiService.h"

namespace virgil {
// Message thread only. No driver calls, handles or host callbacks in processBlock.
// Keep the long message alive until WinMM returns ownership of its header.
class WindowsTransport {
    HMIDIOUT port{};
    MIDIHDR header{};
    SongCommand::Packet packet{};
    bool prepared=false;
public:
    struct Api {
        decltype(&CoCreateInstance) activate=CoCreateInstance;
        decltype(&midiOutGetNumDevs) count=midiOutGetNumDevs;
        decltype(&midiOutGetDevCapsW) caps=midiOutGetDevCapsW;
        decltype(&midiOutOpen) open=midiOutOpen;
        decltype(&midiOutPrepareHeader) prepare=midiOutPrepareHeader;
        decltype(&midiOutLongMsg) send=midiOutLongMsg;
        decltype(&midiOutUnprepareHeader) release=midiOutUnprepareHeader;
        decltype(&midiOutReset) reset=midiOutReset;
        decltype(&midiOutClose) close=midiOutClose;
    } api;
    WindowsTransport()=default;
    WindowsTransport(const WindowsTransport&)=delete;
    ~WindowsTransport(){close();}
    UINT device()const{
        const auto count=api.count();
        for(UINT i=0;i<count;++i){
            MIDIOUTCAPSW caps{};
            if(!api.caps(i,&caps,sizeof caps)&&std::wcscmp(caps.szPname,L"VIRGIL Send")==0)
                return i;
        }
        return UINT(-1);
    }
    bool setup()const{
        return device()!=UINT(-1)||WindowsMidiService::create(api.activate,[](LPCWSTR reply){
            return bool(juce::JSON::parse(juce::String(reply)).getProperty("success",false));
        });
    }
    bool open(){
        if(port)return true;
        auto id=device();
        return id!=UINT(-1)&&api.open(&port,id,0,0,CALLBACK_NULL)==MMSYSERR_NOERROR;
    }
    bool ready(){
        if(prepared)prepared=api.release(port,&header,sizeof header)!=MMSYSERR_NOERROR;
        return !prepared;
    }
    bool send(SongCommand command,uint32_t instance){
        if(!port||!ready())return false;
        packet=command.encode(instance);
        header={};
        header.lpData=reinterpret_cast<LPSTR>(packet.data());
        header.dwBufferLength=DWORD(packet.size());
        if(api.prepare(port,&header,sizeof header))return false;
        prepared=true;
        return api.send(port,&header,sizeof header)==MMSYSERR_NOERROR;
    }
    void close(){
        if(!port)return;
        if(!ready()){api.reset(port);ready();}
        api.close(port);
        port=nullptr;
    }
};
}
