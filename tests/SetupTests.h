#pragma once
#include "WindowsDeployment.h"

namespace virgil {
struct SetupFault {
    static inline int after=0;
    static inline int deferred=0;
    static BOOL WINAPI move(PCWSTR a,PCWSTR b){return after--!=0&&MoveFileW(a,b);}
    static BOOL WINAPI failFlush(HANDLE){return FALSE;}
    static BOOL WINAPI failStage(PCWSTR,LPSECURITY_ATTRIBUTES){return FALSE;}
    static BOOL WINAPI locked(PCWSTR){return FALSE;}
    static BOOL WINAPI defer(PCWSTR,PCWSTR dst,DWORD flags){
        if(!dst&&flags==MOVEFILE_DELAY_UNTIL_REBOOT)++deferred;
        return TRUE;
    }
    static BOOL WINAPI corrupt(HANDLE file,LPCVOID,DWORD size,LPDWORD count,LPOVERLAPPED ov){
        std::string bad(size,'!');
        return WriteFile(file,bad.data(),size,count,ov);
    }
};
inline int setupTests(){
    using namespace setup;
    TemporaryFile root(".install");
    auto folder=root.getFile();
    if(folder.createDirectory().failed())return fail("Setup fixture");
    struct Cleanup{File path;~Cleanup(){path.deleteRecursively();}} cleanup{folder};
    const fs::path dir(folder.getFullPathName().toWideCharPointer());
    Locations paths{dir/L"Program Files"/L"VIRGIL",dir/L"Common Files"/L"VST3"};
    TestProfile test;
    auto user=test.root;
    if(!user)return fail("Installer profile");
    Profile profile{user,settingsFolder(user,dir),paths.helper(),"MIDI"};
    if(profile.install(true).complete()||profile.settings!=dir/L"Image-Line"/L"FL Studio"/L"Settings")
        return fail("No FL settings");
    if(!test.write(pathsKey,L"Shared data",L"\\\\server\\share")||!settingsFolder(user,dir).empty()||
       !test.write(pathsKey,L"Shared data",L"relative")||!settingsFolder(user,dir).empty()||
       !test.write(pathsKey,L"Shared data",L"")||settingsFolder(user,dir)!=profile.settings||
       !test.write(pathsKey,L"Shared data",(dir/L"Music").c_str())||
       settingsFolder(user,dir)!=dir/L"Music"/L"FL Studio"/L"Settings"||
       !test.write(flKey,L"Test",L"1"))return fail("Custom FL folder");
    auto get=[&](PCWSTR name,PCWSTR value){
        std::wstring found;
        return Fields{user}.get(name,found,inputKey)&&found==value;
    };
    for(int i=0;i<5;i++){
        TestProfile::writesBeforeFault=i;
        if(createEntry(user,inputKey,newInput,TestProfile::failWrite)||!missingKey(user,inputKey))
            return fail("Partial MIDI provisioning");
    }
    for(int i=0;i<3;i++){
        TestProfile::writesBeforeFault=i;
        if(createEntry(user,row(0).c_str(),emptyTool,TestProfile::failWrite))return fail("Partial menu provisioning");
    }
    if(createEntry(nullptr,inputKey,newInput))return fail("Missing profile handle");
    profile.write=TestProfile::failWrite;
    TestProfile::writesBeforeFault=0;
    if(profile.installMenu())return fail("Could not initialize menu");
    TestProfile::writesBeforeFault=0;
    if(profile.installInput())return fail("Could not initialize MIDI");
    profile.write=RegSetValueExW;
    auto local=profile.install(false);
    if(local.complete()||!local.menu||!local.script||!local.enabled||local.input||!missingKey(user,inputKey))
        return fail("Offline installation without MIDI");
    if(!profile.install(true).complete()||!profile.install(true).complete()||
       createEntry(user,inputKey,newInput)||!get(L"Type",L"-3")||!get(L"Enabled",L"1")||
       !get(L"ScriptFolder",L"VIRGIL Transport")||!matches(scriptFile(profile.settings),"MIDI"))
        return fail("First installation and repair");
    Entry entry;
    if(!entry.read(user,row(0))||entry.file!=paths.helper().native()||!entry.read(user,row(1))||!entry.empty())
        return fail("Duplicate installation");
    profile.remove();
    if(!entry.read(user,row(0))||!entry.empty()||!get(L"Type",L"0")||!get(L"Enabled",L"0")||
       automatic(user)||fs::exists(scriptFile(profile.settings))||profile.flags())return fail("Uninstall configuration");
    // Previously enabled or customized entries must survive install and removal.
    if(!save(user,false)||!test.tool(0,L"Other",L"C:\\other.exe",L"2")||
       !installController(profile.settings,"MIDI")||!profile.install(true).complete()||
       !test.tool(1,L"Replacement",L"C:\\replacement.exe",L"1")||!test.write(inputKey,L"ScriptFolder",L"Other"))
        return fail("Existing profile upgrade");
    profile.remove();
    if(automatic(user)||!get(L"ScriptFolder",L"Other")||!entry.read(user,row(1))||entry.name!=L"Replacement"||
       !matches(scriptFile(profile.settings),"MIDI")||profile.install(true).complete())return fail("Preserve customized profile");
    if(!test.write(inputKey,L"ScriptFolder",L"VIRGIL Transport")||!test.write(inputKey,L"Enabled",L"0")||
       !profile.install(true).complete()||!test.write(inputKey,L"Type",L"99")||!save(user,false))
        return fail("Re-enable existing input");
    profile.remove();
    if(!get(L"Type",L"99")||automatic(user))return fail("Input changed after installation");
    profile.script="Different";
    if(profile.install(true).complete())return fail("Customized MIDI script");
    profile.settings.clear();
    if(profile.install(true).complete())return fail("Settings missing");
    profile.remove();
    profile.settings=dir/L"Alt";
    if(!test.write(inputKey,L"Type",L"0")||!test.write(inputKey,L"ScriptFolder",L"")||
       !test.write(inputKey,L"Enabled",L"1")||!profile.install(true).complete())
        return fail("Generic to VIRGIL controller");
    std::ofstream(scriptFile(profile.settings),std::ios::binary)<<"new";
    profile.remove();
    if(!get(L"Enabled",L"1")||!get(L"Type",L"0")||!matches(scriptFile(profile.settings),"new"))
        return fail("Preserve edited script");
    for(int i=0;i<8;i++)test.tool(i,L"Other",L"C:\\other.exe",L"1");
    if(profile.install(true).complete())return fail("No room for menu");
    profile.remove();
    {
        TestProfile altered;
        auto h=altered.root;
        Profile current{h,dir/L"Moved",paths.helper(),"MIDI"};
        if(!h||!altered.write(flKey,L"Test",L"1")||!altered.write(preferenceKey,L"AutoFL",L"invalid")||
           current.install(true).complete())return fail("Unknown Auto FL type");
        DWORD unexpected=9;
        if(RegSetKeyValueW(h,preferenceKey,L"AutoFL",REG_DWORD,&unexpected,sizeof(unexpected))||
           current.install(true).complete()||!save(h,true))return fail("Unknown Auto FL value");
        if(!altered.tool(0,L"VIRGIL",paths.helper().c_str(),L"0")||
           !altered.tool(1,L"VIRGIL",L"C:\\Custom\\VIRGIL.exe",L"2")||
           RegDeleteKeyW(h,row(2).c_str())||RegDeleteKeyW(h,inputKey))
            return fail("Edited setup fixture");
        current.settings.clear();
        current.remove();
        if(!entry.read(h,row(0))||entry.params!=L"0"||!entry.read(h,row(1))||
           entry.file!=L"C:\\Custom\\VIRGIL.exe"||!automatic(h))return fail("Edited menu preserved");
        current.settings=dir/L"Occupied";
        if(!writeNew(current.settings,"not a folder")||current.install(true).script)
            return fail("Blocked settings directory");
        current.remove();
        if(!createEntry(h,inputKey,newInput)||!altered.write(inputKey,L"Enabled",L"0")||
           !current.installInput())return fail("Disabled controller");
        current.remove();
        if(!current.installInput()||!altered.write(inputKey,L"Enabled",L"0"))return fail("Changed controller");
        current.remove();
    }
    Deployment deploy{paths,{{{paths.plugin(),"plugin"},{paths.helper(),"sender"},{paths.maintenance(),"setup"},
                              {paths.home/L"Help.txt","help"},{paths.home/L"LICENSE","license"}}}};
    bool commit=true;
    auto finish=+[](void* context){return *static_cast<bool*>(context);};
    auto apply=[&](bool remove=false,bool managed=false){return deploy.apply(remove,managed,finish,&commit);};
    deploy.createStage=SetupFault::failStage;
    if(apply())return fail("Staging denied");
    deploy.createStage=CreateDirectoryW;
    for(auto write:{TestProfile::fullDisk,TestProfile::shortWrite,SetupFault::corrupt}){
        deploy.write=write;
        if(apply()||fs::exists(paths.plugin()))return fail("Incomplete staged file");
    }
    deploy.write=WriteFile;
    if(writeNew(paths.plugin(),"test",WriteFile,SetupFault::failFlush)||fs::exists(paths.plugin()))
        return fail("Flush failed");
    const auto probe=dir/L"busy";
    if(!writeNew(probe,"test")||matches(probe,"XXXX"))return fail("Same size changed file");
    HANDLE lock=CreateFileW(probe.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(lock==INVALID_HANDLE_VALUE)return fail("Lock fixture");
    auto readable=matches(probe,"test");
    CloseHandle(lock);
    if(readable||plain(dir/L"invalid?name",false))return fail("Locked or invalid target");
    if(!apply()||!apply(false,true)||!matches(paths.plugin(),"plugin")||!matches(paths.helper(),"sender"))
        return fail("Machine installation");
    fs::remove(paths.plugin());
    if(!apply(false,true)||!matches(paths.plugin(),"plugin"))return fail("Repair missing plugin");
    std::ofstream(paths.plugin())<<"changed";
    if(apply(true,true)||!matches(paths.plugin(),"changed"))return fail("Remove modified plugin");
    fs::remove(paths.plugin());
    if(!apply(true,true)||fs::exists(paths.helper()))return fail("Uninstall with missing plugin");
    fs::create_directories(paths.home);
    if(!writeNew(paths.plugin(),"old")||writeNew(paths.plugin(),"overwrite")||
       !writeNew(paths.helper(),"old helper"))return fail("Preserve files");
    for(int i=0;i<7;++i){
        SetupFault::after=i;
        if(deploy.apply(false,false,finish,&commit,SetupFault::move)||!matches(paths.plugin(),"old")||
           !matches(paths.helper(),"old helper")||fs::exists(paths.maintenance()))return fail("Partial install rollback");
    }
    commit=false;
    if(apply()||!matches(paths.plugin(),"old"))return fail("Registration rollback");
    commit=true;
    if(!apply()||apply()||!matches(deploy.backup()/L"VIRGIL.vst3","old"))return fail("Keep first backup");
    deploy.files[0].bytes="new plugin";
    if(!apply(false,true)||!matches(paths.plugin(),"new plugin"))return fail("Installer update");
    commit=false;
    if(apply(true,true)||!matches(paths.plugin(),"new plugin"))return fail("Removal rollback");
    commit=true;
    if(!apply(true,true)||!matches(paths.plugin(),"old")||!matches(paths.helper(),"old helper"))
        return fail("Restore previous version");
    deploy.files[0].bytes={};
    if(apply())return fail("Empty resource");
    deploy.files[0].bytes="plugin";
    fs::create_directories(paths.maintenance());
    if(apply())return fail("Directory instead of file");
    fs::remove(paths.maintenance());
    if(!writeNew(deploy.backup(),"conflict")||apply())return fail("Unknown backup");
    fs::remove(deploy.backup());
    fs::create_directories(deploy.backup()/L"VIRGIL.vst3");
    if(apply())return fail("Directory in backup");
    deploy.locations.vst=paths.helper();
    if(apply())return fail("Invalid common files folder");
    deploy.locations.home=paths.plugin();
    if(apply())return fail("Invalid program folder");
    deploy.locations.home=probe/L"subfolder";
    if(apply())return fail("Blocked folder creation");
    deploy.locations=paths;
    deploy.locations.home=probe/L"subfolder";
    if(apply())return fail("Blocked parent");
    deploy.locations=paths;
    deploy.retire=SetupFault::locked;
    deploy.defer=SetupFault::defer;
    SetupFault::deferred=0;
    // Keep real Windows pending-removal settings out of the test process.
    fs::remove_all(deploy.backup());
    if(!apply()||!apply(true,true)||SetupFault::deferred!=6)return fail("Retire running maintenance program");
    puts("PASS  installer clean profile, MIDI, custom paths, repair, rollback and removal");
    return 0;
}
}
