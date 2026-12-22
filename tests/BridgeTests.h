#pragma once
#include "Bridge.h"
#include <cstdio>

static int bridgeTests(){
    using namespace virgil;
    Bridge b;
    if(b.getName()!="VIRGIL"||b.acceptsMidi()||b.producesMidi()||b.getTailLengthSeconds()!=0||
       !b.hasEditor()||b.getNumPrograms()!=1||b.getCurrentProgram()!=0||b.getProgramName(0).isNotEmpty())
        return fail("Effect metadata");
    b.setCurrentProgram(0);b.changeProgramName(0,"Unused");
    auto layout=b.getBusesLayout();
    if(!b.isBusesLayoutSupported(layout))return fail("Stereo layout");
    layout.inputBuses.set(0,AudioChannelSet::mono());
    if(b.isBusesLayoutSupported(layout))return fail("Unequal layout");
    layout.outputBuses.set(0,AudioChannelSet::mono());
    if(!b.isBusesLayoutSupported(layout))return fail("Mono layout");
    layout.inputBuses.set(0,AudioChannelSet::quadraphonic());
    layout.outputBuses.set(0,AudioChannelSet::quadraphonic());
    if(b.isBusesLayoutSupported(layout))return fail("Unsupported layout");
    b.prepareToPlay(48000,64);
    b.prepareToPlay(48000,256);
    b.chooseEditor(Tool::melodyne);
    b.connect();
    b.toggleLink();b.waitForExport();
    if(b.session||b.snapshot()||b.outputReady())return fail("Empty session");
    std::unique_ptr<AudioProcessorEditor> panel(b.createEditor());
    b.showPad(*panel);
    auto* pad=b.pad.get();
    b.showPad(*panel);
    if(!pad||b.pad.get()!=pad)return fail("Reuse drop pad");
    b.receiveDrop({},"Drop");
    b.receiveDrop({"bad"},"Path");
    b.receiveDrop({"A","B"},"Drop");
    if(b.clip||b.dropCount!=3)return fail("Invalid drop");
    for(auto invalid:{"","1234","D-XX","C:XX","C:/file:extra","C:/a\nb","//remote/share"})
        if(ClipTarget::localPath(invalid).isNotEmpty())return fail("Invalid path");
    TemporaryFile file(".wav");
    Clip source;
    if(marker(source,file.getFile()).isNotEmpty())return fail("State fixture");
    auto path=file.getFile().getFullPathName();
    b.receiveDrop({path},"Drop");
    if(!b.clip||b.anchorSeconds!=-1||b.protectedSource())return fail("Initial drop");
    b.renderFolder=file.getFile().getParentDirectory();
    b.renderOnClose=false;
    b.autoConnect=true;
    b.anchorSeconds=1.5;
    b.remember();
    MemoryBlock state;
    b.getStateInformation(state);
    Bridge copy;
    copy.setStateInformation(nullptr,0);
    copy.setStateInformation(state.getData(),int(state.getSize()));
    if(!copy.hasPending())return fail("State not queued");
    copy.remember();copy.connect();copy.chooseEditor(Tool::vovious);
    copy.load(file.getFile(),"Open");
    if(copy.clip)return fail("Pending state overwritten");
    copy.timerCallback();
    if(!copy.clip||copy.anchorSeconds!=1.5||copy.renderFolder!=b.renderFolder||!copy.autoConnect||
       copy.editors.selected!=Tool::melodyne||copy.session||copy.renderOnClose||copy.folderChosen)
        return fail("FLP settings round trip");
    PanelFixture restored(copy);
    if(restored.seconds->getText().getDoubleValue()!=1.5)return fail("Restored position");
    MemoryBlock cached;
    std::thread saver([&]{copy.getStateInformation(cached);});
    saver.join();
    if(cached!=state)return fail("Background state request");
    auto restore=[&](ValueTree v){
        MemoryOutputStream out;
        v.writeToStream(out);
        copy.setStateInformation(out.getData(),int(out.getDataSize()));
        copy.timerCallback();
    };
    copy.setStateInformation(state.getData(),0);
    restore(ValueTree("Future"));
    if(copy.hasPending()||!copy.clip)return fail("Unsupported state");
    ValueTree old("Virgil1");
    restore(old);
    if(copy.clip||copy.autoConnect||copy.renderFolder!=File()||copy.invalidState||!copy.renderOnClose)
        return fail("Legacy empty state");
    if(!waitForUI([&]{return restored.seconds->getText().isEmpty();}))return fail("Clear stale time");
    old.setProperty("path",path,nullptr);
    old.setProperty("rate",48000,nullptr);
    old.setProperty("start",4800,nullptr);
    old.setProperty("samples",144000,nullptr);
    old.setProperty("channels",1,nullptr);
    restore(old);
    if(!copy.clip||copy.anchorSeconds!=0.1)return fail("Legacy start");
    old.setProperty("id","test",nullptr);
    MemoryBlock bytes("edit",4);
    old.setProperty("ara",var(bytes),nullptr);
    old.setProperty("samples",1,nullptr);
    restore(old);
    copy.remember();
    if(!copy.protectedSource()||copy.clip||!copy.invalidState||copy.cache["ara"]!=old["ara"])
        return fail("Wrong source overwrote archive");
    old.setProperty("samples",144000,nullptr);
    for(auto key:{"rate","channels"}){
        auto wrong=old.createCopy();wrong.setProperty(key,2,nullptr);
        restore(wrong);
        if(!copy.invalidState||copy.clip)return fail("Metadata mismatch");
    }
    for(auto bad:{"relative.wav","\\\\server\\file.wav","C:\\missing-virgil-fixture.wav"}){
        auto wrong=old.createCopy();wrong.setProperty("path",bad,nullptr);restore(wrong);
        if(!copy.invalidState||copy.clip)return fail("Unavailable source");
    }
    old.setProperty("startSeconds",std::numeric_limits<double>::quiet_NaN(),nullptr);
    restore(old);if(copy.anchorSeconds!=-1||copy.invalidState)return fail("Non-finite anchor");
    old.setProperty("startSeconds",-1,nullptr);
    restore(old);if(copy.anchorSeconds!=-1||!copy.protectedSource())return fail("Unset anchor");
    copy.load(file.getFile(),"Open");if(!copy.status.contains("protected"))return fail("Archived edits");
    old.setProperty("startSeconds",0,nullptr);
    restore(old);if(copy.anchorSeconds!=0)return fail("Explicit zero anchor");
    old.removeProperty("path",nullptr);
    restore(old);
    if(!copy.invalidState)return fail("Missing source");
    restore(ValueTree("Virgil2"));
    if(!copy.invalidState)return fail("Malformed state");
    copy.restoring=true;copy.timerCallback();
    if(!copy.unavailable())return fail("Restore reentry");
    copy.restoring=false;copy.advancing=true;copy.timerCallback();copy.advancing=false;
    copy.rendering=true;copy.timerCallback();copy.rendering=false;
    b.output=file.getFile();
    if(b.outputReady())return fail("No renderer for drag");
    b.dragOutput(*panel);
    if(!file.getFile().existsAsFile())return fail("Unavailable drag");
    b.releaseResources();
    puts("PASS  drop, settings, legacy restore and protected archives");
    return 0;
}

static int playbackIntegration(){
    using namespace virgil;
    TemporaryFile file(".wav");
    Clip source;
    if(marker(source,file.getFile()).isNotEmpty())return fail("Playback fixture");
    TestProfile profile;
    if(!profile.root)return fail("Playback test profile");
    FLPreferences defaults(profile.root);
    Bridge b(&defaults);
    Clock ph;
    ph.info.setIsPlaying(false);
    ph.info.setTimeInSamples(0);
    ph.info.setBpm(120);
    b.setPlayHead(&ph);
    b.prepareToPlay(48000,512);
    TestMidi::attach(b.outbound);
    b.setAutoFL(true);
    if(!b.inbox.active())return fail("Automatic FL import not armed");
    if(flimport::Sender::send(GetCurrentProcessId(),file.getFile().getFullPathName().toWideCharPointer())
        !=flimport::Result::sent)return fail("Playback via FL menu");
    b.timerCallback();
    if(!b.session||!b.editorShown||b.autoConnect||b.preview)return fail(b.status);
    b.setAutoFL(false);
    b.toggleReceive();
    if(b.inbox.active())return fail("Active session protected");
    PanelFixture ui(b);
    auto& panel=ui.view;
    for(int i=0;i<300;++i){
        pump(50);
        if(i>24&&!b.session->updates->busy&&b.clip->reads>0)break;
    }
    if(!b.clip->reads||b.session->updates->busy)return fail("Playback analysis");
    AudioBuffer<float> buffer(2,512);
    MidiBuffer midi;
    auto process=[&]{
        buffer.clear();
        b.processBlock(buffer,midi);
        return buffer.getMagnitude(0,512);
    };
    auto idle=process();
    if(idle>0.00001f||b.route!=Route::editor)return fail("Audio leaked on Stop");
    // Messages are directed only at our own host window, never the user's DAW.
    auto host=static_cast<HWND>(b.window->getWindowHandle());
    auto press=[&](LPARAM flags=1){SendMessageW(host,WM_KEYDOWN,VK_SPACE,flags);};
    SetForegroundWindow(host);
    SetFocus(host);
    if(GetForegroundWindow()!=host)return fail("Interactive desktop required for Space");
    press();
    press(1|(1L<<30));
    SendMessageW(host,WM_CHAR,' ',1);
    SendMessageW(host,WM_KEYUP,VK_SPACE,1);
    if(!b.session->transport.requested()||process()<=0)return fail("Space play or autorepeat");
    press();
    if(b.session->transport.requested()||process()>0.00001f)return fail("Space pause");
    press();
    if(!b.session->transport.requested()||process()>0.00001f)return fail("Space rewound instead of resuming");
    press();
    b.session->transport.cancel();
    b.editorShown=false;b.editorSpace();b.editorShown=true;
    b.recording=true;b.editorSpace();b.recording=false;
    b.setNonRealtime(true);b.editorSpace();b.setNonRealtime(false);
    b.session->updates->busy=true;b.editorSpace();b.session->updates->busy=false;
    b.running=true;b.editorSpace();b.running=false;
    if(b.session->transport.requested())return fail("Unsafe Space");
    puts("PASS  Vovious Space play, pause and resume");
    ui.invoke("Edit");
    if(b.preview)return fail("Edit without anchor");
    if(!ui.invoke("Play solo"))return fail("Solo button");
    auto solo=process();
    if(!(solo>0.00001f)||b.route!=Route::local)return fail("No solo playback");
    if(!waitForUI([&]{return ui.find("Stop solo");})||!ui.invoke("Stop solo"))return fail("Stop solo button");
    if(process()>0.00001f||b.route!=Route::editor)return fail("Local stop");
    {
        using M=TestMidi;
        M::attach(b.outbound);
        ui.invoke("Link FL");
        if(b.linked())return fail("Missing anchor for link");
        M::fault=M::Fault::unavailable;
        ui.invoke("Create ports");
        if(!b.status.contains("Could not"))return fail("No MIDI services");
        ui.enter("2");
        ui.invoke("Link FL");
        if(b.linked()||!b.status.contains("Cannot open"))return fail("Missing port");
        M::havePort=true;M::fault=M::Fault::none;
        ui.invoke("Create ports");
        if(!b.status.contains("F10"))return fail("MIDI setup");
        ui.invoke("Link FL");
        if(!b.linked()||!waitForUI([&]{return ui.find("Unlink FL");})||!ui.draw())return fail("Panel link");
        ui.invoke("Copy info");
        if(!ui.os.copied.contains("Link FL"))return fail("Linked diagnostic");
        auto& link=b.session->transport.link;
        ui.enter("2");
        b.editorSpace();b.timerCallback();
        if(M::sends!=1||b.sent.ms!=2000||b.session->transport.requested())return fail("Start FL only");
        ph.info.setTimeInSamples(96000);
        process();b.dispatchLink();
        if(!b.confirmation)return fail("Stopped FL did not start");
        ph.info.setTimeInSamples(0);process();b.dispatchLink();
        if(!b.confirmation)return fail("Unrelated song position confirmed Play");
        ph.info.setTimeInSamples(96000);
        ph.info.setIsPlaying(true);process();b.dispatchLink();
        if(b.confirmation||!b.status.contains("confirmed"))return fail("FL play feedback");
        b.editorSpace();
        const auto pause=link.take(2,2.204,3);
        if(pause.action!=Action::stopAt||pause.ms!=2204||b.session->transport.requested())
            return fail("Space lost the FL position");
        link.seek(1);link.halt();b.dispatchLink();b.dispatchLink();
        ph.info.setTimeInSamples(144000);process();b.dispatchLink();
        if(!b.confirmation)return fail("Stop not confirmed while playing");
        ph.info.setIsPlaying(false);process();b.dispatchLink();
        if(b.confirmation)return fail("Stop and locate feedback");
        link.halt();b.dispatchLink();b.dispatchLink();
        if(b.confirmation)return fail("Stop feedback");
        link.seek(0);b.dispatchLink();
        for(int i=0;i<24;++i)b.dispatchLink();
        if(!b.status.contains("No FL response"))return fail("Timeout");
        link.seek(1);b.dispatchLink();
        M::busy=true;link.start();
        for(int i=0;i<15;++i)b.dispatchLink();
        if(b.linked()||!b.status.contains("stalled"))return fail("Stale port");
        b.toggleLink();
        b.session->updates->busy=true;link.start();b.dispatchLink();b.session->updates->busy=false;
        b.editorShown=false;link.start();b.dispatchLink();b.editorShown=true;
        b.setNonRealtime(true);link.start();b.dispatchLink();b.setNonRealtime(false);
        ph.info.setIsRecording(true);process();link.start();b.dispatchLink();
        ph.info.setIsRecording(false);process();b.dispatchLink();
        if(M::sends!=5)return fail("Unsafe host state");
        ui.invoke("Unlink FL");
        if(b.linked())return fail("Unlink");
        b.toggleLink();
        M::fault=M::Fault::send;link.start();b.dispatchLink();
        if(b.linked()||!b.status.contains("failed"))return fail("Port disconnected");
        M::attach(b.outbound);
        b.updateAutoFL();
        b.setAutoFL(true);
        for(int i=0;i<32;++i)b.updateAutoFL();
        if(b.linked()||!b.automatic.paused||!b.status.contains("cannot open"))return fail("Missing automatic port");
        b.setAutoFL(false);
        M::havePort=true;
        b.anchorSeconds=-1;
        b.setAutoFL(true);
        if(b.linked())return fail("Auto link guessed missing anchor");
        b.anchorSeconds=2;
        b.editors.selected=Tool::melodyne;b.updateAutoFL();b.editors.selected=Tool::vovious;
        b.session->transport.start();b.updateAutoFL();b.session->transport.stop();
        if(b.linked())return fail("Linked a solo session or unsupported editor");
        M::fault=M::Fault::open;b.updateAutoFL();M::fault=M::Fault::none;
        for(int i=0;i<5;++i)b.updateAutoFL();
        if(!b.linked()||!b.automatic.autoLinked||M::sends||b.preview)return fail("Automatic link or unexpected action");
        b.toggleLink();b.updateAutoFL();
        if(b.linked()||!b.automatic.paused||!ui.draw())return fail("Unlink was ignored");
        b.setAutoFL(false);b.setAutoFL(true);
        link.start();b.dispatchLink();
        for(int i=0;i<25;++i)b.timerCallback();
        if(b.linked()||!b.automatic.paused||M::sends!=1||!b.status.contains("No FL response"))
            return fail("Unconfirmed auto link not suspended");
        b.setAutoFL(false);b.setAutoFL(true);
        if(!b.linked())return fail("Automatic link retry");
        b.setAutoFL(false);
        if(b.linked())return fail("Automatic link survived disable");
        ph.info.setTimeInSamples(0);
        b.anchorSeconds=-1;
        puts("PASS  linked UI, controller feedback, timeout, recording and offline safety");
    }
    ph.info.setIsPlaying(true);
    if(process()!=0||b.route!=Route::missingAnchor)return fail("Unpinned input");
    b.anchorSeconds=128./48000;
    if(process()!=0||b.route!=Route::original)return fail("Original modified");
    ui.invoke("Edit");
    auto edit=process();
    if(!(edit>0.00001f)||b.route!=Route::edit||buffer.getMagnitude(0,128)!=0)
        return fail("Edit did not start at anchor");
    b.prepareExport(*panel);b.chooseEditor(Tool::melodyne);
    if(!waitForUI([&]{return ui.find("Original");}))return fail("Edit button timeout");
    auto* localButton=ui.find("Play solo");
    if(!localButton||localButton->isEnabled())return fail("Host owns transport");
    ui.invoke("Play solo");
    if(b.rendering||b.session->transport.requested()||b.editors.selected!=Tool::vovious)return fail("Song has priority");
    ph.info.setTimeInSamples({});ph.info.setBpm({});
    if(process()!=0||b.route!=Route::missingPosition)return fail("Unknown song position");
    b.setPlayHead(nullptr);
    if(process()!=0||b.route!=Route::missingPosition)return fail("Missing host clock");
    b.setPlayHead(&ph);ph.info.setTimeInSamples(0);
    ph.info.setIsPlaying(false);
    process();
    printf("PASS  stopped %.6f, solo %.6f, edit %.6f\n",idle,solo,edit);
    ui.invoke("Original");
    if(b.preview)return fail("Return to original");
    for(auto mode:{Route::input,Route::missingAnchor,Route::missingPosition,Route::original,
                   Route::edit,Route::local,Route::editor,Route::waiting}){
        b.route=mode;
        if(!ui.draw())return fail("Playback mode");
    }
    ui.invoke("Copy info");
    if(!ui.os.copied.contains("Output")||ui.os.copied.contains(file.getFile().getFileName()))return fail("Session report");
    b.loading=true;
    if(process()||b.route!=Route::waiting||b.snapshot())return fail("Loading input");
    b.loading=false;
    b.session->updates->busy=true;
    b.chooseEditor(Tool::melodyne);
    pump(170);
    if(process()||b.route!=Route::waiting||b.snapshot()||b.captureState()||!ui.draw())return fail("Busy editor");
    b.session->updates->busy=false;
    b.setNonRealtime(true);
    if(process()||b.route!=Route::input)return fail("Stopped offline");
    b.setNonRealtime(false);
    if(!b.snapshot())return fail("Snapshot");
    b.load(file.getFile(),"Open");if(!b.status.contains("protected"))return fail("Active document");
    b.switching=true;b.window->closeButtonPressed();b.waitForExport();b.switching=false;
    if(b.request!=Bridge::Request::idle)return fail("Reentrant close");
    b.show();b.window->closeButtonPressed();b.show();
    if(b.request!=Bridge::Request::idle||b.playlist)return fail("Reopen before first export tick");
    b.recording=true;b.prepareExport(*panel);pump(165);
    if(b.job||ui.find("Render WAV")->isEnabled())return fail("Recording button safety");
    b.recording=false;b.setNonRealtime(true);b.prepareExport(*panel);pump(165);
    if(b.job||ui.find("Render WAV")->isEnabled())return fail("Offline button safety");
    b.setNonRealtime(false);
    b.window->closeButtonPressed();
    if(process()||b.route!=Route::input)return fail("Closed editor");
    if(b.request!=Bridge::Request::waiting)return fail("Close did not queue export");
    b.timerCallback();
    if(!b.playlist||!b.playlist->isVisible()||!b.playlist->isAlwaysOnTop()||b.job||
       b.request!=Bridge::Request::folder)return fail("Missing fallback folder picker");
    ui.os.choice=File();
    auto* choose=dynamic_cast<Button*>(b.playlist->getChildComponent(2));
    if(!choose||!choose->isVisible())return fail("Choose folder unavailable");
    choose->onClick();
    if(b.rendering||!b.playlist->isVisible())return fail("Cancelled folder prompt");
    ui.os.defer=true;choose->onClick();ui.os.defer=false;
    b.show();
    ui.os.reply(file.getFile().getParentDirectory());
    if(b.rendering||b.playlist->isVisible()||b.request!=Bridge::Request::idle||b.renderFolder!=File())
        return fail("Late folder selection");
    b.renderOnClose=false;
    b.window->closeButtonPressed();b.timerCallback();
    if(b.rendering||b.request!=Bridge::Request::idle||b.playlist->isVisible())return fail("Render on close disabled");
    b.renderOnClose=true;
    b.session->transport.seek(0);b.session->transport.start();
    if(!process()||b.route!=Route::local)return fail("Solo without editor");
    b.session->transport.stop();
    b.chooseEditor(Tool::vovious);
    ui.os.choice=b.module();ui.invoke("Locate");ui.os.choice=File();
    b.prepareExport(*panel);
    if(b.rendering)return fail("Missing render folder");
    ui.os.choice=file.getFile().getParentDirectory();
    ui.invoke("Render WAV");
    if(!b.job||!b.rendering||!ui.draw()||b.outputReady()||b.snapshot())return fail("Begin export");
    b.prepareExport(*panel);
    {ScopedValueSetter<bool> deferred(b.advancing,true);pump(170);}
    b.running=true;b.timerCallback();b.running=false;
    if(b.job||b.rendering||b.output!=File())return fail("Cancel when FL starts");
    bool captured=false;
    b.audio.run([&]{b.prepareExport(*panel);b.chooseEditor(Tool::melodyne);captured=b.snapshot();});
    if(b.rendering||captured||!b.session)return fail("Concurrent renderer");
    b.session->updates->busy=true;b.prepareExport(*panel);b.session->updates->busy=false;
    if(b.job)return fail("Analysis pending");
    {ScopedValueSetter<int64_t> invalid(b.session->renderFrames,0);b.prepareExport(*panel);}
    if(b.job||b.rendering)return fail("Invalid export length");
    for(int cause=0;cause<3;cause++){
        b.prepareExport(*panel);if(!b.job)return fail("Restart export");
        if(cause==0)++b.session->updates->revision;
        if(cause==1)b.session->updates->busy=true;
        if(cause==2)b.sampleRate=44100;
        b.timerCallback();b.sampleRate=48000;b.session->updates->busy=false;
        if(b.job||b.rendering||b.output!=File())return fail("Stale export");
    }
    b.showPad(*panel);
    b.prepareExport(*panel);
    if(!b.job)return fail("Conflicting export");
    auto conflict=b.job->destination();
    if(!conflict.create().wasOk())return fail("Create conflicting output");
    TemporaryFile removeConflict(File(),conflict);
    for(int i=0;i<1000&&b.rendering;++i)b.timerCallback();
    if(b.output!=File()||!conflict.existsAsFile()||conflict.getSize()!=0||b.rendering)
        return fail("Conflicting file was overwritten");
    b.prepareExport(*panel);
    for(int i=0;i<1000&&b.rendering;++i)b.timerCallback();
    if(!b.outputReady())return fail(b.status);
    TemporaryFile cleanup(File(),b.output);
    Clip output;
    if(output.load(b.output).isNotEmpty()||output.pcm.getNumSamples()!=144000||output.pcm.getMagnitude(0,512)<=0)
        return fail("Exported audio");
    ui.invoke("Folder");ui.invoke("Drag to Playlist");
    ui.drag->beginDrag(*ui.drag);
    if(!b.status.contains("Could not start")||ui.os.revealed!=b.output||ui.os.dragged!=b.output)
        return fail("Export actions");
    ui.os.acceptDrag=true;ui.drag->beginDrag(*ui.drag);
    if(!b.status.contains("Mute"))return fail("Export drag");
    auto exported=b.output;
    b.restoring=true;
    if(b.outputReady())return fail("Restore racing drag");
    b.restoring=false;
    b.session->updates->busy=true;
    if(b.outputReady())return fail("Analysis racing drag");
    b.session->updates->busy=false;
    b.output=file.getFile().getSiblingFile("nonexistent-"+Uuid().toString()+".wav");
    if(b.outputReady()||b.output!=File())return fail("Missing output");
    b.output=exported;b.sampleRate=44100;
    if(b.outputReady())return fail("Stale output rate");
    b.sampleRate=48000;b.output=exported;
    ++b.session->updates->revision;
    if(b.outputReady())return fail("Stale output revision");
    b.output=exported;b.timerCallback();
    if(b.output!=File()||!exported.existsAsFile())return fail("Keep previous WAV");
    {
        const auto base=file.getFile().getSiblingFile("Virgil-"+Uuid().toString());
        struct Cleanup {File file;~Cleanup(){file.deleteRecursively();}} cleanup{base};
        const auto audio=base.getChildFile("First/Audio");
        const auto other=base.getChildFile("Second/Audio");
        ui.os.projectFolder=audio;
        ui.invoke("Project Audio");
        auto close=[&]{
            b.show();
            b.window->closeButtonPressed();
            b.window->closeButtonPressed();
            b.timerCallback();
        };
        auto finish=[&]{
            for(int i=0;i<1000&&b.rendering;++i)b.timerCallback();
            return b.outputReady()&&b.playlist->isVisible()&&b.playlist->isAlwaysOnTop();
        };
        auto count=[&]{return audio.getNumberOfChildFiles(File::findFiles,"*.wav");};
        b.running=true;close();
        if(b.job||!b.playlist->isVisible()||b.request!=Bridge::Request::waiting)return fail("Wait for FL");
        auto* cancel=dynamic_cast<Button*>(b.playlist->getChildComponent(0));
        cancel->onClick();
        b.running=false;b.timerCallback();
        if(b.request!=Bridge::Request::idle||b.job||audio.exists())return fail("Cancel queued render");
        b.recording=true;close();b.recording=false;
        b.setNonRealtime(true);b.timerCallback();b.setNonRealtime(false);
        b.session->updates->busy=true;b.timerCallback();b.session->updates->busy=false;
        b.audio.run([&]{b.timerCallback();});
        if(b.job||audio.exists())return fail("Unsafe queued export");
        b.timerCallback();
        if(!b.job||!finish()||b.output.getParentDirectory()!=audio||count()!=1||b.cache.hasProperty("renderFolder")||
           b.cache["lastProjectWav"].toString()!=b.output.getFileName()||!project::knownRender(audio,b.lastProjectWav))
            return fail("Automatic project Audio");
        auto first=b.output;
        close();
        if(b.job||b.output!=first||count()!=1||!b.playlist->isVisible())return fail("Duplicate unchanged render");
        ui.os.acceptDrag=false;ui.drag->beginDrag(*ui.drag);
        if(!b.playlist->isVisible())return fail("Lost failed drag");
        ui.os.acceptDrag=true;ui.drag->beginDrag(*ui.drag);
        if(b.playlist->isVisible()||!first.existsAsFile())return fail("Drag did not hide pad");
        ++b.session->updates->revision;
        close();
        if(!finish()||b.output==first||!first.existsAsFile()||count()!=2)return fail("Revision did not create new WAV");
        ui.os.projectFolder=other;
        close();
        if(!b.job)return fail("Save As did not redirect");
        ui.os.projectFolder=audio;
        if(finish()||other.getNumberOfChildFiles(File::findFilesAndDirectories,"*")!=0)return fail("Save As during export");
        for(int mode=0;mode<2;++mode){
            close();
            if(!b.job)return fail("Expected queued job");
            if(mode==0)b.recording=true;else b.setNonRealtime(true);
            b.timerCallback();b.recording=false;b.setNonRealtime(false);
            if(b.job||b.output!=File()||count()!=2)return fail("Unsafe automatic publish");
        }
        ui.os.projectFolder=File();
        close();
        if(b.request!=Bridge::Request::folder||!choose->isVisible())return fail("Unknown project");
        ui.os.projectFolder=base.getChildFile("blocked");
        if(ui.os.projectFolder.create().failed())return fail("Blocked folder fixture");
        close();
        if(b.job||!choose->isVisible()||b.request!=Bridge::Request::folder)return fail("Retry failed creation");
        ui.os.projectFolder=File();
        ui.os.choice=other;choose->onClick();
        if(!b.job||!finish()||b.output.getParentDirectory()!=other||!b.folderChosen)return fail("Choose from pad");
        b.renderFolder=base.getChildFile("gone");
        if(b.destinationFor(true)!=File())return fail("Missing custom folder");
        b.renderFolder=File("C:\\");
        if(b.destinationFor(true)!=File())return fail("Invalid custom root");
        b.renderFolder=other;ui.os.projectFolder=other;b.folderChosen=false;
        if(b.destinationFor(true)!=other)return fail("Confirmed project directory");
        ui.os.projectFolder=File();
        b.folderChosen=false;close();
        if(b.job||b.request!=Bridge::Request::folder)return fail("Unconfirmed custom folder from state");
        ui.invoke("Render folder");
        if(b.job||!b.folderChosen||b.request!=Bridge::Request::idle)return fail("Confirm existing folder and reuse");
        b.folderChosen=false;close();
        ui.os.projectFolder=audio;ui.invoke("Project Audio");b.timerCallback();
        if(!b.job||!finish()||count()!=3)return fail("Retry automatic project");
        auto lost=b.output;
        if(!lost.deleteFile())return fail("Remove disposable export");
        close();
        if(!b.job||!finish()||b.output==lost||count()!=3)return fail("Recover missing WAV on close");
        b.clearOutput();
        b.renderFolder=file.getFile().getParentDirectory();b.folderChosen=true;
        puts("PASS  close, wait, cancel, retry, reuse, revised audio, project change, floating drag");
    }
    b.prepareToPlay(44100,512);
    if(process()!=0||b.route!=Route::waiting)return fail("Waiting for rate");
    if(b.ready())return fail("Stale renderer");
    b.prepareExport(*panel);if(b.rendering)return fail("Wrong export rate");
    b.sampleRate=0;b.timerCallback();b.sampleRate=44100;
    b.running=true;b.timerCallback();b.running=false;
    b.session->updates->busy=true;b.timerCallback();b.session->updates->busy=false;
    b.audio.run([&]{b.timerCallback();});
    if(b.session->renderRate!=48000)return fail("Unsafe rate switch");
    b.timerCallback();
    if(b.session->renderRate!=44100||b.preview)return fail("Refresh output rate");
    b.prepareToPlay(48000,512);b.timerCallback();
    ui.invoke("Save edits");
    MemoryBlock state;b.getStateInformation(state);
    b.prepareExport(*panel);
    b.setStateInformation(state.getData(),int(state.getSize()));b.timerCallback();
    if(b.rendering||!b.hasPending()||!b.session)return fail("Cancel export before restore");
    b.audio.run([&]{b.setStateInformation(state.getData(),int(state.getSize()));b.timerCallback();});
    if(!b.hasPending()||!b.session)return fail("Restore during render callback");
    b.timerCallback();
    if(b.session||!b.clip||!b.editors.stored()||b.hasPending())return fail("Restore after callback");
    b.prepareToPlay(44100,512);b.setAutoFL(true);b.connect();
    if(!b.session||!b.editorShown)return fail("Reopen saved edits");
    if(!waitForUI([&]{return b.linked();})||b.preview||!b.automatic.autoLinked)
        return fail("No auto link after restoring known anchor");
    b.setAutoFL(false);
    puts("PASS  automatic menu, port retry, explicit unlink, timeout and restored transport");
    b.modules[1]=file.getFile();
    b.chooseEditor(Tool::melodyne);
    if(b.session||b.editors.selected!=Tool::melodyne||!b.editors.stored())return fail("Recoverable editor switch");
    b.chooseEditor(Tool::vovious);
    if(!b.session||b.editors.selected!=Tool::vovious)return fail("Return to first editor");
    const auto uid=b.session->uid;
    const auto original=b.clip;
    const auto anchor=b.anchorSeconds.load();
    const auto module=b.module();
    auto* active=b.session.get();
    b.running=true;b.reconnect();b.running=false;
    b.recording=true;b.reconnect();b.recording=false;
    b.setNonRealtime(true);b.reconnect();b.setNonRealtime(false);
    b.audio.run([&]{b.reconnect();});
    if(b.session.get()!=active)return fail("Reconnect during playback");
    if(!waitForUI([&]{return b.ready()&&ui.find("Reconnect")->isVisible();}))
        return fail("Reconnect unavailable");
    ui.invoke("Copy info");
    if(b.session->editorVersion.isEmpty()||!ui.os.copied.contains(b.session->editorVersion))
        return fail("Missing editor version");
    ui.invoke("Reconnect");
    if(!b.session||b.session->uid!=uid||b.clip!=original||b.anchorSeconds!=anchor||
       !b.editorShown||b.preview||!b.editors.stored())return fail("Lost edits on reconnect");
    b.module()=file.getFile(); // wrong module after saving a valid document
    b.reconnect();
    if(b.session||!b.editors.stored()||!b.protectedSource()||!b.status.contains("retained"))
        return fail("Reconnect failed without protecting the document");
    MemoryBlock retained;
    b.getStateInformation(retained);
    EditorState parsed;
    if(!parsed.read(ValueTree::readFromData(retained.getData(),retained.getSize()))||
       parsed.current().archive!=b.editors.current().archive||parsed.current().uid!=uid)
        return fail("Failed reconnect changed the saved archive");
    b.module()=module;
    b.connect();
    if(!b.session||b.session->uid!=uid||b.clip!=original)return fail("Retry after failed reconnect");
    puts("PASS  reconnect, protected archive and retry");
    TemporaryFile additional(".wav");
    if(marker(source,additional.getFile()).isNotEmpty())return fail("Second source fixture");
    if(!waitForUI([&]{return b.canNext();}))return fail("Next file unavailable");
    b.audio.run([&]{b.nextFile(additional.getFile(),"Open");});
    if(b.clip!=original||!b.history.empty())return fail("Switch while renderer in use");
    b.session->transport.start();
    if(b.canNext())return fail("Switch while playing solo");
    b.session->transport.stop();
    b.setAutoFL(true);
    if(!waitForUI([&]{return b.inbox.active();}))return fail("Rearm automatic next");
    {
        Bridge another(&defaults);
        b.timerCallback();
        if(b.inbox.active())return fail("Ambiguous active instance");
    }
    b.timerCallback();
    if(flimport::Sender::send(GetCurrentProcessId(),additional.getFile().getFullPathName().toWideCharPointer())
       !=flimport::Result::sent)return fail("Send next via FL");
    b.timerCallback();
    if(!b.session||b.session->uid==uid||b.anchorSeconds!=-1||b.preview||b.history.size()!=1||
       b.clip->file!=additional.getFile())return fail("Second real ARA document");
    const auto secondUid=b.session->uid;
    if(!waitForUI([&]{return b.canNext();}))return fail("Second source analysis");
    b.anchorSeconds=3.25;
    MemoryBlock two;
    b.getStateInformation(two);
    b.setStateInformation(two.getData(),int(two.getSize()));b.timerCallback();
    if(b.session||b.history.size()!=1||b.editors.current().uid!=secondUid)return fail("Restore second ARA archive");
    b.nextFile(file.getFile(),"Recall");
    if(!b.session||b.session->uid!=uid||b.anchorSeconds!=anchor)return fail("First archive lost");
    if(!waitForUI([&]{return b.canNext();}))return fail("First archive recall");
    b.nextFile(additional.getFile(),"Recall");
    if(!b.session||b.session->uid!=secondUid||b.anchorSeconds!=3.25||b.history.size()!=1)
        return fail("Second archive lost");
    b.setAutoFL(false);
    puts("PASS  two real ARA documents, automatic FL reuse and round trip");
    puts("PASS  real editor export");
    b.setPlayHead(nullptr);
    return 0;
}
