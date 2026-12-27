#pragma once
#include "Bridge.h"

// Advance the helper's clock without sleeping or touching the system MIDI ports.
namespace virgil {
struct InsertProbe {
    enum Mode { missedFirst, active, failedRetry, silent };
    Mode mode;
    static inline InsertProbe* current=nullptr;
    int step=0;
    bool valid=true;
    std::vector<int> attempts;
    SongCommand::Packet first{};
    flimport::Receiver target;
    std::unique_ptr<flimport::Marker> live;

    explicit InsertProbe(Mode scenario):mode(scenario){}
    static void WINAPI poll(DWORD ms){
        auto& p=*current;
        if(ms!=50)p.valid=false;
        ++p.step;
        if(p.mode==active){
            if(p.step==5)p.live=std::make_unique<flimport::Marker>(L"Active",GetCurrentProcessId());
            if(p.step==11)p.live.reset(); // No fresh insertion after observing the plugin.
            if(p.step==25&&!p.target.arm())p.valid=false;
        }
        if(p.mode==failedRetry&&p.step==14&&!p.target.arm())p.valid=false;
    }
    static MMRESULT WINAPI send(HMIDIOUT port,MIDIHDR* header,UINT size){
        auto& p=*current;
        if(TestMidi::send(port,header,size))return MMSYSERR_ERROR;
        if(p.attempts.empty())p.first=TestMidi::packet;
        if(p.first[10]!=5||p.first!=TestMidi::packet)p.valid=false;
        p.attempts.push_back(p.step);
        if(p.attempts.size()==2){
            if(p.mode==missedFirst&&!p.target.arm())p.valid=false;
            if(p.mode==failedRetry)return MMSYSERR_ERROR;
        }
        return MMSYSERR_NOERROR;
    }
    bool check(const std::wstring& path,int limit,int expectedSteps,const std::vector<int>& expected){
        WindowsTransport wire;
        TestMidi::attach(wire);
        wire.api.send=send;
        current=this;
        const auto result=flimport::Sender::insert(GetCurrentProcessId(),path,wire,
            []{TestMidi::havePort=true;return true;},limit,poll);
        current=nullptr;
        if(!valid||step!=expectedSteps||attempts!=expected)return false;
        if(mode==silent)return result==flimport::Result::timeout;
        std::wstring file;
        return result==flimport::Result::sent&&target.take(file)&&file==path;
    }
};
}

static int historyTests(){
    using namespace virgil;
    using namespace virgil::flimport;
    using R=virgil::flimport::Result;
    TemporaryFile first(".wav"),second(".wav"),missing(".wav");
    const auto a=first.getFile(),b=second.getFile();
    Clip source;
    if(marker(source,a).isNotEmpty()||marker(source,b).isNotEmpty())return fail("File list fixtures");
    const auto host=GetCurrentProcessId();
    const std::wstring path=a.getFullPathName().toWideCharPointer();
    WindowsTransport wire;
    TestMidi::attach(wire);
    auto insert=[&]{return Sender::insert(host,path,wire,nullptr,1);};
    if(Sender::insert(0,path,wire)!=R::invalid||Sender::insert(0x10000000,path,wire)!=R::invalid||
       Sender::insert(host,L"file.wav",wire)!=R::invalid||
       Sender::insert(host,missing.getFile().getFullPathName().toWideCharPointer(),wire)!=R::invalid||
       insert()!=R::noMidi)return fail("Automatic insert guards");
    TemporaryFile directory(".wav");
    if(directory.getFile().createDirectory().failed()||
       Sender::insert(host,directory.getFile().getFullPathName().toWideCharPointer(),wire)!=R::invalid)
        return fail("Directory masquerading as WAV");
    if(Sender::insert(host,path,wire,[]{return false;},0)!=R::noMidi||
       Sender::insert(host,path,wire,[]{return true;},0)!=R::noMidi)
        return fail("Unavailable loopback ports");
    {
        flimport::Marker pending(L"Pending",host);
        if(insert()!=R::busy)return fail("Duplicate automatic insert");
        Ticket ticket,duplicate;
        if(!ticket.start(host,23)||ticket.start(host,24)||duplicate.start(host,23))
            return fail("Request ticket lifetime");
    }
    if(Sender::insert(host,path,wire,[]{TestMidi::havePort=true;return true;},0)!=R::timeout)
        return fail("Restore transient ports");
    TestMidi::fault=TestMidi::Fault::send;
    if(insert()!=R::missing)return fail("Failed insert packet");
    TestMidi::fault=TestMidi::Fault::none;
    if(insert()!=R::timeout||TestMidi::packet[10]!=5)return fail("Insertion timeout");
    {
        flimport::Receiver target;
        std::wstring file;
        if(!target.arm()||insert()!=R::sent||!target.take(file)||file!=path)return fail("Insertion handshake");
    }
    if(!InsertProbe{InsertProbe::missedFirst}.check(path,160,11,{0,10}))return fail("Retry lost first insert with same token");
    if(!InsertProbe{InsertProbe::active}.check(path,160,25,{0}))return fail("Duplicate insert after Active");
    if(!InsertProbe{InsertProbe::failedRetry}.check(path,160,14,{0,10}))return fail("Stopped polling after failed retry");
    if(!InsertProbe{InsertProbe::silent}.check(path,160,160,{0,10,20,40,80,120}))return fail("Bounded insert retry schedule");
    if(!InsertProbe{InsertProbe::silent}.check(path,10,10,{0}))return fail("Retry on final poll");
    TestProfile profile;
    FLPreferences prefs(profile.root);
    Bridge bridge(&prefs);
    if(insert()!=R::occupied||prefs.instances!=1)return fail("Live plugin marker");
    bridge.load(a,"Open");
    bridge.nextFile(a,"Open");
    bridge.nextFile(missing.getFile(),"Open");
    if(bridge.clip->file!=a||!bridge.history.empty())return fail("Failed preflight");
    bridge.running=true;bridge.nextFile(b,"Open");bridge.running=false;
    bridge.recording=true;bridge.nextFile(b,"Open");bridge.recording=false;
    bridge.setNonRealtime(true);bridge.nextFile(b,"Open");bridge.setNonRealtime(false);
    bridge.request=Bridge::Request::waiting;bridge.nextFile(b,"Open");bridge.request=Bridge::Request::idle;
    bridge.rendering=true;bridge.nextFile(b,"Open");bridge.rendering=false;
    if(bridge.clip->file!=a||!bridge.history.empty())return fail("Unsafe switch");
    bridge.anchorSeconds=0;
    for(auto& edit:bridge.editors.edits){
        edit.id="archive";edit.uid=Uuid().toString();
        edit.archive.append("edits",5);edit.plugin.append("vst",3);
    }
    const auto vovious=bridge.editors.edits[0].uid,melodyne=bridge.editors.edits[1].uid;
    bridge.editors.selected=Tool::melodyne;
    bridge.preview=true;bridge.output=a;
    PanelFixture panel(bridge);
    panel.os.choice=b;
    if(!panel.invoke("Next WAV")||bridge.clip->file!=b||bridge.preview||bridge.output!=File()||
       bridge.anchorSeconds!=-1||bridge.editors.stored()||bridge.editors.selected!=Tool::melodyne||
       bridge.history.size()!=1)return fail("New source isolation");
    bridge.renderFolder=b.getParentDirectory();bridge.autoConnect=true;
    bridge.anchorSeconds=2.5;bridge.remember();bridge.remember();
    if(bridge.cache.getNumChildren()!=2)return fail("Recursive history");
    auto saved=bridge.cache.createCopy();
    Bridge copy;
    auto restore=[&](ValueTree root){
        MemoryOutputStream data;root.writeToStream(data);
        copy.setStateInformation(data.getData(),int(data.getDataSize()));copy.timerCallback();
    };
    restore(saved);
    if(copy.invalidState||!copy.clip||copy.clip->file!=b||copy.history.size()!=1||copy.anchorSeconds!=2.5)
        return fail("Restore active source");
    PanelFixture ui(copy);
    ComboBox* list=nullptr;
    for(auto* c:ui.view->getChildren())if(auto* box=dynamic_cast<ComboBox*>(c))list=box;
    if(!list||!list->isVisible()||list->getNumItems()!=2||!ui.draw())return fail("File list panel");
    list->onChange();
    list->setSelectedId(2,sendNotificationSync);
    if(copy.clip->file!=a||copy.anchorSeconds!=0||copy.editors.edits[0].uid!=vovious||
       copy.editors.edits[1].uid!=melodyne||copy.editors.current().archive.getSize()!=5||
       copy.editors.current().plugin.getSize()!=3||!copy.autoConnect||copy.renderFolder!=bridge.renderFolder)
        return fail("Per-file editor state");
    if(!ui.invoke("Next FL")||!copy.inbox.active()||
       Sender::send(host,b.getFullPathName().toWideCharPointer())!=R::sent)return fail("Manual next target");
    copy.timerCallback();
    if(copy.clip->file!=b||copy.anchorSeconds!=2.5||copy.editors.stored())return fail("Manual return");
    copy.history[0].setProperty("samples",1,nullptr);
    copy.nextFile(a,"Recall");
    if(copy.clip->file!=b||copy.history.size()!=1)return fail("Different file metadata");
    copy.history[0].setProperty("samples",144000,nullptr);
    copy.history[0].setProperty("editor","unknown",nullptr);
    copy.nextFile(a,"Recall");
    if(copy.clip->file!=b)return fail("Invalid recalled editor");
    restore(saved);
    copy.history.resize(Bridge::maxFiles-1);
    copy.nextFile(missing.getFile(),"Open");
    if(!copy.status.contains("32 files"))return fail("History limit");
    auto rejected=[&](ValueTree v){
        restore(v);copy.remember();
        return copy.invalidState&&!copy.clip&&copy.cache.isEquivalentTo(v);
    };
    for(int count:{0,1,Bridge::maxFiles+1}){
        ValueTree invalid("Virgil3");
        for(int i=0;i<count;++i)invalid.addChild(saved.getChild(0).createCopy(),-1,nullptr);
        if(!rejected(invalid))return fail("Invalid number of files");
    }
    for(auto key:{"path","editor"}){
        auto bad=saved.createCopy();bad.getChild(1).setProperty(key,"invalid",nullptr);
        if(!rejected(bad))return fail("Malformed inactive file");
    }
    auto bad=saved.createCopy();
    bad.getChild(1).setProperty("path",b.getFullPathName().toUpperCase(),nullptr);
    if(!rejected(bad))return fail("Duplicate source");
    bad.addChild(ValueTree("Unknown"),0,nullptr);
    if(!rejected(bad))return fail("Nested history");
    bad=saved.createCopy();
    bad.getChild(0).setProperty("path",missing.getFile().getFullPathName(),nullptr);
    if(!rejected(bad)||!PanelFixture(copy).draw())return fail("Unavailable active source");
    restore(saved.getChild(0));
    if(copy.invalidState||!copy.history.empty()||copy.clip->file!=b)return fail("Clear prior history");
    puts("PASS  automatic insert, single-use ticket, file list, isolated edits and protected recall");
    return 0;
}
