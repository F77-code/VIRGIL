#pragma once
#include "WindowsProfile.h"
#include "WindowsMidiService.h"
#include <mmsystem.h>
#include <shlobj.h>

namespace virgil::setup {
inline fs::path knownFolder(REFKNOWNFOLDERID id){
    PWSTR path=nullptr;
    fs::path result;
    if(SUCCEEDED(SHGetKnownFolderPath(id,KF_FLAG_DONT_VERIFY,nullptr,&path)))result=path;
    CoTaskMemFree(path);
    return result;
}
inline bool hasOutput(){
    for(UINT i=0;i<midiOutGetNumDevs();++i){
        MIDIOUTCAPSW caps{};
        if(!midiOutGetDevCapsW(i,&caps,sizeof(caps))&&!wcscmp(caps.szPname,L"VIRGIL Send"))return true;
    }
    return false;
}
inline bool hasInput(){
    for(UINT i=0;i<midiInGetNumDevs();++i){
        MIDIINCAPSW caps{};
        if(!midiInGetDevCapsW(i,&caps,sizeof(caps))&&!wcscmp(caps.szPname,L"VIRGIL FL"))return true;
    }
    return false;
}
inline bool ensurePorts(){
    if(!hasOutput()&&!hasInput())
        WindowsMidiService::create(CoCreateInstance,[](LPCWSTR){return true;});
    for(int i=0;i<30;++i){
        if(hasOutput()&&hasInput())return true;
        Sleep(100);
    }
    return false;
}
inline Profile localProfile(const fs::path& exe){
    return {HKEY_CURRENT_USER,settingsFolder(HKEY_CURRENT_USER,knownFolder(FOLDERID_Documents)),exe,controller(nullptr)};
}
inline std::wstring describe(const Report& result){
    std::wstring text;
    if(result.menu==Menu::updated)text=L"Waveform menu updated from VIRGIL 0.9.0. The previous copy was kept.\n";
    else if(result.menuReady())text=L"Waveform menu ready. Right-click the waveform and choose VIRGIL.\n";
    else{
        if(result.menu==Menu::conflict)text=L"Existing VIRGIL entry or duplicate in External tools left unchanged.\n";
        text+=L"In F10 > File > External tools, use one VIRGIL entry with Launch with file:\n"+result.helper.native()+L"\n";
    }
    text+=result.script?L"VIRGIL Transport script installed.\n":
        L"Check your FL user data folder or existing MIDI script.\n";
    if(!result.ports)text+=L"Windows MIDI Services loopback unavailable. Use local playback or start the song from FL.\n";
    else text+=result.input?L"VIRGIL FL input enabled with VIRGIL Transport.\n":
        L"Check F10 > MIDI. Enable VIRGIL FL and select VIRGIL Transport.\n";
    text+=result.enabled?L"Auto FL enabled for this Windows user.":L"Enable Auto FL in the plugin.";
    return text;
}
}
