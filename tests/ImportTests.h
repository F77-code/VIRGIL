#pragma once
#include "Bridge.h"

static int importTests(){
    using namespace virgil::flimport;
    using R=virgil::flimport::Result;
    const auto host=GetCurrentProcessId();
    if(!parentProcess()||parentProcess(0xffffffff))return fail("Caller identity");
    if(!localDrive(DRIVE_REMOVABLE)||localDrive(DRIVE_REMOTE))return fail("Remote drive policy");
    if(Sender::command(L"VIRGIL.exe")!=R::invalid||
       Sender::command(L"VIRGIL.exe file1.wav file2.wav")!=R::invalid||
       Sender::command(L"VIRGIL.exe song.flp")!=R::invalid)return fail("External tool arguments");
    const auto invalid=[&](std::wstring path){return Sender::send(host,path)==R::invalid;};
    if(!invalid(L"")||!invalid(L"relative.wav")||!invalid(L"\\\\host\\share\\a.wav")
       ||!invalid(L"C:\\file:stream.wav")||!invalid(L"C:\\voice.mp3")||!invalid(L"?:\\voice.wav")
       ||!invalid(std::wstring(Slot::capacity,L'x'))||!invalid(std::wstring(L"C:\\a\0b.wav",10))
       ||!supported(L"C:\\Upper Case.OGG"))return fail("Import path validation");

    TemporaryFile file(String::fromUTF8(" проба.WAV"));
    Clip source;
    if(marker(source,file.getFile()).isNotEmpty())return fail("Import fixture");
    const std::wstring path=file.getFile().getFullPathName().toWideCharPointer();
    MemoryBlock original,after;
    if(!file.getFile().loadFileAsData(original))return fail("Read original");
    const auto send=[&]{return Sender::send(host,path);};
    if(send()!=R::missing||Sender::send(0,path)!=R::missing)return fail("No destination");
    Bridge target,other;
    // A conflicting kernel object must not silently become a receiver.
    auto collision=CreateEventW(nullptr,TRUE,FALSE,virgil::flimport::name(host).c_str());
    if(!collision)return fail("Test object unavailable");
    target.toggleReceive();
    CloseHandle(collision);
    if(target.inbox.active())return fail("Name collision");
    auto small=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,1,virgil::flimport::name(host).c_str());
    if(!small)return fail("Test mapping unavailable");
    const auto rejected=send();
    CloseHandle(small);
    if(rejected!=R::missing)return fail("Undersized mapping");
    std::wstring received;
    if(target.inbox.take(received))return fail("Unarmed import");
    {
        PanelFixture ui(target);
        if(!ui.invoke("Receive FL")||!target.inbox.active()||!target.inbox.arm())return fail("Arm receiver");
        target.timerCallback();
        if(!waitForUI([&]{return ui.find("Cancel receive");})||!ui.draw()||target.clip)return fail("Waiting for FL");
        other.toggleReceive();
        if(other.inbox.active()||!other.status.contains("other instance"))return fail("Ambiguous target");
        if(Sender::send(0xffffffff,path)!=R::missing)return fail("Different host");
        if(send()!=R::sent||send()!=R::busy)return fail("Single pending file");
        ui.invoke("Cancel receive");
        target.timerCallback();
        if(target.inbox.active()||target.clip)return fail("Cancel pending file");
        target.toggleReceive();
    }
    // Exercise the real child process, including quoting, Unicode and parent
    // resolution. Its panel is already gone, and the FL thread is not pumping.
    const auto exe=File::getSpecialLocation(File::currentExecutableFile).getSiblingFile("VIRGIL.exe");
    ChildProcess child;
    if(!exe.existsAsFile()||!child.start(StringArray{exe.getFullPathName(),file.getFile().getFullPathName()}))
        return fail("Launch VIRGIL.exe");
    if(!child.waitForProcessToFinish(7000)){
        child.kill();return fail("External tool timed out");
    }
    if(child.getExitCode()!=0)return fail("External tool rejected file");
    target.timerCallback();
    if(!target.clip||target.clip->file!=file.getFile()||target.origin!="FL menu"||target.anchorSeconds!=-1||
       target.autoConnect||!target.status.contains("audio settings")||target.preview||other.clip||send()!=R::missing)
        return fail("Menu delivery with panel closed");
    target.toggleReceive();
    if(!target.status.contains("protected")||target.inbox.active())return fail("Existing source");
    other.invalidState=true;other.toggleReceive();if(other.inbox.active())return fail("Protected state");
    other.invalidState=false;other.loading=true;other.toggleReceive();if(other.inbox.active())return fail("Pending state");
    other.loading=false;other.toggleReceive();
    if(send()!=R::sent)return fail("Re-arm");
    other.invalidState=true;
    other.timerCallback();
    if(other.clip||other.inbox.active())return fail("Source changed during delivery");
    other.invalidState=false;
    other.toggleReceive();
    MemoryBlock state;
    target.getStateInformation(state);
    if(send()!=R::sent)return fail("Before restore");
    other.setStateInformation(state.getData(),int(state.getSize()));
    other.timerCallback();
    if(other.origin!="FLP"||other.inbox.active()||!other.clip)return fail("Restore takes priority");
    {
        Bridge b;
        b.toggleReceive();
        if(send()!=R::sent)return fail("Before manual load");
        b.load(file.getFile(),"Open");
        b.timerCallback();
        if(b.origin!="Open"||b.inbox.active())return fail("Manual load takes priority");
    }
    {
        Bridge b;
        b.toggleReceive();
        if(Sender::send(host,L"C:\\VIRGIL-no-such-fixture.wav")!=R::sent)return fail("Missing file send");
        b.timerCallback();
        if(b.clip||b.inbox.active()||!b.status.contains("local"))return fail("Missing file import");
        b.toggleReceive();
        // Receiver must revalidate the untrusted mapping independently.
        HANDLE h=OpenFileMappingW(FILE_MAP_WRITE,FALSE,virgil::flimport::name(host).c_str());
        if(!h)return fail("Test mapping");
        auto* view=static_cast<Slot*>(MapViewOfFile(h,FILE_MAP_WRITE,0,0,sizeof(Slot)));
        CloseHandle(h);
        if(!view)return fail("Test view");
        std::fill_n(view->path,Slot::capacity,L'x');
        InterlockedExchange(&view->state,Slot::ready);
        UnmapViewOfFile(view);
        b.timerCallback();
        if(b.clip||b.inbox.active()||!b.status.contains("local"))return fail("Invalid packet");
        b.toggleReceive();
    }
    if(send()!=R::missing||!file.getFile().loadFileAsData(after)||original!=after)return fail("Import lifetime");
    puts("FL menu: child process, Unicode, routing, cancellation and source protection passed");
    return 0;
}
