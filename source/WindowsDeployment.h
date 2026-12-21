#pragma once
#include "WindowsProfile.h"
#include <array>

namespace virgil::setup {
// Fixed paths only. The elevated process never uses a destination from a
// command line, an FL project, HKCU or the unelevated bootstrapper.
struct Locations {
    fs::path home,vst;
    fs::path helper()const{return home/L"VIRGIL.exe";}
    fs::path maintenance()const{return home/L"VIRGIL-Setup.exe";}
    fs::path plugin()const{return vst/L"VIRGIL.vst3";}
};
struct Payload {
    fs::path target;
    std::string_view bytes;
};
using Package=std::array<Payload,5>;
inline bool plain(const fs::path& path,bool directory){
    const DWORD attr=GetFileAttributesW(path.c_str());
    if(attr==INVALID_FILE_ATTRIBUTES)return GetLastError()==ERROR_FILE_NOT_FOUND||GetLastError()==ERROR_PATH_NOT_FOUND;
    return !(attr&FILE_ATTRIBUTE_REPARSE_POINT)&&bool(attr&FILE_ATTRIBUTE_DIRECTORY)==directory;
}
inline bool writeNew(const fs::path& file,std::string_view bytes,decltype(&WriteFile) write=WriteFile,
                     decltype(&FlushFileBuffers) flush=FlushFileBuffers){
    HANDLE out=CreateFileW(file.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(out==INVALID_HANDLE_VALUE)return false;
    DWORD size=0;
    bool ok=write(out,bytes.data(),DWORD(bytes.size()),&size,nullptr)&&size==bytes.size()&&flush(out);
    CloseHandle(out);
    if(!ok||!matches(file,bytes)){
        DeleteFileW(file.c_str());
        return false;
    }
    return true;
}
struct Deployment {
    struct Change {
        fs::path target,prior,next;
        bool staged=false,displaced=false,published=false,original=false;
    };
    Locations locations;
    Package files;
    decltype(&WriteFile) write=WriteFile;
    decltype(&CreateDirectoryW) createStage=CreateDirectoryW;
    decltype(&DeleteFileW) retire=DeleteFileW;
    decltype(&MoveFileExW) defer=MoveFileExW;
    // Keep originals outside scanned VST3 folders, including on repair.
    fs::path backup()const{return locations.home/L"Previous";}
    bool apply(bool remove,bool managed,bool (*finish)(void*),void* context,
               decltype(&MoveFileW) move=MoveFileW){
        const auto& home=locations.home;
        const auto& vst=locations.vst;
        if(!plain(home,true)||!plain(vst,true)||!plain(backup(),true))return false;
        std::error_code ec;
        for(auto& dir:{home,vst,backup()}){
            fs::create_directories(dir,ec);
            if(ec)return false;
        }
        auto work=home/(L"Stage-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
        if(!createStage(work.c_str(),nullptr))return false;
        std::array<Change,5> plan;
        auto execute=[&]{
            for(size_t i=0;i<files.size();++i){
                auto& item=files[i];
                auto& step=plan[i];
                step.target=item.target;
                auto name=item.target.filename();
                const auto saved=backup()/name;
                if(item.bytes.empty()||!plain(item.target,false)||!plain(saved,false))return false;
                const bool present=fs::exists(item.target,ec);
                if(ec)return false;
                const bool same=present&&matches(item.target,item.bytes);
                if(remove){
                    // Refuse to delete a binary which someone replaced after setup.
                    if(present&&!same)return false;
                    if(fs::exists(saved,ec))step.next=saved;
                }else{
                    if(same&&managed)continue;
                    if(!managed&&fs::exists(saved,ec))return false;
                    step.next=work/(name.native()+L".new");
                    if(!writeNew(step.next,item.bytes,write))return false;
                    step.staged=true;
                }
                if(present){
                    step.original=!managed;
                    step.prior=step.original?saved:work/name;
                }
            }
            for(auto& step:plan){
                if(!step.prior.empty()){
                    if(!move(step.target.c_str(),step.prior.c_str()))return false;
                    step.displaced=true;
                }
                if(!step.next.empty()){
                    if(!move(step.next.c_str(),step.target.c_str()))return false;
                    step.published=true;
                }
            }
            return finish(context);
        };
        const bool ok=execute();
        for(auto it=plan.rbegin();it!=plan.rend();++it){
            if(!ok){
                if(it->published)MoveFileW(it->target.c_str(),it->next.c_str());
                if(it->displaced)MoveFileW(it->prior.c_str(),it->target.c_str());
                if(it->staged)DeleteFileW(it->next.c_str());
            }else if(it->displaced&&!it->original&&!retire(it->prior.c_str())){
                // The maintenance EXE can still be running from this directory.
                defer(it->prior.c_str(),nullptr,MOVEFILE_DELAY_UNTIL_REBOOT);
            }
        }
        if(!RemoveDirectoryW(work.c_str())&&ok)defer(work.c_str(),nullptr,MOVEFILE_DELAY_UNTIL_REBOOT);
        RemoveDirectoryW(backup().c_str());
        if(remove&&ok)RemoveDirectoryW(home.c_str());
        return ok;
    }
};
}
