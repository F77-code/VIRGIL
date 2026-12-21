#pragma once
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>

namespace virgil::flimport {
// One opt-in, single-use destination per host process. The sender must be
// launched by that host. Never guess based on a window title or foreground PID.
inline DWORD parentProcess(DWORD process=GetCurrentProcessId()){
    const auto processes=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(processes==INVALID_HANDLE_VALUE)return 0;
    PROCESSENTRY32W entry{};
    entry.dwSize=sizeof(entry);
    DWORD result=0;
    for(BOOL ok=Process32FirstW(processes,&entry);ok;ok=Process32NextW(processes,&entry)){
        if(entry.th32ProcessID==process){
            result=entry.th32ParentProcessID;
            break;
        }
    }
    CloseHandle(processes);
    return result;
}

inline std::wstring name(DWORD host){
    return L"Local\\VIRGIL.File.v1."+std::to_wstring(host);
}

struct Slot {
    enum : LONG { empty=0, writing, ready };
    LONG state;
    static constexpr size_t capacity=32768;
    wchar_t path[capacity];
};

// The receiver keeps the named handle alive while waiting for a sender.
class Mapping {
    HANDLE mapping=nullptr;
protected:
    Slot* slot=nullptr;
    bool attach(HANDLE handle){
        if(!handle)return false;
        slot=static_cast<Slot*>(MapViewOfFile(handle,FILE_MAP_WRITE,0,0,sizeof(Slot)));
        mapping=handle;
        if(!slot)close();
        return slot!=nullptr;
    }
public:
    Mapping()=default;
    Mapping(const Mapping&)=delete;
    Mapping& operator=(const Mapping&)=delete;
    ~Mapping(){close();}
    void close(){
        if(slot)UnmapViewOfFile(slot);
        if(mapping)CloseHandle(mapping);
        slot=nullptr;
        mapping=nullptr;
    }
    bool active()const{return slot!=nullptr;}
};

class Receiver final : public Mapping {
public:
    bool arm(){
        if(active())return true;
        const auto handle=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Slot),
                                             name(GetCurrentProcessId()).c_str());
        if(handle&&GetLastError()==ERROR_ALREADY_EXISTS){
            CloseHandle(handle);
            return false;
        }
        return attach(handle);
    }
    // Called only on the message thread. Copy a bounded snapshot before
    // parsing, even if another local process has changed the mapped memory.
    bool take(std::wstring& path){
        if(!slot||InterlockedCompareExchange(&slot->state,Slot::ready,Slot::ready)!=Slot::ready)return false;
        path.assign(slot->path,std::size(slot->path));
        close();
        path.resize(std::min(path.find(L'\0'),path.size()));
        return true;
    }
};

inline bool localDrive(UINT type){return type==DRIVE_FIXED||type==DRIVE_REMOVABLE;}

inline bool supported(std::wstring_view path){
    if(path.size()<8||path.size()>=Slot::capacity||path.substr(1,2)!=L":\\"
       ||path.find_first_of(L":\r\n\"<>|*?",2)!=path.npos||path.find(L'\0')!=path.npos)return false;
    const auto ext=path.substr(path.size()-4);
    if(_wcsnicmp(ext.data(),L".wav",4)&&_wcsnicmp(ext.data(),L".ogg",4))return false;
    const wchar_t root[]{path[0],L':',L'\\',0};
    return localDrive(GetDriveTypeW(root));
}

enum class Result { sent, missing, busy, invalid };
class Sender final : private Mapping {
public:
    static Result command(const wchar_t* line){
        int count=0;
        auto** args=CommandLineToArgvW(line,&count);
        const auto result=args&&count==2?send(parentProcess(),args[1]):Result::invalid;
        LocalFree(args);
        return result;
    }
    static Result send(DWORD host,std::wstring_view path){
        if(!supported(path))return Result::invalid;
        Sender sender;
        if(!host||!sender.attach(OpenFileMappingW(FILE_MAP_WRITE,FALSE,name(host).c_str())))return Result::missing;
        auto& dst=*sender.slot;
        if(InterlockedCompareExchange(&dst.state,Slot::writing,Slot::empty)!=Slot::empty)return Result::busy;
        std::copy(path.begin(),path.end(),dst.path);
        dst.path[path.size()]=0;
        InterlockedExchange(&dst.state,Slot::ready);
        return Result::sent;
    }
};
}
