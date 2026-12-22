#pragma once
#include "DropPad.h"
#include <shlobj.h>

namespace virgil::project {
// The common dialog updates these per-user records before FL updates its own
// recent files. Their layout is observed on Windows 11, not a stable API.
// Read only the first entry. Never open a project or resolve a shortcut.
inline constexpr auto filesKey=LR"(Software\Microsoft\Windows\CurrentVersion\Explorer\ComDlg32\OpenSavePidlMRU\flp)";
inline constexpr auto foldersKey=LR"(Software\Microsoft\Windows\CurrentVersion\Explorer\ComDlg32\LastVisitedPidlMRU)";

inline uint64_t ticks(FILETIME time){
    return (uint64_t(time.dwHighDateTime)<<32)|time.dwLowDateTime;
}
inline uint64_t processStart(){
    FILETIME created{},exited{},kernel{},user{};
    GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user);
    return ticks(created);
}
inline uint64_t changed(HKEY key){
    FILETIME time{};
    RegQueryInfoKeyW(key,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,&time);
    return ticks(time);
}

// SHGetPathFromIDListEx takes no buffer length for the input list. Validate
// each little-endian item length, including the final zero, before decoding.
inline bool validList(const BYTE* data,size_t n){
    while(n>=2){
        const auto size=size_t(data[0])+(size_t(data[1])<<8);
        if(!size)return n==2;
        if(size<3||size>n)return false;
        data+=size;n-=size;
    }
    return false;
}
struct DialogEntry {
    File path;
    uint64_t stamp=0;
};
inline DialogEntry latest(HKEY user,bool folder){
    HKEY key=nullptr;
    if(RegOpenKeyExW(user,folder?foldersKey:filesKey,0,KEY_QUERY_VALUE,&key)!=ERROR_SUCCESS)return {};
    struct Close {HKEY key;~Close(){RegCloseKey(key);}} close{key};
    const auto stamp=changed(key);
    DWORD order[128]{},bytes=sizeof order;
    if(RegGetValueW(key,nullptr,L"MRUListEx",RRF_RT_REG_BINARY,nullptr,order,&bytes)||
       bytes<8||bytes%4||order[bytes/4-1]!=MAXDWORD||order[0]==MAXDWORD)return {};
    const auto field=std::to_wstring(order[0]);
    std::vector<BYTE> buffer(65536);
    bytes=DWORD(buffer.size());
    if(RegGetValueW(key,nullptr,field.c_str(),RRF_RT_REG_BINARY,nullptr,buffer.data(),&bytes)||
       stamp!=changed(key))return {};
    const BYTE* data=buffer.data();
    if(folder){
        constexpr wchar_t host[]=L"FL64.exe";
        if(bytes<sizeof host||_wcsnicmp(reinterpret_cast<const wchar_t*>(data),host,std::size(host)))return {};
        data+=sizeof host;bytes-=sizeof host;
    }
    if(!validList(data,bytes))return {};
    wchar_t result[32768]{};
    if(!SHGetPathFromIDListEx(reinterpret_cast<PCIDLIST_ABSOLUTE>(data),result,
                              DWORD(std::size(result)),GPFIDL_DEFAULT))return {};
    const auto path=ClipTarget::localPath(String(result));
    if(path.isEmpty())return {};
    return {File(path),stamp};
}
inline File recentFolder(){
    PWSTR path=nullptr;
    if(FAILED(SHGetKnownFolderPath(FOLDERID_Recent,KF_FLAG_DONT_VERIFY,nullptr,&path)))return {};
    const auto local=ClipTarget::localPath(String(path));
    CoTaskMemFree(path);
    return local.isEmpty()?File():File(local);
}
inline uint64_t recentStamp(const File& recent,const String& name){
    if(recent==File())return 0;
    WIN32_FILE_ATTRIBUTE_DATA attrs{};
    const auto link=recent.getChildFile(name+".lnk");
    if(!GetFileAttributesExW(link.getFullPathName().toWideCharPointer(),GetFileExInfoStandard,&attrs)||
       (attrs.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))return 0;
    return ticks(attrs.ftLastWriteTime);
}

struct DialogSelection {
    // When the user opens a WAV afterwards, the last folder can change.
    // Keep an observed match only while the same FLP entry remains current.
    DialogEntry confirmed;
    File match(const String& name,const DialogEntry& file,const DialogEntry& folder,
               uint64_t start,const File& recent){
        if(!name.isEmpty()&&file.path.getFileName().equalsIgnoreCase(name)&&file.stamp&&start){
            if(confirmed.path==file.path&&confirmed.stamp==file.stamp)return confirmed.path;
            if(folder.path==file.path.getParentDirectory()&&folder.stamp>=start){
                const auto simultaneous=[&](uint64_t stamp){
                    constexpr uint64_t twoSeconds=20000000; // 100 ns units
                    return stamp>=start&&std::max(stamp,folder.stamp)-std::min(stamp,folder.stamp)<=twoSeconds;
                };
                // Opening the same FLP twice may leave its MRU timestamp
                // unchanged. Only the time of the matching link is needed.
                if(simultaneous(file.stamp)||simultaneous(recentStamp(recent,name))){
                    confirmed=file;
                    return file.path;
                }
            }
        }
        confirmed={};
        return {};
    }
};
}
