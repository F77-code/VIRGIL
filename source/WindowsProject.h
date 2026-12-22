#pragma once
#include "DropPad.h"
#include "WindowsSetup.h"

namespace virgil::project {
// FL 26 does not expose an active FLP path through JUCE. Only consider the
// main window of this process. A recent-file entry is never a source of truth.
inline BOOL CALLBACK findMain(HWND window,LPARAM param){
    DWORD pid=0;
    GetWindowThreadProcessId(window,&pid);
    wchar_t name[64]{};
    if(pid!=GetCurrentProcessId()||!GetClassNameW(window,name,64)||
       wcscmp(name,L"TFruityLoopsMainForm"))return TRUE;
    *reinterpret_cast<HWND*>(param)=window;
    return FALSE;
}

inline String title(){
    HWND main=nullptr;
    EnumWindows(findMain,reinterpret_cast<LPARAM>(&main));
    wchar_t caption[512]{};
    if(main)GetWindowTextW(main,caption,512);
    return String(caption);
}

inline bool writableDriveType(UINT drive){
    return drive==DRIVE_FIXED||drive==DRIVE_REMOVABLE;
}

inline bool localDisk(const File& file){
    auto path=ClipTarget::localPath(file.getFullPathName());
    if(path.isEmpty())return false;
    return writableDriveType(GetDriveTypeW(path.substring(0,3).toWideCharPointer()));
}

inline const auto recentKey=std::wstring(setup::flKey)+L"\\MRU";

inline bool plainFolder(DWORD attrs){
    return attrs==INVALID_FILE_ATTRIBUTES||
           ((attrs&FILE_ATTRIBUTE_DIRECTORY)&&!(attrs&FILE_ATTRIBUTE_REPARSE_POINT));
}

inline bool knownRender(const File& audio,const String& previous){
    // The project supplies a single leaf name, never a directory to follow.
    const auto suffix=previous.fromLastOccurrenceOf("-virgil-",false,false);
    return previous.contains("-virgil-")&&!previous.containsAnyOf("\\/:*?\"<>|\r\n")&&
           suffix.length()==12&&suffix.endsWith(".wav")&&
           suffix.substring(0,8).containsOnly("0123456789abcdef")&&
           audio.getChildFile(previous).existsAsFile();
}

inline File resolve(String caption,const StringArray& args,const File& cwd,
                    const File& source,HKEY user,const String& previous={},File* suggestion=nullptr){
    if(!caption.contains(" - FL Studio "))return {};
    const auto name=caption.upToLastOccurrenceOf(" - FL Studio ",false,true);
    if(!name.endsWithIgnoreCase(".flp")||name.length()<=4||
       name.containsAnyOf("\\/:*?\"<>|\r\n"))return {};
    File active;
    auto consider=[&](const File& f){
        if(!f.getFileName().equalsIgnoreCase(name)||!localDisk(f)||!f.existsAsFile())return true;
        if(active!=File()&&active!=f)return false;
        active=f;
        return true;
    };
    for(const auto& arg:args){
        const auto path=ClipTarget::localPath(arg);
        if(path.isNotEmpty()&&!consider(File(path)))return {};
    }
    if(!consider(cwd.getChildFile(name)))return {};
    // Only use a project's own Audio tree, never an arbitrary sample library.
    auto parent=source.getParentDirectory();
    if(!parent.getFileName().equalsIgnoreCase("Audio"))parent=parent.getParentDirectory();
    if(parent.getFileName().equalsIgnoreCase("Audio")&&
       !consider(parent.getParentDirectory().getChildFile(name)))return {};
    const bool direct=active!=File();
    for(int i=0;i<32;++i){
        std::wstring value;
        if(!setup::Fields{user}.get(std::to_wstring(i).c_str(),value,recentKey.c_str()))break;
        const auto path=ClipTarget::localPath(String(value.c_str()));
        if(path.isNotEmpty()&&!consider(File(path)))return {};
    }
    if(active==File())return {};
    const auto audio=active.getSiblingFile("Audio");
    const auto attrs=GetFileAttributesW(audio.getFullPathName().toWideCharPointer());
    if(!plainFolder(attrs))return {};
    if(!direct&&!knownRender(audio,previous)){
        if(suggestion)*suggestion=audio.isDirectory()?audio:active.getParentDirectory();
        return {};
    }
    return audio;
}

inline File audioFolder(const File& source,const String& previous,File* suggestion){
    if(!File::getSpecialLocation(File::hostApplicationPath).getFileName().equalsIgnoreCase("FL64.exe"))return {};
    return resolve(title(),StringArray::fromTokens(String(GetCommandLineW()),true),
                   File::getCurrentWorkingDirectory(),source,HKEY_CURRENT_USER,previous,suggestion);
}
}
