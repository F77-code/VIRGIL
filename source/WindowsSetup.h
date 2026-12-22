#pragma once
#include <windows.h>
#include <wincrypt.h>
#include <tlhelp32.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <iterator>

namespace virgil::setup {
inline constexpr wchar_t preferenceKey[]=LR"(Software\Virgil Audio\VIRGIL)";
inline bool automatic(HKEY user){
    DWORD on=0,n=sizeof(on);
    return RegGetValueW(user,preferenceKey,L"AutoFL",RRF_RT_REG_DWORD,nullptr,&on,&n)==ERROR_SUCCESS&&on==1;
}
inline bool save(HKEY user,bool on){
    const DWORD value=on?1:0;
    return RegSetKeyValueW(user,preferenceKey,L"AutoFL",REG_DWORD,&value,sizeof(value))==ERROR_SUCCESS;
}

// Only the standalone setup may edit FL settings, with FL closed.
// This is an observed FL 26 layout. Fail closed on missing or unfamiliar fields.
inline constexpr wchar_t flKey[]=LR"(Software\Image-Line\FL Studio 26)";
inline constexpr wchar_t toolsKey[]=LR"(Software\Image-Line\Shared\FL Studio tools)";
inline constexpr wchar_t inputKey[]=LR"(Software\Image-Line\FL Studio 26\Devices\MIDI input\VIRGIL FL)";
inline std::wstring row(int i){return std::wstring(toolsKey)+L"\\"+std::to_wstring(i);}
struct Fields {
    HKEY key;
    decltype(&RegSetValueExW) write=RegSetValueExW;
    bool get(PCWSTR field,std::wstring& value,PCWSTR sub=nullptr)const{
        wchar_t data[1024]{};
        DWORD n=sizeof(data);
        if(RegGetValueW(key,sub,field,RRF_RT_REG_SZ,nullptr,data,&n)!=ERROR_SUCCESS)return false;
        value=data;
        return n==(value.size()+1)*sizeof(wchar_t);
    }
    bool put(PCWSTR field,PCWSTR value)const{
        return write(key,field,0,REG_SZ,reinterpret_cast<const BYTE*>(value),
                     DWORD((wcslen(value)+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
    }
};

inline bool configureInput(const Fields& input){
    std::wstring type,script,enabled,port,id;
    if(!input.get(L"Type",type)||!input.get(L"ScriptFolder",script)||!input.get(L"Enabled",enabled)||
       !input.get(L"Port",port)||!input.get(L"IDString",id))return false;
    if(port!=L"-1"||id!=L"-"||(enabled!=L"0"&&enabled!=L"1"))return false;
    constexpr auto name=L"VIRGIL Transport";
    if(type==L"-3"&&script==name)return enabled==L"1"||input.put(L"Enabled",L"1");
    // FL owns discovery and connection counters. Upgrade only its generic mapping.
    if(type!=L"0"||!script.empty())return false;
    if(!input.put(L"ScriptFolder",name))return false;
    if(input.put(L"Type",L"-3")){
        if(enabled==L"1"||input.put(L"Enabled",L"1"))return true;
        input.put(L"Type",type.c_str());
    }
    input.put(L"ScriptFolder",script.c_str());
    return false;
}
inline bool bindController(HKEY user,decltype(&RegSetValueExW) write=RegSetValueExW){
    HKEY key=nullptr;
    if(RegOpenKeyExW(user,inputKey,0,KEY_QUERY_VALUE|KEY_SET_VALUE,&key)!=ERROR_SUCCESS)return false;
    const bool ready=configureInput({key,write});
    RegCloseKey(key);
    return ready;
}
struct Entry {
    std::wstring name,file,params;
    bool empty()const{return name.empty()&&file.empty()&&params==L"0";}
    bool read(HKEY user,const std::wstring& key){
        Fields fields{user};
        return fields.get(L"Name",name,key.c_str())&&fields.get(L"FileName",file,key.c_str())&&
               fields.get(L"Params",params,key.c_str());
    }
};
enum class Menu { installed, present, conflict, unavailable };
inline bool fillEmpty(HKEY key,const std::wstring& path,decltype(&RegSetValueExW) write=RegSetValueExW){
    Entry check;
    if(!check.read(key,L"")||!check.empty())return false;
    Fields fields{key,write};
    if(!fields.put(L"Name",L"VIRGIL"))return false;
    if(fields.put(L"Params",L"2")){
        if(fields.put(L"FileName",path.c_str()))return true;
        fields.put(L"Params",L"0");
    }
    fields.put(L"Name",L"");
    return false;
}
inline Menu registerMenu(HKEY user,const std::wstring& path){
    HKEY version=nullptr;
    if(RegOpenKeyExW(user,flKey,0,KEY_READ,&version)!=ERROR_SUCCESS)return Menu::unavailable;
    RegCloseKey(version);
    int slot=-1;
    for(int i=0;i<8;i++){
        Entry item;
        if(!item.read(user,row(i)))return Menu::unavailable;
        auto same=_wcsicmp(item.file.c_str(),path.c_str())==0;
        if(same||_wcsicmp(item.name.c_str(),L"VIRGIL")==0)
            return same&&item.params==L"2"?Menu::present:Menu::conflict;
        if(slot<0&&item.empty())slot=i;
    }
    if(slot<0)return Menu::unavailable;
    HKEY key=nullptr;
    if(RegOpenKeyExW(user,row(slot).c_str(),0,KEY_QUERY_VALUE|KEY_SET_VALUE,&key)!=ERROR_SUCCESS)
        return Menu::unavailable;
    // Check again under the write handle and publish the executable path last.
    const bool installed=fillEmpty(key,path);
    RegCloseKey(key);
    return installed?Menu::installed:Menu::unavailable;
}

inline bool isFL(PCWSTR name){return !_wcsicmp(name,L"FL64.exe")||!_wcsicmp(name,L"FL.exe");}
inline bool flRunning(){
    auto snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE)return true;
    PROCESSENTRY32W e{};
    e.dwSize=sizeof(e);
    bool busy=true;
    for(auto ok=Process32FirstW(snapshot,&e);ok;ok=Process32NextW(snapshot,&e)){
        busy=isFL(e.szExeFile);
        if(busy)break;
    }
    CloseHandle(snapshot);
    return busy;
}

// Install only the embedded controller, never execute anything from the project.
inline std::string_view controller(HMODULE module,int id=101){
    auto r=FindResourceW(module,MAKEINTRESOURCEW(id),MAKEINTRESOURCEW(10));
    if(!r)return {};
    const auto data=static_cast<const char*>(LockResource(LoadResource(module,r)));
    if(!data)return {};
    return {data,SizeofResource(module,r)};
}
inline bool previousController(std::string_view bytes){
    // Exact SHA-256 of the unmodified controller shipped with 0.9.0–0.10.0.
    constexpr BYTE previous[]{0xdb,0x00,0x0f,0xd0,0x01,0xaa,0xd4,0x95,0x2e,0xbf,0x9f,0x1a,0x81,0x27,0xd8,0x65,
                              0x68,0x01,0x03,0xf1,0x57,0x2d,0xe6,0x15,0x64,0x30,0x61,0xf2,0x90,0xec,0x98,0xca};
    BYTE hash[32]{};
    DWORD size=sizeof hash;
    return CryptHashCertificate2(L"SHA256",0,nullptr,reinterpret_cast<const BYTE*>(bytes.data()),
                                 DWORD(bytes.size()),hash,&size)&&!memcmp(hash,previous,sizeof hash);
}
inline bool installController(const std::filesystem::path& settings,std::string_view bytes,decltype(&WriteFile) write=WriteFile){
    namespace fs=std::filesystem;
    std::error_code ec;
    if(bytes.empty()||!fs::is_directory(settings,ec))return false;
    const auto dir=settings/L"Hardware"/L"VIRGIL";
    fs::create_directories(dir,ec);
    if(ec)return false;
    const auto file=dir/L"device_VIRGIL.py";
    const bool replacing=fs::exists(file,ec);
    if(replacing){
        if(fs::file_size(file,ec)>128*1024)return false;
        std::ifstream input(file,std::ios::binary);
        const std::string current(std::istreambuf_iterator<char>(input),{});
        if(current==bytes)return true;
        if(!previousController(current))return false;
    }
    const auto next=replacing?dir/L"VIRGIL-update.tmp":file;
    const auto handle=CreateFileW(next.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(handle==INVALID_HANDLE_VALUE)return false;
    DWORD written=0;
    const bool ok=write(handle,bytes.data(),DWORD(bytes.size()),&written,nullptr)&&written==bytes.size();
    CloseHandle(handle);
    if(ok&&(!replacing||MoveFileExW(next.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)))return true;
    DeleteFileW(next.c_str());
    return false;
}
}
