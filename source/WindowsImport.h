#pragma once
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include "WindowsMidiOutput.h"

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
// Lifetime markers distinguish an occupied instance from a missing effect.
// Neither a host nor another helper may accidentally start a second insertion.
struct Marker {
    HANDLE handle=nullptr;
    bool first=false;
    Marker(const wchar_t* kind,DWORD host){
        const auto key=std::wstring(L"Local\\VIRGIL.")+kind+L"."+std::to_wstring(host);
        handle=CreateEventW(nullptr,TRUE,FALSE,key.c_str());
        first=handle&&GetLastError()!=ERROR_ALREADY_EXISTS;
    }
    Marker(const Marker&)=delete;
    ~Marker(){if(handle)CloseHandle(handle);}
};

// Keep a zero-byte ticket alive only for the lifetime of the external tool's
// request. No audio path, preset or command is supplied through this file.
struct Ticket {
    HANDLE file=INVALID_HANDLE_VALUE;
    Ticket()=default;
    Ticket(const Ticket&)=delete;
    ~Ticket(){if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);}
    bool start(DWORD host,DWORD token){
        wchar_t temp[32768]{};
        const auto n=GetEnvironmentVariableW(L"TEMP",temp,DWORD(std::size(temp)));
        if(!n||n>=std::size(temp)||file!=INVALID_HANDLE_VALUE)return false;
        const auto path=std::wstring(temp)+L"\\VIRGIL-"+std::to_wstring(host)+L"-"+std::to_wstring(token)+L".request";
        file=CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,
                         CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
        return file!=INVALID_HANDLE_VALUE;
    }
};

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

enum class Result { sent, missing, busy, invalid, occupied, noMidi, timeout };
class Sender final : private Mapping {
public:
    using PreparePorts=bool(*)();
    static Result command(const wchar_t* line,PreparePorts prepare=nullptr){
        int count=0;
        auto** args=CommandLineToArgvW(line,&count);
        const auto host=parentProcess();
        auto result=args&&count==2?send(host,args[1]):Result::invalid;
        if(result==Result::missing&&prepare){
            WindowsMidiOutput wire;
            result=insert(host,args[1],wire,prepare);
        }
        LocalFree(args);
        return result;
    }
    // The helper may wait. FL's audio and UI threads must never wait for it.
    static Result insert(DWORD host,std::wstring_view path,WindowsMidiOutput& wire,
                         PreparePorts prepare=nullptr,int retries=160,decltype(&Sleep) wait=Sleep){
        if(!host||host>0x0fffffff||!supported(path))return Result::invalid;
        const auto attributes=GetFileAttributesW(std::wstring(path).c_str());
        if(attributes==INVALID_FILE_ATTRIBUTES||(attributes&FILE_ATTRIBUTE_DIRECTORY))return Result::invalid;
        Marker pending(L"Pending",host);
        if(!pending.first)return Result::busy;
        {Marker live(L"Active",host);if(!live.first)return Result::occupied;}
        // Loopback endpoints are transient. Recreate them only when a first
        // insertion needs them, never while delivering to an existing plugin.
        if(!wire.open()&&(!prepare||!prepare()||!wire.open()))return Result::noMidi;
        Ticket ticket;
        const DWORD token=(GetTickCount()^GetCurrentProcessId())&0x0fffffff;
        if(!ticket.start(host,token)||!wire.send({Action::insert,token},host))
            return Result::missing;
        // FL may attach its input after WinMM accepts the first packet. Reuse
        // the ticket so the controller handles the request at most once.
        constexpr int repeatAt[]{10,20,40,80,120}; // 0.5, 1, 2, 4 and 6 seconds
        auto next=std::begin(repeatAt);
        for(int i=0;i<retries;++i){
            wait(50);
            const auto result=send(host,path);
            if(result!=Result::missing)return result;
            if(next!=std::end(repeatAt)&&i+1==*next&&i+1<retries){
                ++next;
                // Once the plugin exists, only wait for its receiver. A failed
                // resend must not cancel an earlier packet still in flight.
                if(Marker(L"Active",host).first)wire.send({Action::insert,token},host);
                else next=std::end(repeatAt);
            }
        }
        return Result::timeout;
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
