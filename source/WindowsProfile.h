#pragma once
#include "WindowsSetup.h"

namespace virgil::setup {
namespace fs=std::filesystem;
inline constexpr wchar_t pathsKey[]=LR"(Software\Image-Line\Shared\Paths)";
inline constexpr wchar_t priorMenuKey[]=LR"(Software\Virgil Audio\VIRGIL\MenuBeforeUpdate)";
inline bool knownFL(HKEY user){
    HKEY key=nullptr;
    if(RegOpenKeyExW(user,flKey,0,KEY_READ,&key)!=ERROR_SUCCESS)return false;
    RegCloseKey(key);
    return true;
}
inline fs::path settingsFolder(HKEY user,const fs::path& documents){
    std::wstring shared;
    fs::path root=documents/L"Image-Line";
    if(Fields{user}.get(L"Shared data",shared,pathsKey)&&!shared.empty())root=shared;
    if(!root.is_absolute()||root.root_name().native().size()!=2)return {};
    return (root/L"FL Studio"/L"Settings").lexically_normal();
}
inline fs::path scriptFile(const fs::path& folder){
    return folder/L"Hardware"/L"VIRGIL"/L"device_VIRGIL.py";
}
inline bool missingKey(HKEY user,PCWSTR path){
    HKEY key=nullptr;
    auto r=RegOpenKeyExW(user,path,0,KEY_READ,&key);
    if(key)RegCloseKey(key);
    return r==ERROR_FILE_NOT_FOUND;
}
// Initialize only an entirely new entry. Never "fix" a partial or unknown one.
template<class Fill>
bool createEntry(HKEY user,PCWSTR path,Fill fill,decltype(&RegSetValueExW) write=RegSetValueExW){
    HKEY key=nullptr;
    DWORD result=0;
    if(RegCreateKeyExW(user,path,0,nullptr,0,KEY_SET_VALUE,nullptr,&key,&result)!=ERROR_SUCCESS)return false;
    const bool created=result==REG_CREATED_NEW_KEY;
    const bool ok=created&&fill(Fields{key,write});
    RegCloseKey(key);
    if(created&&!ok)RegDeleteKeyW(user,path);
    return ok;
}
inline bool newInput(const Fields& f){
    return f.put(L"Port",L"-1")&&f.put(L"IDString",L"-")&&f.put(L"ScriptFolder",L"VIRGIL Transport")&&
           f.put(L"Type",L"-3")&&f.put(L"Enabled",L"1");
}
inline bool matches(const fs::path& path,std::string_view bytes){
    std::error_code ec;
    if(fs::file_size(path,ec)!=bytes.size())return false;
    std::ifstream in(path,std::ios::binary);
    return in&&std::string(std::istreambuf_iterator<char>(in),{})==bytes;
}
struct Report {
    Menu menu=Menu::unavailable;
    fs::path helper;
    bool script=false,ports=false,input=false,enabled=false;
    bool menuReady()const{return menu==Menu::installed||menu==Menu::present||menu==Menu::updated;}
    bool complete()const{return menuReady()&&script&&ports&&input&&enabled;}
};

// A repair can add ownership but must not forget what existed before install.
struct Profile {
    HKEY user;
    fs::path settings,helper;
    std::string_view script;
    decltype(&RegSetValueExW) write=RegSetValueExW;
    // Only the installer points at a fixed, deployed copy. Running a portable
    // helper interactively must not redirect an existing tool to itself.
    const Digest* previousHelper=nullptr;
    enum : DWORD { addedMenu=1,addedScript=2,addedInput=4,changedType=8,changedEnable=16,
                   addedAuto=32,changedAuto=64 };
    DWORD flags()const{
        DWORD value=0,n=sizeof(value);
        RegGetValueW(user,preferenceKey,L"SetupFlags",RRF_RT_REG_DWORD,nullptr,&value,&n);
        return value;
    }
    bool own(DWORD bits)const{
        const DWORD value=flags()|bits;
        return RegSetKeyValueW(user,preferenceKey,L"SetupFlags",REG_DWORD,&value,sizeof(value))==ERROR_SUCCESS;
    }
    bool priorMenu(MenuChange& saved)const{
        std::wstring slot;
        Fields fields{user};
        if(!fields.get(L"Slot",slot,priorMenuKey)||slot.size()!=1||slot[0]<L'0'||slot[0]>L'7'||
           !fields.get(L"FileName",saved.previous,priorMenuKey)||saved.previous.empty())return false;
        saved.slot=slot[0]-L'0';
        return true;
    }
    Menu installMenu()const{
        // A fresh FL profile can have no external tools at all.
        for(int i=0;i<8;i++){
            const auto key=row(i);
            if(missingKey(user,key.c_str())&&!createEntry(user,key.c_str(),emptyTool,write))return Menu::unavailable;
        }
        MenuChange change;
        auto result=registerMenu(user,helper.native(),&change,write);
        if(result==Menu::installed&&!own(addedMenu))return Menu::unavailable;
        if(change.slot<0||!previousHelper||!knownHelper(change.previous,*previousHelper))return result;
        // Keep the original value across repairs before publishing the new one.
        const bool created=createEntry(user,priorMenuKey,[&](const Fields& f){
            return f.put(L"Slot",std::to_wstring(change.slot).c_str())&&f.put(L"FileName",change.previous.c_str());
        },write);
        if(!created){
            // A previous attempt may already have saved this exact mapping.
            MenuChange saved;
            if(!priorMenu(saved)||saved.slot!=change.slot||saved.previous!=change.previous)return Menu::conflict;
        }
        if(updateTool(user,change.slot,change.previous,helper.c_str(),write)==ToolEdit::saved)return Menu::updated;
        if(created)RegDeleteKeyW(user,priorMenuKey);
        return Menu::conflict;
    }
    bool restoreMenu()const{
        MenuChange saved;
        if(!previousHelper||!priorMenu(saved))return false;
        // Never point FL at a missing or replaced executable on uninstall.
        auto prior=knownHelper(saved.previous,*previousHelper)?saved.previous.c_str():nullptr;
        if(updateTool(user,saved.slot,helper.native(),prior,write)==ToolEdit::failed)return false;
        return RegDeleteKeyW(user,priorMenuKey)==ERROR_SUCCESS;
    }
    bool installInput()const{
        if(missingKey(user,inputKey))return createEntry(user,inputKey,newInput,write)&&own(addedInput);
        std::wstring type,enabled;
        Fields fields{user};
        fields.get(L"Type",type,inputKey);
        fields.get(L"Enabled",enabled,inputKey);
        if(!bindController(user,write))return false;
        DWORD bits=0;
        if(type==L"0")bits|=changedType;
        if(enabled==L"0")bits|=changedEnable;
        return own(bits);
    }
    Report install(bool ports)const{
        Report result;
        result.helper=helper;
        if(!knownFL(user))return result;
        result.menu=installMenu();
        std::error_code ec;
        if(!settings.empty()){
            const bool before=fs::exists(scriptFile(settings),ec);
            fs::create_directories(settings,ec);
            result.script=!ec&&installController(settings,script)&&(before||own(addedScript));
        }
        result.ports=ports;
        result.input=ports&&result.script&&installInput();
        DWORD on=0,n=sizeof(on);
        auto state=RegGetValueW(user,preferenceKey,L"AutoFL",RRF_RT_REG_DWORD,nullptr,&on,&n);
        if(state==ERROR_FILE_NOT_FOUND)result.enabled=own(addedAuto)&&save(user,true);
        else if(state==ERROR_SUCCESS){
            result.enabled=on==1||(on==0&&own(changedAuto)&&save(user,true));
        }
        return result;
    }
    bool remove()const{
        const DWORD bits=flags();
        bool menuDone=true;
        if(!missingKey(user,priorMenuKey))menuDone=restoreMenu();
        else if(bits&addedMenu){
            for(int i=0;i<8;i++){
                Entry entry;
                auto path=row(i);
                if(!entry.read(user,path)){
                    if(!missingKey(user,path.c_str()))menuDone=false;
                    continue;
                }
                if(entry.name!=L"VIRGIL"||entry.params!=L"2"||_wcsicmp(entry.file.c_str(),helper.c_str()))continue;
                if(updateTool(user,i,entry.file,nullptr,write)==ToolEdit::failed)menuDone=false;
                break;
            }
        }
        if(bits&(addedInput|changedType|changedEnable)){
            HKEY key=nullptr;
            if(!RegOpenKeyExW(user,inputKey,0,KEY_SET_VALUE|KEY_QUERY_VALUE,&key)){
                Fields f{key};
                std::wstring type,folder,enabled;
                f.get(L"Type",type);f.get(L"ScriptFolder",folder);f.get(L"Enabled",enabled);
                // Leave discovery counters, user port numbers and custom controllers alone.
                if(type==L"-3"&&folder==L"VIRGIL Transport"){
                    if((bits&(addedInput|changedEnable))&&enabled==L"1")f.put(L"Enabled",L"0");
                    if(bits&(addedInput|changedType)){
                        f.put(L"Type",L"0");
                        f.put(L"ScriptFolder",L"");
                    }
                }
                RegCloseKey(key);
            }
        }
        if((bits&addedScript)&&!settings.empty()&&matches(scriptFile(settings),script))
            DeleteFileW(scriptFile(settings).c_str());
        if(automatic(user)){
            if(bits&addedAuto)RegDeleteKeyValueW(user,preferenceKey,L"AutoFL");
            else if(bits&changedAuto)save(user,false);
        }
        if(!menuDone&&(bits&addedMenu)){
            const DWORD pending=addedMenu;
            RegSetKeyValueW(user,preferenceKey,L"SetupFlags",REG_DWORD,&pending,sizeof(pending));
        }else RegDeleteKeyValueW(user,preferenceKey,L"SetupFlags");
        return menuDone;
    }
};
}
