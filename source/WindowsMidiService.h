#pragma once
#include <windows.h>
#include <objbase.h>
#include <cwchar>

namespace virgil {
// Windows MIDI Services inbox COM ABI. Identifiers and method order from
// Microsoft's WindowsMidiServices.idl, Midi2MidiSrvTransport.idl and
// Midi2LoopbackMidiTransport.idl. No runtime or driver is bundled.
struct WindowsMidiService {
    struct Transport : IUnknown {
        virtual HRESULT STDMETHODCALLTYPE Activate(REFIID,void**)=0;
    };
    struct Configuration : IUnknown {
        virtual HRESULT STDMETHODCALLTYPE Initialize(GUID,IUnknown*,IUnknown*)=0;
        virtual HRESULT STDMETHODCALLTYPE UpdateConfiguration(LPCWSTR,LPWSTR*)=0;
        virtual HRESULT STDMETHODCALLTYPE Shutdown()=0;
    };
    static GUID guid(LPCWSTR name){
        GUID value{};
        CLSIDFromString(name,&value);
        return value;
    }
    // Both the host and setup request only the transient VIRGIL pair.
    // The host checks the JSON response, setup checks the actual WinMM ports.
    template<class CheckReply>
    static bool create(decltype(&CoCreateInstance) activate,CheckReply check){
        Transport* service=nullptr;
        if(FAILED(activate(guid(L"{2BA15E4E-5417-4A66-85B8-2B2260EFBC84}"),nullptr,CLSCTX_INPROC_SERVER,
                           guid(L"{EA264200-3328-49E5-8815-73649A8748BE}"),reinterpret_cast<void**>(&service))))
            return false;
        Configuration* config=nullptr;
        auto hr=service->Activate(guid(L"{F19DD642-1809-4497-9EEE-F230B11BD6FB}"),reinterpret_cast<void**>(&config));
        bool ok=false;
        if(SUCCEEDED(hr)){
            hr=config->Initialize(guid(L"{942BF02D-93C0-4EA8-B03E-D51156CA75E1}"),nullptr,nullptr);
            if(SUCCEEDED(hr)){
                constexpr auto request=LR"({
                  "endpointTransportPluginSettings": {
                    "{942BF02D-93C0-4EA8-B03E-D51156CA75E1}": {
                      "create": {
                        "{E85C2D20-BDE8-48A6-AD3F-3C2A53915E15}": {
                          "endpointA": {"name":"VIRGIL Send","uniqueIdentifier":"VIRGIL_CTRL_A","umpOnly":false},
                          "endpointB": {"name":"VIRGIL FL","uniqueIdentifier":"VIRGIL_CTRL_B","umpOnly":false}
                        }
                      }
                    }
                  }
                })";
                LPWSTR reply=nullptr;
                hr=config->UpdateConfiguration(request,&reply);
                if(SUCCEEDED(hr)&&reply)ok=check(reply);
                CoTaskMemFree(reply);
                config->Shutdown();
            }
            config->Release();
        }
        service->Release();
        return ok;
    }
};
}
