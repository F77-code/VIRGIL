#pragma once
#include "WindowsProject.h"
#include "ProjectDialogTests.h"

namespace virgil {
inline int projectTests(){
    TestProfile profile;
    if(!profile.root)return fail("Project test profile");
    const auto base=File::getSpecialLocation(File::tempDirectory).getChildFile("VIRGIL-"+Uuid().toString());
    struct Cleanup {File file;~Cleanup(){file.deleteRecursively();}} cleanup{base};
    auto first=base.getChildFile("First"),second=base.getChildFile("Second");
    auto audio=first.getChildFile("Audio");
    const String name=String::fromUTF8("Новая песня 1.flp");
    auto flp=first.getChildFile(name),copy=second.getChildFile(name);
    if(flp.create().failed()||copy.create().failed())return fail("FLP name fixtures");
    String caption=name+" - FL Studio 2026";
    const auto path=flp.getFullPathName();
    if(projectDialogTests(profile.root,flp,copy))return 1;
    auto find=[&](const StringArray& args,File dir,File source){
        return project::resolve(caption,args,dir,source,profile.root);
    };
    for(auto bad:{"FL Studio 2026","New.flp","Clip.zip - FL Studio 2026",
                  ".flp - FL Studio 2026","..\\song.flp - FL Studio 2026"}){
        if(project::resolve(bad,{},first,{},profile.root)!=File())return fail("Unsafe project name");
    }
    auto src=audio.getChildFile("vocal.wav");
    auto library=base.getChildFile("library/voice.wav");
    DesktopActions desktop;
    if(project::writableDriveType(DRIVE_REMOTE)||!project::writableDriveType(DRIVE_REMOVABLE)||
       project::plainFolder(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)||
       project::localDisk({})||!project::localDisk(first)||desktop.projectAudio(src,{})!=File()||
       find({},base,library)!=File()||find({},base,flp)!=File())return fail("Unconfirmed project");
    if(find({},first,library)!=audio||find({},base,src)!=audio||
       find({},base,audio.getChildFile("Recorded/voice.wav"))!=audio||
       find(StringArray::fromTokens("FL64.exe "+path.quoted(),true),base,library)!=audio||
       find({"relative.flp",library.getFullPathName(),path},first,src)!=audio||audio.exists())
        return fail("Resolve without writing");
    if(find({path},second,library)!=File()||find({path,copy.getFullPathName()},base,library)!=File()||
       find({},second,src)!=File())return fail("Ambiguous project roots");
    if(!profile.write(project::recentKey,L"0",path.toWideCharPointer())||
       find({},base,library)!=File()||find({},first,library)!=audio)return fail("History is not active state");
    const String previous="vocal-virgil-abcde123.wav";
    File suggestion;
    auto recent=[&](String leaf){
        suggestion=File();
        return project::resolve(caption,{},base,library,profile.root,leaf,&suggestion);
    };
    if(recent(previous)!=File()||suggestion!=first)return fail("Suggest existing FLP parent only");
    if(!audio.create().wasOk()||find({},first,src)!=File()||!audio.deleteFile()||
       audio.createDirectory().failed()||find({},first,src)!=audio)return fail("Blocked Audio directory");
    if(!audio.getChildFile(previous).create().wasOk())return fail("Previous output fixture");
    for(auto bad:{"old.wav","..\\vocal-virgil-abcde123.wav","bad-virgil-123.wav","x-virgil-12345678.exe",
                  "x-virgil-000zzz11.wav","x-virgil-00001111.wav"}){
        if(recent(bad)!=File()||suggestion!=audio)return fail("Unsafe or missing saved render name");
    }
    if(recent(previous)!=audio||suggestion!=File())return fail("Saved project reopened through Recent");
    if(!profile.write(project::recentKey,L"1",copy.getFullPathName().toWideCharPointer())||
       find({},first,src)!=File()||recent(previous)!=File()||suggestion!=File())return fail("Two recent FLPs with the same name");
    if(!copy.deleteFile()||find({},first,src)!=audio)return fail("Removed project conflict");
    for(int i=2;i<32;++i)
        if(!profile.write(project::recentKey,std::to_wstring(i).c_str(),L"relative.flp"))
            return fail("History fixture");
    if(recent(previous)!=audio)return fail("Ignore relative paths in full history");
    if(project::title().isNotEmpty())return fail("Foreign FL window");
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=DefWindowProcW;
    cls.lpszClassName=L"TFruityLoopsMainForm";
    if(!RegisterClassW(&cls))return fail("Test window class");
    auto h=CreateWindowExW(0,cls.lpszClassName,caption.toWideCharPointer(),WS_POPUP,
                           0,0,0,0,nullptr,nullptr,cls.hInstance,nullptr);
    bool single=false;auto observed=project::title(&single);
    DestroyWindow(h);
    UnregisterClassW(cls.lpszClassName,cls.hInstance);
    if(!h||observed!=caption)return fail("Main window caption");
    puts("PASS  FLP caption, local Audio, Unicode, ambiguous and stale paths");
    return 0;
}
}
