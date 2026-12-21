#include "WindowsImport.h"
#include "FLSetup.h"

static constexpr auto title=L"VIRGIL " JucePlugin_VersionString;

static int configure(HINSTANCE module){
    using namespace virgil::setup;
    if(flRunning()){
        MessageBoxW(nullptr,L"Save your work and close all FL Studio windows before setup.\n"
            L"To send audio instead, choose VIRGIL from the sample waveform menu.",title,MB_OK|MB_ICONINFORMATION);
        return 1;
    }
    wchar_t exe[MAX_PATH]{};
    const auto length=GetModuleFileNameW(module,exe,MAX_PATH);
    if(!length||length>=MAX_PATH||GetDriveTypeW(std::wstring(exe,3).c_str())!=DRIVE_FIXED){
        MessageBoxW(nullptr,L"Move VIRGIL.exe to a permanent local folder and try again.",title,MB_OK);
        return 1;
    }
    std::wstring prompt=L"Enable Auto FL for this Windows user?\n\n"
        L"Add VIRGIL to an empty FL Studio 26 External tools slot:\n";
    prompt+=exe;
    prompt+=L"\n\nInstall VIRGIL Transport in your FL user folder and prepare MIDI ports.\n"
        L"Enable it on the VIRGIL FL input if that input has no custom mapping.\n"
        L"Existing tools and custom scripts will be preserved.\n\n"
        L"Enable automatic file reception and Vovious transport linking in VIRGIL. "
        L"Keep this program in its current folder.";
    if(MessageBoxW(nullptr,prompt.c_str(),title,MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDYES)return 0;
    if(flRunning()||!knownFL(HKEY_CURRENT_USER)){
        MessageBoxW(nullptr,L"Run FL Studio 26 once and close all FL windows before setup.",title,MB_OK);
        return 1;
    }
    const auto com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    auto result=localProfile(exe).install(ensurePorts());
    if(SUCCEEDED(com))CoUninitialize();
    auto text=describe(result)+L"\n\nOpen VIRGIL on a dedicated vocal insert.";
    MessageBoxW(nullptr,text.c_str(),title,MB_OK|MB_ICONINFORMATION);
    return result.complete()?0:1;
}

// No arguments opens interactive setup. Launch with file only sends a path.
int WINAPI WinMain(HINSTANCE module,HINSTANCE,LPSTR args,int){
    using namespace virgil::flimport;
    if(!*args)return configure(module);
    const auto result=Sender::command(GetCommandLineW());
    if(result==Result::sent)return 0;
    const auto text=result==Result::invalid?L"Choose one WAV or Ogg in FL Studio. Set External tools to Launch with file.":
                    result==Result::busy?L"An import is already pending. Check the VIRGIL panel.":
                    L"Click Receive FL on an empty VIRGIL instance in this FL Studio project first.\n"
                    L"Use a dedicated vocal insert and keep the plugin unbridged.";
    MessageBoxW(nullptr,text,title,MB_OK|MB_ICONINFORMATION);
    return 1;
}
