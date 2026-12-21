#pragma once
#include "Bridge.h"

namespace virgil {
// The installer code sees only a disposable subtree, never FL's live settings.
struct TestProfile {
    static inline int writesBeforeFault=0;
    static LSTATUS WINAPI failWrite(HKEY h,PCWSTR name,DWORD zero,DWORD type,const BYTE* data,DWORD n){
        if(writesBeforeFault--==0)return ERROR_ACCESS_DENIED;
        return RegSetValueExW(h,name,zero,type,data,n);
    }
    static BOOL WINAPI fullDisk(HANDLE,LPCVOID,DWORD,LPDWORD,LPOVERLAPPED){return FALSE;}
    static BOOL WINAPI shortWrite(HANDLE,LPCVOID,DWORD,LPDWORD,LPOVERLAPPED){return TRUE;}
    HKEY root=nullptr;
    String key="Software\\VIRGIL-Check-"+Uuid().toString();
    TestProfile(){
        DWORD result=0;
        if(!RegCreateKeyExW(HKEY_CURRENT_USER,key.toWideCharPointer(),0,nullptr,0,KEY_ALL_ACCESS,
                            nullptr,&root,&result)&&result!=REG_CREATED_NEW_KEY){
            RegCloseKey(root);root=nullptr;
        }
    }
    ~TestProfile(){
        if(!root)return;
        RegCloseKey(root);
        RegDeleteTreeW(HKEY_CURRENT_USER,key.toWideCharPointer());
    }
    bool write(const std::wstring& sub,PCWSTR name,PCWSTR value){
        return !RegSetKeyValueW(root,sub.c_str(),name,REG_SZ,value,DWORD((wcslen(value)+1)*sizeof(wchar_t)));
    }
    bool tool(int i,PCWSTR name,PCWSTR path,PCWSTR params){
        auto key=setup::row(i);
        return write(key,L"Name",name)&&write(key,L"FileName",path)&&write(key,L"Params",params);
    }
};

inline int autoTests(){
    using namespace setup;
    TestProfile profile;
    auto user=profile.root;
    if(!user)return fail("Test profile");
    const auto exe=LR"(C:\Music tools\VIRGIL.exe)";
    auto add=[&]{return registerMenu(user,exe);};
    if(add()!=Menu::unavailable||!profile.write(flKey,L"Test",L"1")||add()!=Menu::unavailable)
        return fail("Unsupported FL settings");
    profile.write(row(0),L"Name",L"");
    if(add()!=Menu::unavailable)return fail("Missing file field");
    profile.write(row(0),L"FileName",L"");
    if(add()!=Menu::unavailable)return fail("Missing launch flags");
    for(int i=0;i<8;i++)if(!profile.tool(i,L"Other",L"C:\\tool.exe",L"1"))return fail("Test tool");
    if(add()!=Menu::unavailable)return fail("No free slot");
    profile.tool(1,L"",L"C:\\custom.exe",L"0");
    profile.tool(2,L"",L"",L"1");
    profile.tool(3,L"",L"",L"0");
    profile.tool(4,L"",L"",L"0");
    profile.tool(7,L"VIRGIL",L"C:\\other.exe",L"2");
    if(add()!=Menu::conflict)return fail("Same tool name");
    profile.tool(7,L"Other",exe,L"1");
    if(add()!=Menu::conflict)return fail("Different launch mode");
    profile.tool(7,L"Other",L"C:\\other.exe",L"2");
    Entry check;
    if(fillEmpty(user,exe))return fail("Unexpected registry schema");
    auto tryFill=[&](int i){
        HKEY key=nullptr;
        if(RegOpenKeyExW(user,row(i).c_str(),0,KEY_ALL_ACCESS,&key)!=ERROR_SUCCESS)return true;
        const auto result=fillEmpty(key,exe,TestProfile::failWrite);
        RegCloseKey(key);
        return result;
    };
    if(tryFill(1))return fail("Recheck newly occupied slot");
    for(int failAt=0;failAt<3;++failAt){
        TestProfile::writesBeforeFault=failAt;
        if(tryFill(3)||!check.read(user,row(3))||!check.empty())return fail("External tools rollback");
    }
    if(add()!=Menu::installed||add()!=Menu::present)return fail("Idempotent menu registration");
    Entry entry;
    if(!entry.read(user,row(3))||entry.name!=L"VIRGIL"||entry.file!=exe||entry.params!=L"2"||
       !entry.read(user,row(4))||!entry.empty()||!entry.read(user,row(1))||entry.file!=L"C:\\custom.exe")
        return fail("Menu or adjacent tool changed");
    const auto set=[&](PCWSTR name,PCWSTR value){return profile.write(inputKey,name,value);};
    const auto matches=[&](PCWSTR name,PCWSTR value){
        std::wstring found;
        return Fields{user}.get(name,found,inputKey)&&found==value;
    };
    if(bindController(user))return fail("Invented MIDI device");
    for(auto field:{L"Type",L"ScriptFolder",L"Enabled",L"Port",L"IDString"}){
        if(!set(L"ConnectionCounter",L"7")||bindController(user)||!set(field,L""))
            return fail("Incomplete MIDI device");
    }
    if(bindController(user)||!set(L"Port",L"-1")||bindController(user)||!set(L"IDString",L"-")||
       bindController(user)||!set(L"Enabled",L"0")||bindController(user))
        return fail("Unknown MIDI layout");
    if(!set(L"Type",L"-3")||!set(L"ScriptFolder",L"Custom")||bindController(user)||
       !matches(L"ScriptFolder",L"Custom")||!set(L"Type",L"0")||bindController(user)||
       !matches(L"Enabled",L"0")||!set(L"ScriptFolder",L""))return fail("Custom MIDI mapping");
    for(int failAt=0;failAt<3;++failAt){
        TestProfile::writesBeforeFault=failAt;
        if(bindController(user,TestProfile::failWrite)||!matches(L"Type",L"0")||
           !matches(L"ScriptFolder",L"")||!matches(L"Enabled",L"0"))return fail("MIDI mapping rollback");
    }
    if(!bindController(user)||!matches(L"Type",L"-3")||!matches(L"ScriptFolder",L"VIRGIL Transport")||
       !matches(L"Enabled",L"1")||!matches(L"ConnectionCounter",L"7"))return fail("VIRGIL input binding");
    TestProfile::writesBeforeFault=0;
    if(!bindController(user,TestProfile::failWrite)||TestProfile::writesBeforeFault||
       !set(L"Enabled",L"0")||bindController(user,TestProfile::failWrite)||!bindController(user)||
       !matches(L"Enabled",L"1"))return fail("MIDI reactivation");
    if(!set(L"Type",L"0")||!set(L"ScriptFolder",L"")||!bindController(user)||
       !matches(L"ScriptFolder",L"VIRGIL Transport")||!matches(L"Port",L"-1")||!matches(L"IDString",L"-"))
        return fail("Active generic MIDI input");
    if(!isFL(L"fl64.EXE")||!isFL(L"FL.exe")||isFL(L"FL Studio Tools.exe"))return fail("FL process names");
    (void)flRunning();
    if(!controller(nullptr).empty())return fail("Unexpected controller resource");
    TemporaryFile root(".settings");
    const auto settings=root.getFile();
    std::filesystem::path directory(settings.getFullPathName().toWideCharPointer());
    if(installController(directory,"disabled")||installController(directory,{}))return fail("Unknown user folder");
    if(settings.createDirectory().failed())return fail("Create test settings");
    struct Cleanup { File folder; ~Cleanup(){folder.deleteRecursively();} } cleanup{settings};
    auto helper=File::getSpecialLocation(File::currentExecutableFile).getSiblingFile("VIRGIL.exe");
    auto module=LoadLibraryExW(helper.getFullPathName().toWideCharPointer(),nullptr,LOAD_LIBRARY_AS_DATAFILE);
    if(!module)return fail("Open controller resource");
    const std::string script(controller(module));
    FreeLibrary(module);
    const auto block=settings.getChildFile("Blocked");
    if(block.createDirectory().failed()||!block.getChildFile("Hardware").create().wasOk()||
       installController(directory/L"Blocked",script))return fail("Unexpected hardware path");
    if(installController(directory,script,TestProfile::fullDisk)||
       installController(directory,script,TestProfile::shortWrite))return fail("Incomplete MIDI script");
    if(script.find("#supportedDevices=VIRGIL FL")==script.npos||!installController(directory,script)||
       !installController(directory,script)||installController(directory,"test"))
        return fail("Missing MIDI resource or script conflict");
    auto changed=script;
    changed[0]='X';
    if(installController(directory,changed)||!installController(directory,script))return fail("Custom script overwritten");
    if(automatic(user)||!save(user,true))return fail("Auto FL initial state");
    FLPreferences prefs(user);
    if(!prefs.enabled)return fail("Saved Windows preference");
    using M=TestMidi;
    Bridge first(&prefs);
    M::attach(first.outbound);
    M::fault=M::Fault::unavailable;
    first.prepareToPlay(48000,512);
    first.running=true;first.timerCallback();first.running=false;
    first.recording=true;first.timerCallback();first.recording=false;
    first.setNonRealtime(true);first.timerCallback();first.setNonRealtime(false);
    first.loading=true;first.timerCallback();first.loading=false;
    if(first.inbox.active()||first.automatic.portsChecked)return fail("Setup in unsafe host state");
    first.timerCallback();
    if(!first.inbox.active()||!first.automatic.waiting||!first.status.contains("MIDI unavailable"))
        return fail("Auto reception without MIDI");
    M::fault=M::Fault::none;
    {
        Bridge second(&prefs);
        M::attach(second.outbound);
        second.timerCallback();
        if(second.automatic.counted)return fail("Auto receive before audio settings");
        second.prepareToPlay(48000,512);
        second.timerCallback();
        first.timerCallback();
        if(first.inbox.active()||second.inbox.active()||prefs.candidates!=2)return fail("Ambiguous auto reception");
        PanelFixture view(second);
        if(!view.draw()||!view.invoke("Receive FL"))return fail("Manual target");
        first.timerCallback();second.timerCallback();
        if(!second.inbox.active()||first.inbox.active())return fail("Keep explicit target");
        second.toggleReceive();
        second.timerCallback();first.timerCallback();
        if(!first.inbox.active()||second.inbox.active())return fail("Cancel explicit target");
        second.invalidState=true;second.automatic.cancelled=false;second.timerCallback();
        if(second.automatic.counted)return fail("Invalid document selected");
    }
    PanelFixture view(first);
    auto* button=view.find("Auto FL");
    if(!button||!button->getToggleState())return fail("Missing Auto FL");
    button->setToggleState(false,dontSendNotification);
    view.invoke("Auto FL");
    if(prefs.enabled||automatic(user)||first.inbox.active())return fail("Auto FL opt out");
    first.toggleReceive();first.timerCallback();
    if(!first.inbox.active())return fail("Manual reception with Auto FL off");
    first.toggleReceive();
    first.setAutoFL(true);first.timerCallback();
    if(!first.inbox.active())return fail("Re-enable automatic reception");
    first.toggleReceive();first.timerCallback();
    if(first.inbox.active())return fail("Resurrected cancelled receiver");
    ValueTree empty("Virgil2");
    empty.setProperty("editor","Vovious",nullptr);
    empty.setProperty("autoFL",false,nullptr);
    MemoryOutputStream data;empty.writeToStream(data);
    first.setStateInformation(data.getData(),int(data.getDataSize()));
    first.timerCallback();first.timerCallback();
    if(!first.inbox.active()||!prefs.enabled)return fail("FLP changed global setting");
    first.setAutoFL(false);
    Bridge other;
    other.setAutoFL(true);
    if(!other.status.contains("Could not save"))return fail("Unsupported host");
    FLPreferences invalid(nullptr);
    Bridge locked(&invalid);
    locked.setAutoFL(true);
    if(invalid.enabled||!locked.status.contains("Could not save"))return fail("Failed preference write");
    std::unique_ptr<AudioProcessor> generic(createPluginFilter());
    if(static_cast<Bridge*>(generic.get())->automatic.enabled())return fail("Foreign host opt-in");
    puts("PASS  isolated FL tools, embedded MIDI script, preferences, cancellation and ambiguous inserts");
    return 0;
}
}
