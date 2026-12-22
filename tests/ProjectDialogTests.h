#pragma once
#include "WindowsProject.h"

namespace virgil {
// Exercise the shell parser on real Windows item lists. All simulated history
// lives under a disposable HKCU subtree, never in the user's Explorer keys.
inline int projectDialogTests(HKEY user,const File& source,const File& other){
    using namespace project;
    const auto flp=longName(source);
    const auto name=flp.getFileName();
    const auto folder=flp.getParentDirectory(),base=folder.getParentDirectory();
    const auto caption=name+" - FL Studio 2026";
    const auto audio=folder.getChildFile("Audio");
    const auto begin=processStart();
    if(!begin||latest(user,false).stamp||latest(user,true).stamp)return fail("Dialog baseline");
    auto write=[&](PCWSTR key,PCWSTR field,const void* bytes,DWORD n){
        return RegSetKeyValueW(user,key,field,REG_BINARY,bytes,n)==ERROR_SUCCESS;
    };
    DWORD ids[]{4,1,MAXDWORD};
    const auto order=[&](PCWSTR key){return write(key,L"MRUListEx",ids,sizeof ids);};
    auto items=[](const File& f){
        auto* list=ILCreateFromPathW(f.getFullPathName().toWideCharPointer());
        MemoryBlock data;
        if(list){data.append(list,ILGetSize(list));ILFree(list);}
        return data;
    };
    auto doc=items(flp),dir=items(folder);
    if(doc.getSize()<8||dir.getSize()<8)return fail("Windows shell item fixture");
    auto put=[&](PCWSTR key,const MemoryBlock& entry){
        return write(key,L"4",entry.getData(),DWORD(entry.getSize()));
    };
    if(!put(filesKey,doc)||latest(user,false).stamp)return fail("Missing item order");
    for(DWORD n:{4u,9u,8u}){
        if(!write(filesKey,L"MRUListEx",ids,n)||latest(user,false).stamp)return fail("Broken item order");
    }
    ids[0]=MAXDWORD;
    if(!order(filesKey)||latest(user,false).stamp)return fail("No first item");
    ids[0]=4;
    if(!order(filesKey)||!order(foldersKey)||latest(user,true).stamp)return fail("Missing first item");
    BYTE tiny[]{1,0,0,0},trail[]{0,0,1};
    if(validList(tiny,sizeof tiny)||validList(trail,sizeof trail)||validList(tiny,1)||
       !write(foldersKey,L"4",tiny,4)||latest(user,true).stamp)return fail("Short item list");
    auto cut=doc;
    cut.setSize(doc.getSize()-1);
    if(!put(filesKey,cut)||latest(user,false).stamp)return fail("Truncated item list");
    BYTE oversized[]{255,255,0,0};
    if(!write(filesKey,L"4",oversized,4)||latest(user,false).stamp)return fail("Oversized item");
    const auto owner=[&](const std::wstring& app){
        MemoryBlock visit(app.c_str(),(app.size()+1)*sizeof(wchar_t));
        visit.append(dir.getData(),dir.getSize());
        return put(foldersKey,visit);
    };
    if(!owner(L"test.exe")||latest(user,true).stamp)return fail("Foreign application");
    if(!put(filesKey,doc)||!owner(L"fl64.EXE"))return fail("Test dialog history");
    const auto file=latest(user,false),parent=latest(user,true);
    if(file.path!=flp||parent.path!=folder)return fail("Shell path resolution");
    if(!file.stamp||!parent.stamp)return fail("Shell timestamp");
    Location location;
    location.observeDialog(user,true);
    location.caption=caption;
    location.observeDialog(user,false);
    if(location.selected!=File())return fail("Multiple hosts");
    location.observeDialog(user,true);
    if(location.selected!=flp)return fail("Open FLP in this session");
    auto destination=[&](const File& path){
        return resolve(caption,{},base,{},user,{},nullptr,path);
    };
    if(destination(location.selected)!=audio||audio.exists()||
       resolve(caption,{source.getFullPathName()},base,{},user,{},nullptr,flp)!=audio||
       longName(base.getChildFile("missing.flp"))!=base.getChildFile("missing.flp")||
       resolve(caption,{other.getFullPathName()},base,{},user,{},nullptr,flp)!=File())
        return fail("First render or conflicting arguments");
    if(!owner(L"test.exe"))return fail("Change last folder owner");
    location.observeDialog(user,true);
    if(location.selected!=flp)return fail("Opening a WAV lost the confirmed project");
    location.caption="new.flp - FL Studio 2026";
    location.observeDialog(user,true);
    if(location.selected!=File())return fail("Different active project");
    location.caption=caption;
    location.observeDialog(user,true);
    if(location.selected!=File())return fail("Stale remembered folder");
    if(!put(filesKey,cut))return fail("Damage test history");
    location.observeDialog(user,true);
    if(location.selected!=File())return fail("Invalid dialog selection");
    DialogSelection probe;
    const auto link=base.getChildFile(name+".lnk");
    if(recentStamp({},name)||recentStamp(base,name)||link.createDirectory().failed()||
       recentStamp(base,name)||!link.deleteFile()||link.create().failed())return fail("Shortcut policy");
    const auto now=recentStamp(base,name);
    if(!now||probe.match({},file,parent,begin,{})!=File()||
       probe.match(name,file,parent,0,{})!=File()||
       probe.match(name,{flp,0},parent,begin,{})!=File()||
       probe.match(name,file,{base,now},begin,base)!=File()||
       probe.match(name,file,{folder,begin-1},begin,base)!=File()||
       probe.match(name,file,{folder,file.stamp+20000001},begin,{})!=File()||
       probe.match(name,{flp,begin-1},parent,begin,{})!=File())
        return fail("Stale or mismatched dialog");
    if(probe.match(name,{flp,begin-1},{folder,now},begin,base)!=flp||
       probe.match(name,{flp,begin-2},{},begin,base)!=File())
        return fail("Repeated Ctrl+O or changed entry");
    puts("PASS  Windows FLP dialog, process lifetime, repeated selection and conflicts");
    return 0;
}
}
