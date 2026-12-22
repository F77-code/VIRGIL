#pragma once
#include "Session.h"
#include <mutex>
#include "DropPad.h"
#include "PlaylistExport.h"
#include "WindowsTransport.h"
#include "WindowsImport.h"
#include "AutoFL.h"
#include "WindowsSpace.h"
#include "WindowsProject.h"
namespace virgil {
// Keep OS dialogs, clipboard and file transfers separate from editor decisions.
struct DesktopActions {
    project::Location location;
    virtual ~DesktopActions()=default;
    virtual void browse(FileChooser& chooser,int flags,std::function<void(File)> done){
        chooser.launchAsync(flags,[done=std::move(done)](const FileChooser& fc){done(fc.getResult());});
    }
    virtual void copy(String text){SystemClipboard::copyTextToClipboard(text);}
    virtual void reveal(File file){file.revealToUser();}
    virtual File projectAudio(const File& source,const String& previous,File* suggestion=nullptr){
        return location.audioFolder(source,previous,suggestion);
    }
    virtual bool drag(File file,Component& source){
        return DragAndDropContainer::performExternalDragDropOfFiles({file.getFullPathName()},false,&source);
    }
};

struct Bridge final : AudioProcessor, private Timer {
    std::unique_ptr<DesktopActions> desktop=std::make_unique<DesktopActions>();
    AutoFL automatic;
    std::unique_ptr<flimport::Marker> activeInstance;
    explicit Bridge(FLPreferences* prefs=nullptr)
        :AudioProcessor(BusesProperties().withInput("Input",AudioChannelSet::stereo(),true)
                                         .withOutput("Output",AudioChannelSet::stereo(),true)),automatic(prefs){
        if(prefs)activeInstance=std::make_unique<flimport::Marker>(L"Active",GetCurrentProcessId());
        // FL hides non-automatable parameters. Only the immutable name is
        // used for routing. Changing its value cannot initiate a command.
        addParameter(new AudioParameterFloat(ParameterID{"transportLink",1},"VLink "+String(int(instanceKey)),
            NormalisableRange<float>(0,1),0));
        startTimerHz(15);
    }
    ~Bridge() override {stopTimer(); inbox.close(); playlist.reset(); job.reset(); closeSession();}
    const String getName() const override{return JucePlugin_Name;}
    bool isBusesLayoutSupported(const BusesLayout& l)const override {
        auto a=l.getMainInputChannelSet();
        return a==l.getMainOutputChannelSet() && (a==AudioChannelSet::mono()||a==AudioChannelSet::stereo());
    }
    bool acceptsMidi()const override{return false;}
    bool producesMidi()const override{return false;}
    double getTailLengthSeconds()const override{return 0;}
    int getNumPrograms()override{return 1;}
    int getCurrentProgram()override{return 0;}
    void setCurrentProgram(int)override{}
    const String getProgramName(int)override{return {};}
    void changeProgramName(int,const String&)override{}
    bool hasEditor()const override{return true;}
    AudioProcessorEditor* createEditor()override;
    void prepareToPlay(double rate,int)override{
        if(sampleRate.exchange(rate)!=rate){position=-1;preview=false;}
    }
    void releaseResources()override{running=false;}

    std::shared_ptr<Clip> clip;
    std::unique_ptr<Session> session;
    std::atomic<double> sampleRate{0},bpm{120};
    std::atomic<int64_t> position{-1};
    std::atomic<double> anchorSeconds{-1};
    std::atomic<bool> preview{false},running{false};
    std::atomic<bool> recording{false};
    const uint32_t instanceKey=uint32_t(Random::getSystemRandom().nextInt(0x0fffffff))+1;
    WindowsTransport outbound;
    int confirmation=0,blockedTicks=0;
    SongCommand sent;
    bool linked()const{return session&&session->transport.link.active();}
    void unlinkFL(){
        if(session)session->transport.link.reset(false);
        automatic.autoLinked=false;
        outbound.close();confirmation=blockedTicks=0;
    }
    void enableLink(bool byDefault){
        automatic.autoLinked=byDefault;
        session->transport.stop();
        session->transport.link.reset(true);
        status="Select SONG in FL. Use Edit on a separate vocal insert to hear changes.";
    }
    void toggleLink(){
        if(linked()){automatic.paused=true;unlinkFL();status="Editor controls local playback";return;}
        if(!ready()||anchorSeconds<0){status="Connect and set Song start first.";return;}
        if(!outbound.open()){status="Cannot open VIRGIL Send. Click Create ports and set MIDI input in FL.";return;}
        enableLink(false);
    }
    void dispatchLink(){
        if(!linked())return;
        auto& link=session->transport.link;
        if(!ready()||!editorShown||recording||isNonRealtime()){
            link.reset(true);confirmation=0;return;
        }
        const auto song=legacyAnchor(position.load(),sampleRate.load());
        if(confirmation>0){
            bool arrived=sent.action==Action::stop?!running:
                std::abs(song-sent.ms/1000.)<(running?0.5:0.03);
            if(sent.action==Action::play)arrived=arrived&&running;
            if(sent.action==Action::stopAt)arrived=arrived&&!running;
            if(arrived){confirmation=0;status="FL transport confirmed";}
            else if(--confirmation==0){
                if(automatic.autoLinked){automatic.paused=true;unlinkFL();}
                status="No FL response. Check SONG, MIDI input, script and Playlist length.";
                return;
            }
        }
        if(!outbound.ready()){
            if(++blockedTicks>=15){automatic.paused=true;unlinkFL();status="MIDI port stalled. Check MIDI settings and relink.";}
            return;
        }
        blockedTicks=0;
        const auto command=link.take(anchorSeconds.load(),song,session->renderFrames/session->renderRate);
        if(command.action==Action::none)return;
        if(!outbound.send(command,instanceKey)){
            automatic.paused=true;unlinkFL();status="MIDI send failed. Check VIRGIL Send and relink.";return;
        }
        confirmation=24;sent=command;
        status="Waiting for FL transport";
    }
    RendererGate audio;
    std::atomic<Route> route{Route::input};
    std::atomic<bool> loading{false}, editorShown{false};
    std::atomic<uint64_t> stoppedBlocks{0}, songBlocks{0}, audibleBlocks{0};
    File renderFolder;
    String lastProjectWav;
    // An empty override means "follow the current project", never a cached path.
    bool renderOnClose=true,folderChosen=false;
    enum class Request {idle,waiting,folder};
    Request request=Request::idle;
    std::unique_ptr<FileChooser> folderPicker;
    bool autoConnect=false;
    String status="Drop one WAV here or choose Open WAV", origin;
    File output;
    std::unique_ptr<PlaylistExport> job;
    std::unique_ptr<PlaylistPad> playlist;
    bool advancing=false;
    void clearOutput(){
        output=File();
        if(playlist&&request==Request::idle)playlist->setVisible(false);
    }
    bool hasPending(){
        std::lock_guard lock(stateMutex);
        return pending.isValid();
    }
    std::array<File,2> modules;
    EditorState editors;
    int seenRevision=0;
    bool invalidState=false, switching=false;
    bool observedProject=false;
    // Only the active file owns PCM, a window and an ARA document.
    static constexpr int maxFiles=32;
    std::vector<ValueTree> history;
    uint64_t fileRevision=0;
    bool protectedSource()const{return invalidState||session||editors.stored()||!history.empty();}
    bool canNext()const{
        return clip&&!unavailable()&&!running&&!recording&&!isNonRealtime()&&request==Request::idle
            &&(!session||(ready()&&!session->transport.requested()));
    }
    flimport::Receiver inbox;
    bool canReceive()const{return !clip&&!protectedSource()&&!unavailable();}
    void toggleReceive(bool allowNext=false){
        if(inbox.active()){
            automatic.waiting=false;automatic.cancelled=true;
            automatic.count(false);
            inbox.close();status="FL import cancelled.";return;
        }
        if(!canReceive()&&!(allowNext&&canNext())){status="Stop playback and wait for the editor. Source protected.";return;}
        status=inbox.arm()?"Right-click the sample waveform in FL and choose VIRGIL.":
                           "Cannot receive. Cancel Receive FL on the other instance first.";
    }
    void receiveFile(){
        std::wstring path;
        if(!inbox.take(path))return;
        automatic.waiting=false;
        if(!(clip?canNext():canReceive())){status="Import skipped. Source protected.";return;}
        if(!flimport::supported(path)){status="Choose one local WAV or Ogg file.";return;}
        const File file(String(path.c_str()));
        if(clip)nextFile(file,"FL menu");
        else load(file,"FL menu",true);
    }
    void setAutoFL(bool enabled){
        if(!automatic.prefs||!automatic.prefs->change(enabled)){
            status="Could not save Auto FL for this Windows user.";return;
        }
        automatic.cancelled=false;automatic.paused=false;automatic.retry=0;
        status=enabled?"Auto FL enabled for this Windows user.":"Auto FL off. Use Receive FL and Link FL manually.";
        updateAutoFL();
    }
    void updateAutoFL(){
        auto& a=automatic;
        if(!a.enabled()){
            if(a.waiting)inbox.close();
            if(a.autoLinked)unlinkFL();
            a.reset();
            return;
        }
        a.count(!a.cancelled&&validHz(sampleRate.load())&&
                (canReceive()||(a.prefs->instances==1&&canNext())));
        if(a.waiting&&!a.unique()){inbox.close();a.waiting=false;}
        if(running||recording||isNonRealtime()||unavailable())return;
        if(a.unique()&&!inbox.active())a.waiting=inbox.arm();
        if(!a.portsChecked){
            a.portsChecked=true;
            if(!outbound.setup())status="Auto FL: MIDI unavailable. Use local playback or check Create ports.";
        }
        if(a.paused||linked()||!ready()||anchorSeconds<0||editors.selected!=Tool::vovious||
           session->transport.requested())return;
        // A newly requested pair may take a moment to appear in WinMM.
        if(a.retry++%5!=0)return;
        if(outbound.open())enableLink(true);
        else if(a.retry>=31){
            a.paused=true;
            status="Auto FL: cannot open VIRGIL Send. Check MIDI, then click Link FL.";
        }
    }
    File& module(){return modules[size_t(editors.selected)];}
    String name()const{return nameOf(editors.selected);}
    std::mutex stateMutex;
    ValueTree cache{"Virgil1"},pending;
    void editorSpace(){
        if(!editorShown||!ready()||recording||isNonRealtime())return;
        auto& t=session->transport;
        if(t.requested())t.stop();
        else if(linked()){
            if(running)t.link.pause();
            else t.link.start();
        }else if(!running)t.start();
    }
    struct Window:DocumentWindow {
        Bridge& owner;
        WindowsSpace space;
        Window(Bridge& bridge,String title):DocumentWindow("VIRGIL   /   "+title,Colours::black,DocumentWindow::closeButton),owner(bridge){
            setUsingNativeTitleBar(true);
        }
        void closeButtonPressed()override{
            if(!owner.editorShown)return;
            owner.editorShown=false;
            owner.session->transport.stop();
            owner.session->transport.link.reset(owner.linked());
            setVisible(false);
            if(owner.renderOnClose&&!owner.unavailable())
                owner.request=Request::waiting;
        }
    };
    std::unique_ptr<Window> window;
    void closeSession(){
        cancelRequest();
        preview=false;editorShown=false;
        unlinkFL();
        // All normal transitions already own the suspended gate. The host
        // must also retire processBlock before destroying this processor.
        [[maybe_unused]] const bool safe=audio.trySuspend();
        jassert(safe);
        window.reset();session.reset();
        route=Route::input;
    }
    bool unavailable()const{return switching||rendering||restoring||loading||invalidState;}
    bool ready()const{
        return session&&!unavailable()&&!session->updates->busy&&session->renderRate==sampleRate.load();
    }
    void processBlock(AudioBuffer<float>& input,MidiBuffer&)override{
        ScopedNoDenormals no;
        auto* ph=getPlayHead();
        auto info=ph?ph->getPosition():Optional<AudioPlayHead::PositionInfo>{};
        auto at=info?info->getTimeInSamples():Optional<int64>{};
        const bool play=info && info->getIsPlaying();
        recording=info && info->getIsRecording();
        if(info&&info->getBpm())bpm=*info->getBpm();
        position=at?int64_t(*at):-1;running=play;
        (play?songBlocks:stoppedBlocks).fetch_add(1,std::memory_order_relaxed);
        audio.run([&]{
            if(loading||session->updates->busy||sampleRate!=session->renderRate){
                route=Route::waiting;return;
            }
            if(!info){
                route=Route::missingPosition;return;
            }
            if(!play&&!editorShown&&!session->transport.requested()){
                route=Route::input;return;
            }
            const auto next=routeAudio(*session,input,play,!isNonRealtime(),preview.load(),
                                       at.hasValue(),position.load(),frameAt(anchorSeconds.load(),session->renderRate));
            route=next;
            if((next==Route::editor||next==Route::local||next==Route::edit)
                &&session->bus.getMagnitude(0,session->bus.getNumSamples())>1.0e-6f)
                audibleBlocks.fetch_add(1,std::memory_order_relaxed);
        });
    }
    ValueTree currentState()const{
        ValueTree v("Virgil2");
        if(clip){
            v.setProperty("path",clip->file.getFullPathName(),nullptr);
            v.setProperty("samples",clip->pcm.getNumSamples(),nullptr);
            v.setProperty("channels",clip->pcm.getNumChannels(),nullptr);
            v.setProperty("rate",clip->rate,nullptr);
            v.setProperty("start",juce::int64(frameAt(anchorSeconds.load(),clip->rate)),nullptr);
            v.setProperty("startSeconds",anchorSeconds.load(),nullptr);
        }
        editors.write(v);
        if(renderFolder!=File())v.setProperty("renderFolder",renderFolder.getFullPathName(),nullptr);
        if(lastProjectWav.isNotEmpty())v.setProperty("lastProjectWav",lastProjectWav,nullptr);
        v.setProperty("renderOnClose",renderOnClose,nullptr);
        v.setProperty("autoConnect",autoConnect,nullptr);
        return v;
    }
    // A flat list avoids nested histories. Reuse inactive archives between
    // saves and replace only the first child while holding the cache lock.
    uint64_t cachedRevision=0;
    void remember(){
        if(invalidState)return;
        auto v=currentState();
        std::lock_guard lock(stateMutex);
        if(pending.isValid())return;
        if(history.empty()){cache=v;return;}
        if(!cache.hasType("Virgil3")||cachedRevision!=fileRevision){
            cache=ValueTree("Virgil3");
            for(auto& item:history){
                if(item.getParent().isValid())item=item.createCopy();
                cache.addChild(item,-1,nullptr);
            }
            cachedRevision=fileRevision;
        }else cache.removeChild(0,nullptr);
        cache.addChild(v,0,nullptr);
    }
    bool unpack(ValueTree& root){
        ++fileRevision;
        history.clear();
        if(!root.hasType("Virgil3"))return true;
        if(root.getNumChildren()<2||root.getNumChildren()>maxFiles)return false;
        StringArray paths;
        EditorState checked;
        for(auto item:root){
            const auto path=ClipTarget::localPath(item["path"].toString());
            if(!item.hasType("Virgil2")||path.isEmpty()||paths.contains(path,true)||!checked.read(item))return false;
            paths.add(path);
        }
        for(int i=1;i<root.getNumChildren();++i)history.push_back(root.getChild(i));
        root=root.getChild(0);
        return true;
    }
    static double savedStart(const ValueTree& v){
        const auto seconds=v.hasProperty("startSeconds")?double(v["startSeconds"]):
            legacyAnchor((juce::int64)v.getProperty("start",-1),double(v["rate"]));
        return std::isfinite(seconds)&&seconds>=0?seconds:-1.0;
    }
    static bool matches(const Clip& c,const ValueTree& v){
        return c.pcm.getNumSamples()==int(v["samples"])&&c.rate==double(v["rate"])&&
               c.pcm.getNumChannels()==int(v["channels"]);
    }
    bool snapshot(){
        if(!ready()||!audio.trySuspend())return false;
        const ScopedValueSetter<bool> guard(switching,true);
        const auto result=captureState();
        audio.resume();
        return result;
    }
    bool captureState(){
        if(session->updates->busy)return false;
        MemoryBlock data,plugin;
        if(!session->document->getDocumentController().storeObjectsToArchive(reinterpret_cast<ARAArchiveWriterHostRef>(&data),nullptr)
           ||!data.getSize())return false;
        session->instance->getStateInformation(plugin);
        auto& current=editors.current();
        current.archive.swapWith(data);current.plugin.swapWith(plugin);
        current.id=session->archiveId;current.uid=session->uid;current.tempo=session->bpm;
        remember();return true;
    }
    void getStateInformation(MemoryBlock& out)override{
        if(MessageManager::getInstance()->isThisTheMessageThread())snapshot();
        std::lock_guard lock(stateMutex);
        MemoryOutputStream stream(out,false);cache.writeToStream(stream);
    }
    void setStateInformation(const void* ptr,int n)override{
        if(!ptr||n<=0)return;
        auto v=ValueTree::readFromData(ptr,size_t(n));
        if(!v.hasType("Virgil1")&&!v.hasType("Virgil2")&&!v.hasType("Virgil3"))return;
        std::lock_guard lock(stateMutex);
        loading=true;preview=false;pending=v;cache=v;
    }
    void timerCallback()override{
        if(restoring||switching||advancing)return;
        if(rendering){
            if(job)advanceExport();
            return;
        }
        ValueTree v;
        {
            std::lock_guard lock(stateMutex);
            if(pending.isValid() && !audio.trySuspend())return;
            v=pending;pending={};
        }
        if(automatic.prefs&&(!observedProject||v.isValid())){
            observedProject=true;
            desktop->location.observe();
        }
        if(v.isValid()){
            const ScopedValueSetter<bool> guard(restoring,true);
            inbox.close();
            automatic.reset();
            closeSession();clip.reset();clearOutput();anchorSeconds=-1;
            {std::lock_guard lock(stateMutex);loading=pending.isValid();}
            invalidState=!unpack(v);
            if(invalidState){status="Invalid file list. Archives protected.";return;}
            const auto savedFolder=ClipTarget::localPath(v["renderFolder"].toString());
            renderFolder=savedFolder.isEmpty()?File():File(savedFolder);
            lastProjectWav=v["lastProjectWav"].toString();
            folderChosen=false;
            renderOnClose=bool(v.getProperty("renderOnClose",true));
            autoConnect=bool(v.getProperty("autoConnect",false));
            invalidState=!editors.read(v);
            if(invalidState){status="Unknown editor state. Archive protected.";return;}
            const auto path=v["path"].toString();
            if(path.isEmpty()){
                invalidState=editors.stored();
                status=invalidState?"Source missing. Archive protected.":"Open a WAV";
                return;
            }
            anchorSeconds=savedStart(v);
            auto c=std::make_shared<Clip>();
            if(!File::isAbsolutePath(path)||path.startsWith("\\\\")||c->load(File(path)).isNotEmpty()
               ||!matches(*c,v)){
                invalidState=true;status="Source unavailable. Restore the original WAV and reopen the project.";
                return;
            }
            clip=c;origin="FLP";status="Source restored. Click Connect to reopen edits.";

        }
        updateAutoFL();
        if(inbox.active())receiveFile();
        if(session){
            session->document->getDocumentController().notifyModelUpdates();
            dispatchLink();
            const double hz=sampleRate.load();
            if(validHz(hz)&&hz!=session->renderRate&&!session->updates->busy&&!running&&audio.trySuspend()){
                const ScopedValueSetter<bool> guard(switching,true);
                preview=false;
                session->prepareRenderer(hz);
                audio.resume();
                clearOutput();
                status="FL rate changed. Renderer updated. Preview off.";
            }
            if(seenRevision!=session->updates->revision){
                seenRevision=session->updates->revision;
                if(output!=File()){
                    clearOutput();
                    status="Editor changed. Render again to update the WAV.";
                }
            }
            if(request==Request::waiting)waitForExport();
        }
    }
    bool rendering=false,restoring=false;
    std::unique_ptr<DropPad> pad;
    int dropCount=0;
    String lastDrop;
    void receiveDrop(const StringArray& files,String method){
        ++dropCount;
        lastDrop=method+" / "+String(files.size())+" items";
        auto before=clip;
        auto path=files.size()==1?ClipTarget::localPath(files[0]):String();
        if(files.size()!=1)status="Drop just one WAV or Ogg file.";
        else if(path.isEmpty())status="Choose a local file on a Windows drive.";
        else load(File(path),method);
        if(pad){
            if(clip!=before)pad->result(clip->file.getFileName(),autoConnect?status:"Full file imported   /   Click Connect in VIRGIL");
            else pad->result("Cannot import",status);
        }
    }
    void showPad(Component& editor){
        cancelRequest();
        if(playlist)playlist->setVisible(false);
        if(!pad)pad=std::make_unique<DropPad>([this](const StringArray& files,String method){
            receiveDrop(files,method);
        });
        pad->show(editor);
    }
    void load(const File& f,String method,bool openEditor=false) {
        if(unavailable()){status="Busy or protected. Drop again when ready.";return;}
        if(protectedSource()){status="Use Next WAV or the FL menu. Edits protected.";return;}
        auto c=std::make_shared<Clip>();
        auto err=c->load(f);if(err.isNotEmpty()){status=err;return;}
        inbox.close();
        automatic.count(false);automatic.waiting=false;
        ++fileRevision;
        clip=c;origin=method;anchorSeconds=-1;preview=false;clearOutput();
        status="Full file received. Set its song start before enabling Edit.";
        remember();
        if(autoConnect||openEditor)connect();
    }
    void nextFile(const File& file,String method){
        if(!canNext()){status="Stop playback and wait for analysis or export.";return;}
        if(clip->file==file){connect();return;}
        const auto it=std::find_if(history.begin(),history.end(),[&](const ValueTree& item){
            return item["path"].toString().equalsIgnoreCase(file.getFullPathName());
        });
        const bool returning=it!=history.end();
        if(!returning&&history.size()>=maxFiles-1){status="32 files in this instance. Use another VIRGIL.";return;}
        auto next=std::make_shared<Clip>();
        auto error=next->load(file);
        if(error.isNotEmpty()){status=error;return;}
        EditorState restored;
        restored.selected=editors.selected;
        if(returning&&(!matches(*next,*it)||!restored.read(*it))){
            status="File or archive changed. Restore the original source.";return;
        }
        const double start=returning?savedStart(*it):-1.;
        if(session&&!detachWithEdits())return;
        if(returning)history.erase(it);
        history.insert(history.begin(),currentState());
        ++fileRevision;
        inbox.close();automatic.count(false);automatic.waiting=false;
        clip=std::move(next);editors=std::move(restored);origin=method;
        anchorSeconds=start;preview=false;clearOutput();
        remember();
        connect();
    }
    void show(){
        if(!session)return;
        cancelRequest();
        if(playlist)playlist->setVisible(false);
        if(!window){
            auto* view=session->instance->createEditorIfNeeded();
            if(!view){status=name()+" did not provide an editor";return;}
            window=std::make_unique<Window>(*this,name());
            window->setContentOwned(view,true);
            window->centreWithSize(window->getWidth(),window->getHeight());
        }
        window->setVisible(true);window->toFront(true);editorShown=true;
        if(editors.selected==Tool::vovious)window->space.attach(*window,[this]{editorSpace();});
    }
    // Never discard a live document until the host has its ARA and VST3 state.
    bool detachWithEdits(){
        if(!ready()||running||recording||isNonRealtime()||!audio.trySuspend()){
            status="Stop playback and wait for the editor to be ready.";return false;
        }
        const ScopedValueSetter<bool> guard(switching,true);
        session->document->getDocumentController().notifyModelUpdates();
        if(!captureState()||hasPending()){
            audio.resume();
            status="Could not save "+name()+". Editor kept open.";return false;
        }
        closeSession();
        clearOutput();
        return true;
    }
    void reconnect(){
        if(!detachWithEdits())return;
        connect();
        if(!session)status+=" Edits retained. Retry Connect.";
    }
    void chooseEditor(Tool requested){
        if(unavailable())return;
        if(requested!=editors.selected){
            if(session&&!detachWithEdits())return;
            editors.selected=requested;
            remember();
        }
        if(clip)connect();
        else status=name()+" selected. Drop one WAV or Ogg file.";
    }
    void connect(){
        if(unavailable())return;
        if(session){show();return;}
        if(!clip){status="Open a WAV first";return;}
        const double hz=sampleRate.load();
        if(!validHz(hz)){status="Waiting for FL audio settings. Try Connect again.";return;}
        const ScopedValueSetter<bool> guard(switching,true);
        if(!module().exists())module()=findModule(editors.selected);
        if(!module().exists()){status="Click Locate and select "+fileOf(editors.selected);return;}
        auto next=std::make_unique<Session>();
        auto& current=editors.current();
        auto err=next->open(module(),clip,current.stored()?current.tempo:bpm.load(),
                            current.stored()?&current.archive:nullptr,current.id,&current.plugin,editors.selected,current.uid,hz);
        if(err.isNotEmpty()){status=name()+" / "+err;return;}
        session=std::move(next);seenRevision=session->updates->revision;automatic.retry=0;
        stoppedBlocks=0;songBlocks=0;audibleBlocks=0;
        audio.resume();
        status=name()+(current.stored()?" edits restored.":" connected via ARA.");
        if(hz!=clip->rate)status+="  "+String(int(clip->rate))+" -> "+String(int(hz))+" Hz";
        remember();show();
    }
    void ensurePlaylist(){
        if(pad)pad->setVisible(false);
        if(playlist)return;
        playlist=std::make_unique<PlaylistPad>([this](Component& source){dragOutput(source);});
        playlist->dismiss=[this]{cancelRequest();};
        playlist->selectFolder=[this]{chooseFolder(*playlist,true);};
    }
    void cancelRequest(){
        if(request==Request::idle)return;
        request=Request::idle;
        if(playlist)playlist->setVisible(false);
    }
    void chooseFolder(Component& panel,bool renderAfter){
        File initial=renderFolder;
        if(initial==File()&&clip)desktop->projectAudio(clip->file,lastProjectWav,&initial);
        if(!initial.isDirectory())initial=File::getSpecialLocation(File::userDocumentsDirectory);
        folderPicker=std::make_unique<FileChooser>("Choose a local folder for rendered WAVs",initial);
        desktop->browse(*folderPicker,FileBrowserComponent::openMode|FileBrowserComponent::canSelectDirectories,
            [this,safe=Component::SafePointer<Component>(&panel),source=clip,renderAfter](File f){
                if(!safe||!f.isDirectory()||source!=clip||unavailable())return;
                if(safe.getComponent()==playlist.get()&&request!=Request::folder)return;
                if(!project::localDisk(f)){status="Choose a local folder.";return;}
                renderFolder=f;folderChosen=true;remember();
                status="Render folder updated. Save your FL project.";
                if(renderAfter||request==Request::folder){
                    request=Request::waiting;
                    waitForExport();
                }
            });
    }
    void waitForExport(){
        if(!session||!window||unavailable())return;
        if(!ready()||running||recording||isNonRealtime()){
            ensurePlaylist();
            status=running||recording||isNonRealtime()?"Stop FL to render the vocal.":"Waiting for analysis and audio settings.";
            playlist->notice(status,false);
            if(!playlist->isVisible())playlist->show(*window);
            return;
        }
        prepareExport(*window,true);
    }
    void offerFolder(Component& panel){
        request=Request::folder;
        ensurePlaylist();
        playlist->notice(status,true);
        playlist->show(panel);
    }
    void showPlaylist(Component& panel){
        if(!job&&output==File())return;
        ensurePlaylist();
        if(job)playlist->update(clip->file.getFileName(),jmin(99,job->percent()));
        else playlist->update(output.getFileName(),100);
        playlist->show(panel);
    }
    bool outputReady(){
        if(output==File()||!session||unavailable())return false;
        session->document->getDocumentController().notifyModelUpdates();
        if(session->updates->busy||seenRevision!=session->updates->revision||
           session->renderRate!=sampleRate.load()||!output.existsAsFile()){
            clearOutput();status="WAV no longer current. Click Render WAV again.";return false;
        }
        return true;
    }
    void dragOutput(Component& source){
        if(!outputReady())return;
        if(desktop->drag(output,source)){
            if(playlist)playlist->setVisible(false);
            status="Drop on a free track. Mute the source after placing the new clip.";
        }else status="Could not start drag. Use Folder to drag the WAV manually.";
    }
    void endExport(String message){
        job.reset();
        session->transport.cancel();
        rendering=false;audio.resume();startTimerHz(15);
        if(output==File()&&playlist)playlist->setVisible(false);
        status=std::move(message);
    }
    File destinationFor(bool queued){
        if(renderFolder==File())return desktop->projectAudio(clip->file,lastProjectWav);
        if(!project::localDisk(renderFolder)||!renderFolder.isDirectory())return {};
        // An absolute path from a restored preset needs user confirmation
        // before automatic writes unless it matches the current project.
        if(queued&&!folderChosen&&renderFolder!=desktop->projectAudio(clip->file,lastProjectWav))return {};
        return renderFolder;
    }
    void prepareExport(Component& panel,bool queued=false){
        if(!session||unavailable())return;
        if(running||recording||isNonRealtime()){status="Stop FL before rendering.";return;}
        const auto folder=destinationFor(queued);
        if(folder==File()){
            status=renderFolder==File()?"Cannot identify the FLP folder.":"Confirm the custom render folder.";
            if(queued)offerFolder(panel);
            else chooseFolder(panel,true);
            return;
        }
        if(queued&&output.getParentDirectory()==folder&&outputReady()){
            request=Request::idle;
            showPlaylist(panel);
            status="WAV unchanged. Drag to Playlist.";
            return;
        }
        if(!audio.trySuspend()){status="Audio is busy. Click Render WAV again.";return;}
        request=Request::idle;
        rendering=true;preview=false;
        unlinkFL();
        session->transport.cancel();
        session->document->getDocumentController().notifyModelUpdates();
        if(session->updates->busy||session->renderRate!=sampleRate.load())
            return endExport("Wait for analysis and FL audio settings, then try again.");
        auto next=std::make_unique<PlaylistExport>();
        auto err=next->begin(folder,clip->file,session->renderRate,session->renderFrames,session->updates->revision);
        if(err.isNotEmpty()){
            endExport(err);
            if(queued)offerFolder(panel);
            return;
        }
        clearOutput();
        job=std::move(next);
        status="Preparing WAV for Playlist. Keep FL stopped.";
        showPlaylist(panel);
        startTimerHz(60);
    }
    bool exportCurrent(){
        session->document->getDocumentController().notifyModelUpdates();
        return !hasPending()&&!running&&!recording&&!isNonRealtime()&&!session->updates->busy&&
               job->matches(sampleRate.load(),session->updates->revision);
    }
    void advanceExport(){
        ScopedValueSetter<bool> guard(advancing,true);
        const auto retry="Export interrupted. Stop FL, wait for analysis and click Render WAV again.";
        if(!exportCurrent())return endExport(retry);
        if(!job->advance([this](int64_t start,int frames)->const AudioBuffer<float>&{
            session->process(start,frames);
            return session->bus;
        }))return endExport("Could not write WAV. Check free disk space.");
        if(!job->complete()){
            if(playlist)playlist->update(clip->file.getFileName(),job->percent());
            return;
        }
        if(!exportCurrent())return endExport(retry);
        if(renderFolder==File()&&job->destination().getParentDirectory()!=desktop->projectAudio(clip->file,lastProjectWav))
            return endExport("Project folder changed. Render again in the current project.");
        output=job->finish();
        if(output==File())return endExport("Could not finish WAV. Check the render folder.");
        if(output.getParentDirectory().getFileName().equalsIgnoreCase("Audio")){
            lastProjectWav=output.getFileName();
            remember();
        }
        seenRevision=session->updates->revision;
        if(playlist)playlist->update(output.getFileName(),100);
        endExport("WAV ready. F5, then drag the green button to Playlist. Save your FL project.");
    }
};
}
