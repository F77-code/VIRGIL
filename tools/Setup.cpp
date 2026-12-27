#include "WindowsDeployment.h"
#include "FLSetup.h"
#include <commctrl.h>
#include <shellapi.h>

namespace {
using namespace virgil::setup;
constexpr auto title=L"VIRGIL Setup  " JucePlugin_VersionString;
constexpr auto uninstallKey=LR"(Software\Microsoft\Windows\CurrentVersion\Uninstall\VirgilAudio.VIRGIL)";
constexpr DWORD currentVersion=JucePlugin_VersionCode;

struct Registration {
    const Locations& paths;
    bool remove;
    DWORD previous=0;

    bool read(){
        DWORD n=sizeof(previous);
        auto result=RegGetValueW(HKEY_LOCAL_MACHINE,uninstallKey,L"Version",RRF_RT_REG_DWORD,
                                 nullptr,&previous,&n);
        if(result==ERROR_FILE_NOT_FOUND)return !remove&&missingKey(HKEY_LOCAL_MACHINE,uninstallKey);
        std::wstring location;
        return result==ERROR_SUCCESS&&previous>0&&previous<=currentVersion&&
               (!remove||previous==currentVersion)&&
               Fields{HKEY_LOCAL_MACHINE}.get(L"InstallLocation",location,uninstallKey)&&
               !_wcsicmp(location.c_str(),paths.home.c_str());
    }
    bool commit()const{
        if(remove)return RegDeleteKeyW(HKEY_LOCAL_MACHINE,uninstallKey)==ERROR_SUCCESS;
        HKEY key=nullptr;
        DWORD result=0;
        if(RegCreateKeyExW(HKEY_LOCAL_MACHINE,uninstallKey,0,nullptr,0,KEY_SET_VALUE,
                           nullptr,&key,&result)!=ERROR_SUCCESS)return false;
        Fields fields{key};
        auto command=L"\""+paths.maintenance().native()+L"\"";
        const bool ok=fields.put(L"DisplayName",L"VIRGIL (VST3)")&&fields.put(L"Publisher",L"Virgil Audio")&&
            fields.put(L"InstallLocation",paths.home.c_str())&&
            fields.put(L"UninstallString",(command+L" /remove").c_str())&&
            fields.put(L"ModifyPath",command.c_str())&&fields.put(L"DisplayVersion",L"" JucePlugin_VersionString)&&
            !RegSetValueExW(key,L"Version",0,REG_DWORD,reinterpret_cast<const BYTE*>(&currentVersion),sizeof(currentVersion));
        RegCloseKey(key);
        if(!ok&&result==REG_CREATED_NEW_KEY)RegDeleteKeyW(HKEY_LOCAL_MACHINE,uninstallKey);
        return ok;
    }
};
fs::path runningFile(){
    std::wstring name(32768,0);
    const auto n=GetModuleFileNameW(nullptr,name.data(),DWORD(name.size()));
    if(!n||n>=name.size())return {};
    name.resize(n);
    return name;
}
enum Exit : int { success, failed, busy, conflict, cancelled, partial };
int machine(const Locations& paths,bool remove){
    if(!IsUserAnAdmin())return failed;
    if(flRunning())return busy;
    Registration registration{paths,remove};
    if(!registration.read())return conflict;
    const auto self=runningFile();
    std::ifstream input(self,std::ios::binary);
    if(!input)return failed;
    const std::string installer(std::istreambuf_iterator<char>(input),{});
    if(!input.good()||installer.empty()||!matches(self,installer))return failed;
    input.close();
    Deployment deployment{paths,{{
        {paths.plugin(),controller(nullptr,102)},{paths.helper(),controller(nullptr,103)},
        {paths.home/L"Guide-RU.txt",controller(nullptr,104)},
        {paths.home/L"Licenses.txt",controller(nullptr,105)},
        {paths.maintenance(),installer}
    }}};
    if(flRunning())return busy;
    return deployment.apply(remove,registration.previous!=0,[](void* registration){
        return static_cast<Registration*>(registration)->commit();
    },&registration)?success:failed;
}
int elevate(const Locations& paths,bool remove){
    if(IsUserAnAdmin())return machine(paths,remove);
    const auto exe=runningFile();
    SHELLEXECUTEINFOW run{sizeof(run)};
    run.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC;
    run.lpVerb=L"runas";
    run.lpFile=exe.c_str();
    run.lpParameters=remove?L"/machine-remove":L"/machine-install";
    run.nShow=SW_SHOWNORMAL;
    if(!ShellExecuteExW(&run))return GetLastError()==ERROR_CANCELLED?cancelled:failed;
    DWORD status=failed;
    if(WaitForSingleObject(run.hProcess,INFINITE)==WAIT_OBJECT_0)GetExitCodeProcess(run.hProcess,&status);
    CloseHandle(run.hProcess);
    return int(status);
}
bool dialog(PCWSTR heading,const std::wstring& details,PCWSTR button=nullptr,bool warning=false){
    TASKDIALOG_BUTTON action{100,button};
    TASKDIALOGCONFIG c{};
    c.cbSize=sizeof(c);
    c.dwFlags=TDF_ALLOW_DIALOG_CANCELLATION|TDF_SIZE_TO_CONTENT;
    c.pszWindowTitle=title;
    c.pszMainInstruction=heading;
    c.pszContent=details.c_str();
    c.pszMainIcon=warning?TD_WARNING_ICON:TD_INFORMATION_ICON;
    c.dwCommonButtons=button?TDCBF_CANCEL_BUTTON:TDCBF_CLOSE_BUTTON;
    if(button){
        c.pButtons=&action;
        c.cButtons=1;
        c.nDefaultButton=100;
    }
    int selected=0;
    if(FAILED(TaskDialogIndirect(&c,&selected,nullptr,nullptr))){
        auto text=std::wstring(heading)+L"\n\n"+details;
        return MessageBoxW(nullptr,text.c_str(),title,button?MB_OKCANCEL:MB_OK)==IDOK;
    }
    return selected==100;
}
int explain(int status){
    if(status==busy)dialog(L"Close FL Studio first",L"Save your projects, close all FL Studio windows and run setup again.",nullptr,true);
    else if(status==conflict)dialog(L"Check the installed version",L"Use the installed maintenance program or a newer VIRGIL installer. No files were replaced.",nullptr,true);
    else if(status!=cancelled)dialog(L"Could not finish setup",
        L"Close audio applications and check permissions, disk space and the installed files. "
        L"Setup keeps original files in the Previous folder and will not remove modified binaries.",nullptr,true);
    return status;
}
bool editorPresent(const fs::path& vst,PCWSTR name){
    for(auto prefix:{L"",L"Celemony",L"Celemony\\Melodyne",L"DoublePi",L"DoublePi Technologies"}){
        std::error_code ec;
        auto file=vst/prefix/name;
        if(fs::is_regular_file(file,ec)||fs::is_regular_file(file/L"Contents"/L"x86_64-win"/name,ec))return true;
    }
    return false;
}
int setup(std::wstring_view command){
    const auto programs=knownFolder(FOLDERID_ProgramFiles);
    const auto common=knownFolder(FOLDERID_ProgramFilesCommon);
    if(programs.empty()||common.empty())return failed;
    Locations paths{programs/L"VIRGIL",common/L"VST3"};
    if(command==L"/machine-install")return machine(paths,false);
    if(command==L"/machine-remove")return machine(paths,true);
    const bool remove=command==L"/remove";
    if(!command.empty()&&!remove)return failed;
    if(flRunning())return explain(busy);
    if(!remove&&!knownFL(HKEY_CURRENT_USER)){
        dialog(L"Start FL Studio 26 once",L"Open FL Studio with your usual Windows account, close it and run setup again. "
               L"FL Studio and your chosen ARA editor must be installed separately.",nullptr,true);
        return partial;
    }
    Registration registration{paths,remove};
    if(!registration.read())return explain(conflict);
    auto profile=localProfile(paths.helper());
    profile.previousHelper=&helper090;
    if(remove){
        if(!dialog(L"Remove VIRGIL?",L"Remove the installed VST3, waveform tool and this user's VIRGIL setup. "
                   L"Restore previous binaries if available. Projects and audio files are kept.",L"Remove",true))return cancelled;
    }else{
        const bool repair=registration.previous==currentVersion;
        const bool update=registration.previous||GetFileAttributesW(paths.plugin().c_str())!=INVALID_FILE_ATTRIBUTES;
        const bool vovious=editorPresent(paths.vst,L"Vovious.vst3");
        const bool melodyne=editorPresent(paths.vst,L"Melodyne.vst3");
        std::wstring details=L"VST3 effect for FL Studio 26  /  Windows x64\n";
        details+=paths.plugin().native()+L"\n\nWaveform menu, Auto FL and VIRGIL Transport\n"+paths.home.native();
        details+=L"\n\n";
        if(vovious)details+=L"Vovious found.  ";
        if(melodyne)details+=L"Melodyne found.";
        if(!vovious&&!melodyne)details+=L"Install Vovious or Melodyne separately, or use Locate in VIRGIL.";
        if(update&&!repair)details+=L"\nPrevious standalone files will be kept for rollback.";
        details+=L"\n\nSetup will configure FL for this Windows user. Custom tools and MIDI scripts are preserved.";
        if(!dialog(repair?L"Repair VIRGIL":update?L"Update VIRGIL":L"Install VIRGIL",
                   details,repair?L"Repair":update?L"Update":L"Install"))return cancelled;
    }
    if(flRunning())return explain(busy);
    const auto status=elevate(paths,remove);
    if(status!=success)return explain(status);
    if(flRunning()){
        dialog(L"FL Studio opened during setup",L"Close FL and run setup again to finish the user settings.",nullptr,true);
        return partial;
    }
    if(remove){
        if(!profile.remove()){
            dialog(L"VIRGIL files removed. Check the waveform menu",
                L"Setup could not finish restoring External tools. Check the VIRGIL entry in F10 > File > External tools "
                L"before using it. Any saved menu backup was kept.",nullptr,true);
            return partial;
        }
        dialog(L"VIRGIL removed",L"Projects, renders and third-party plugins were left in place.");
        return success;
    }
    auto result=profile.install(ensurePorts());
    auto details=describe(result);
    details+=L"\n\nIn FL Studio, choose Add > Refresh plugin list (fast scan). "
             L"Stop playback and right-click the waveform > Tools > VIRGIL. "
             L"Check the vocal insert before using Edit.";
    dialog(result.complete()?L"VIRGIL is ready":L"VST3 installed. Check FL integration",details,nullptr,!result.complete());
    return result.complete()?success:partial;
}
}

int WINAPI WinMain(HINSTANCE,HINSTANCE,LPSTR,int){
    auto com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    int argc=0;
    auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    int code=failed;
    try{
        if(argv&&argc>=1&&argc<=2)code=setup(argc==1?L"":argv[1]);
    }catch(...){code=failed;}
    LocalFree(argv);
    if(SUCCEEDED(com))CoUninitialize();
    return code;
}
