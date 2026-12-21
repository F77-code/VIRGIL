#pragma once
#include "WindowsSetup.h"

namespace virgil::setup {
namespace fs=std::filesystem;
inline constexpr wchar_t pathsKey[]=LR"(Software\Image-Line\Shared\Paths)";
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
inline bool emptyTool(const Fields& f){
    return f.put(L"Name",L"")&&f.put(L"FileName",L"")&&f.put(L"Params",L"0");
}
inline bool matches(const fs::path& path,std::string_view bytes){
    std::error_code ec;
    if(fs::file_size(path,ec)!=bytes.size())return false;
    std::ifstream in(path,std::ios::binary);
    return in&&std::string(std::istreambuf_iterator<char>(in),{})==bytes;
}
struct Report {
    bool menu=false,script=false,ports=false,input=false,enabled=false;
    bool complete()const{return menu&&script&&ports&&input&&enabled;}
};

// A repair can add ownership but must not forget what existed before install.
struct Profile {
    HKEY user;
    fs::path settings,helper;
    std::string_view script;
    decltype(&RegSetValueExW) write=RegSetValueExW;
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
    bool installMenu()const{
        // A fresh FL profile can have no external tools at all.
        for(int i=0;i<8;i++){
            const auto key=row(i);
            if(missingKey(user,key.c_str())&&!createEntry(user,key.c_str(),emptyTool,write))return false;
        }
        auto result=registerMenu(user,helper.native());
        if(result==Menu::installed)return own(addedMenu);
        return result==Menu::present;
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
    void remove()const{
        const DWORD bits=flags();
        if(bits&addedMenu){
            for(int i=0;i<8;i++){
                Entry entry;
                auto path=row(i);
                if(!entry.read(user,path)||entry.name!=L"VIRGIL"||entry.params!=L"2"||
                   _wcsicmp(entry.file.c_str(),helper.c_str()))continue;
                HKEY key=nullptr;
                if(!RegOpenKeyExW(user,path.c_str(),0,KEY_SET_VALUE,&key)){
                    emptyTool({key});
                    RegCloseKey(key);
                }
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
        RegDeleteKeyValueW(user,preferenceKey,L"SetupFlags");
    }
};
}
