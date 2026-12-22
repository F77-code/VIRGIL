#include "TimelineTests.h"
#include "Bridge.h"
#include <cstdio>
#include <windows.h>
using namespace virgil;
static int fail(const String& detail){
    printf("FAIL  %s\n",detail.toRawUTF8());return 1;
}
static void pump(int ms){
    auto end=GetTickCount64()+ms;
    do{
        MSG msg;
        while(PeekMessage(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessage(&msg);}
        Sleep(10);
    }while(GetTickCount64()<end);
}
template<class Condition> static bool waitForUI(Condition ready){
    const auto deadline=GetTickCount64()+2000;
    while(!ready()){
        if(GetTickCount64()>=deadline)return false;
        pump(10);
    }
    return true;
}
static bool testEditorState(){
    EditorState a,b;
    a.selected=Tool::melodyne;
    for(int i=0;i<2;++i){
        auto& e=a.edits[i];
        e.uid=Uuid().toString();
        e.id=i==0?"old":"new";e.tempo=120+i;
        e.archive.append(i==0?"old":"new",3);
        e.plugin.append(i==0?"left":"right",4);
    }
    ValueTree root("Virgil2");
    a.write(root);
    MemoryOutputStream stream;
    root.writeToStream(stream);
    if(!b.read(ValueTree::readFromData(stream.getData(),stream.getDataSize()))||b.selected!=Tool::melodyne)return false;
    for(int i=0;i<2;++i){
        const auto& x=a.edits[i];const auto& y=b.edits[i];
        if(x.id!=y.id||x.uid!=y.uid||x.archive!=y.archive||x.plugin!=y.plugin||x.tempo!=y.tempo)return false;
    }
    ValueTree legacy("Virgil1");
    legacy.copyPropertiesFrom(root.getChildWithName("Vovious"),nullptr);
    legacy.removeProperty("documentUid",nullptr);
    if(!b.read(legacy)||b.current().uid.isNotEmpty()||b.selected!=Tool::vovious||b.edits[1].stored()
        ||b.current().archive!=a.edits[0].archive)return false;
    root.setProperty("editor","unknown",nullptr);
    if(b.read(root))return false;
    root.setProperty("editor","Vovious",nullptr);
    root.getChildWithName("Melodyne").removeProperty("id",nullptr);
    return !b.read(root);
}
#include "Fixture.h"
#include "Reconnect.h"
#include "Rate.h"
#include "TransportTests.h"
#include "PlaybackTests.h"
#include "ExportTests.h"
#include "PanelTests.h"
#include "ImportTests.h"
#include "LinkTests.h"
#include "SpaceTests.h"
#include "AutoFLTests.h"
#include "HistoryTests.h"
#include "ProjectTests.h"
#include "SetupTests.h"
#include "BridgeTests.h"
#include "DropTests.h"
#include "ValidationTests.h"
static int core(){
    if(timelineCases()!=0)return fail("Timeline");
    if(importTests())return 1;
    if(!testEditorState()||!checkArchiveBounds())return fail("Editor state or archive bounds");
    if(validationTests()||rateBoundaries()||transportTests()||linkTests()||playbackTests()||exportTests()||bridgeTests()||dropTests()||panelTests())return 1;
    if(autoTests()||historyTests()||setupTests()||spaceTests()||projectTests())return 1;
    TemporaryFile file(".wav");
    auto clip=std::make_shared<Clip>();
    auto err=marker(*clip,file.getFile());
    if(err.isNotEmpty())return fail(err);
    Access io;
    for(bool wide:{false,true}){
        auto reader=io.createAudioReaderForSource(reinterpret_cast<ARAAudioSourceHostRef>(clip.get()),wide);
        float f[4]{};double d[4]{};void* dest[]{wide?(void*)d:(void*)f};
        if(!io.readAudioSamples(reader,-1,4,dest)||f[0]!=0||d[0]!=0||(wide?d[1]:f[1])!=0.125)
            return fail("ARA sample padding");
        io.destroyAudioReader(reader);
    }
    puts("PASS  WAV / ARA 32+64-bit reads + archive bounds");
    return 0;
}
static int plugin(){
    auto root=File::getSpecialLocation(File::currentExecutableFile).getParentDirectory();
    auto binary=root.getChildFile("VIRGIL.vst3");
    if(!binary.existsAsFile())binary=File::getCurrentWorkingDirectory().getChildFile("VIRGIL.vst3");
    if(!binary.existsAsFile())return fail("VIRGIL.vst3 missing");
    String err;
    VST3PluginFormat fmt;
    OwnedArray<PluginDescription> types;
    fmt.findAllTypesForFile(types,binary.getFullPathName());
    if(types.size()!=1||types[0]->name!="VIRGIL"||types[0]->isInstrument)
        return fail("Expected one effect named VIRGIL");
    printf("PASS  VIRGIL factory, version %s\n",types[0]->version.toRawUTF8());
    auto plug=fmt.createInstanceFromDescription(*types[0],48000,512,err);
    if(!plug)return fail(err);
    plug->prepareToPlay(48000,512);
    AudioBuffer<float> b(2,512);MidiBuffer m;b.clear();b.setSample(1,317,0.25f);
    plug->processBlock(b,m);
    if(b.getSample(1,317)!=0.25f||b.getMagnitude(0,0,512)!=0)return fail("Pass-through");
    MemoryBlock data;plug->getStateInformation(data);
    plug->setStateInformation(data.getData(),int(data.getSize()));
    puts("PASS  stereo pass-through / state API");
    for(int n=0;n<2;++n){
        std::unique_ptr<AudioProcessorEditor> ui(plug->createEditorIfNeeded());
        if(!ui||ui->getWidth()<100)return fail("VST3 editor");
        pump(200);
    }
    puts("PASS  editor opened twice");
    plug->releaseResources();
    return 0;
}
static int editor(Tool tool){
    TemporaryFile file(".wav");
    auto clip=std::make_shared<Clip>();
    auto err=marker(*clip,file.getFile());
    if(err.isNotEmpty())return fail(err);
    auto path=findModule(tool);
    if(!path.exists())return fail(fileOf(tool)+" absent from Common Files/VST3");
    if(tool==Tool::vovious){
        Session invalidRate;
        if(invalidRate.open(path,clip,0,nullptr,{},nullptr,tool,{},-1)!="Invalid host sample rate"
           ||invalidRate.bpm!=120)return fail("Invalid host rate or tempo fallback");
        Session mismatched;
        MemoryBlock old("abc",3);
        if(mismatched.open(path,clip,120,&old,"different",nullptr,tool)!="Incompatible ARA archive"
           ||mismatched.sourceKey!="source-1"||mismatched.editKey!="edit-1"||old.getSize()!=3)
            return fail("Reject incompatible legacy archive");
    }
    clip->reads=0;
    printf("TEST  %s x64 / ARA binding\n", nameOf(tool).toRawUTF8());
    MemoryBlock archive,vst;
    String id,uid;
    {
        Bridge bridge;
        bridge.chooseEditor(tool);
        bridge.clip=clip;
        bridge.prepareToPlay(clip->rate,512);
        auto opening=std::make_unique<Session>();
        auto& s=*opening;
        err=s.open(path,clip,120,nullptr,{},nullptr,tool);
        if(err.isNotEmpty())return fail(err);
        bridge.session=std::move(opening);
        puts("PASS  ARA document and renderers");
        bridge.running=true;
        PanelFixture controls(bridge);
        auto* active=controls.find(nameOf(tool));
        auto* other=controls.find(nameOf(tool==Tool::vovious?Tool::melodyne:Tool::vovious));
        if(!active||!active->isEnabled()||!other||other->isEnabled())return fail("Tools while FL plays");
        bridge.running=false;
        std::unique_ptr<AudioProcessorEditor> view(s.instance->createEditorIfNeeded());
        if(!view)return fail("ARA editor");
        puts("PASS  ARA editor");
        auto& dc=s.document->getDocumentController();
        for(int i=0;i<200;++i){
            pump(50);dc.notifyModelUpdates();
            if(i>24&&!s.updates->busy&&clip->reads>0)break;
        }
        printf("ARA reads before play = %d\n",clip->reads.load());
        if(s.updates->busy)return fail("Analysis pending");
        if(!clip->reads)return fail("No ARA reads before Play");
        float peak=0;
        for(int i=0;i<clip->pcm.getNumSamples();i+=512){
            s.process(i,jmin(512,clip->pcm.getNumSamples()-i));
            peak=jmax(peak,s.bus.getMagnitude(0,s.bus.getNumSamples()));
        }
        printf("Peak %.6f / reads %d\n",peak,clip->reads.load());
        if(!clip->reads||!std::isfinite(peak)||peak<=0)return fail("No rendered signal");
        if(!dc.storeObjectsToArchive(reinterpret_cast<ARAArchiveWriterHostRef>(&archive),nullptr)||!archive.getSize())return fail("ARA save");
        s.instance->getStateInformation(vst);
        id=s.archiveId;uid=s.uid;
        printf("PASS  ARA archive %zu bytes\n",archive.getSize());
    }
    Session reopened;
    err=reopened.open(path,clip,120,&archive,id,&vst,tool,uid);
    if(err.isNotEmpty())return fail(err);
    puts("PASS  ARA archive reloaded");
    return 0;
}
int main(int argc,char** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    StringArray args;
    for(int i=1;i<argc;++i)args.add(argv[i]);
    const bool batch=args.contains("--batch");
    args.removeString("--batch");
    const auto mode=args.isEmpty()?String("--basic"):args[0];
    const StringArray modes{"--basic","--core","--plugin","--ara","--melodyne","--reconnect","--rates","--melodyne-rates","--playback","--all"};
    if(args.size()>1||!modes.contains(mode)){
        puts("VIRGIL-Check [--basic|--core|--plugin|--ara|--melodyne|--reconnect|--rates|--melodyne-rates|--playback|--all] [--batch]");
        return 2;
    }
    ScopedJuceInitialiser_GUI gui;
    printf("VIRGIL / Windows x64 / %s\n",mode.toRawUTF8());
    int failures=0;
    auto run=[&](const char* flag,auto test,bool basic=false){
        if(mode==flag||mode=="--all"||(mode=="--basic"&&basic)){
            printf("START %s\n",flag);
            int result=test();
            printf("%s %s\n",result?"FAILED":"PASS",flag);
            failures+=result!=0;
        }
    };
    run("--core",core,true);
    run("--plugin",plugin,true);
    run("--ara",[]{return editor(Tool::vovious);});
    run("--reconnect",reconnect);
    run("--rates",[]{return checkRates(Tool::vovious);});
    run("--melodyne-rates",[]{return checkRates(Tool::melodyne);});
    run("--playback",playbackIntegration);
    run("--melodyne",[]{return editor(Tool::melodyne);});
    printf("DONE / %d failed suites\n",failures);
    if(!batch){puts("Enter to close");getchar();}
    return failures?1:0;
}
