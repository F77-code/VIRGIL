#include "Session.h"
#include <mutex>
#include "DropPad.h"
namespace virgil {
struct Bridge final : AudioProcessor, private Timer {
    Bridge():AudioProcessor(BusesProperties().withInput("Input",AudioChannelSet::stereo(),true)
                                           .withOutput("Output",AudioChannelSet::stereo(),true)){
        startTimerHz(15);
    }
    ~Bridge() override {stopTimer(); closeSession();}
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
    std::atomic_flag processing=ATOMIC_FLAG_INIT;
    String status="Drop one WAV here or choose Open WAV", origin;
    File output;
    std::array<File,2> modules;
    EditorState editors;
    int seenRevision=0;
    bool invalidState=false, switching=false;
    bool protectedSource()const{return invalidState||session||editors.stored();}
    File& module(){return modules[size_t(editors.selected)];}
    String name()const{return nameOf(editors.selected);}
    std::mutex stateMutex;
    ValueTree cache{"Virgil1"},pending;
    struct Window:DocumentWindow {
        explicit Window(String title):DocumentWindow("VIRGIL   /   "+title,Colours::black,DocumentWindow::closeButton){
            setUsingNativeTitleBar(true);
        }
        void closeButtonPressed()override{setVisible(false);}
    };
    std::unique_ptr<Window> window;
    void closeSession(){
        preview=false;
        while(processing.test_and_set(std::memory_order_acquire)) std::this_thread::yield();
        window.reset();session.reset();
        processing.clear(std::memory_order_release);
    }
    void processBlock(AudioBuffer<float>& input,MidiBuffer&)override{
        ScopedNoDenormals no;
        auto* ph=getPlayHead();
        auto info=ph?ph->getPosition():Optional<AudioPlayHead::PositionInfo>{};
        auto at=info?info->getTimeInSamples():Optional<int64>{};
        const bool play=info && info->getIsPlaying();
        if(info&&info->getBpm())bpm=*info->getBpm();
        position=at?int64_t(*at):-1;running=play;
        if(!play||!at||!preview.load()||processing.test_and_set(std::memory_order_acquire))return;
        if(preview.load()&&session&&!session->updates->busy && sampleRate==session->renderRate){
            auto part=overlap(*at,input.getNumSamples(),frameAt(anchorSeconds.load(),session->renderRate),session->renderFrames);
            for(int i=0;i<part.count;i+=Session::block){
                const int n=jmin(part.count-i,Session::block);
                session->process(part.local+i,n);
                for(int ch=0;ch<input.getNumChannels();++ch)
                    input.copyFrom(ch,part.offset+i,session->bus,ch,0,n);
            }
        }
        processing.clear(std::memory_order_release);
    }
    void remember(){
        if(invalidState)return;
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
        std::lock_guard lock(stateMutex);
        if(!pending.isValid())cache=v;
    }
    bool snapshot(){
        if(!session||session->updates->busy||invalidState)return false;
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
        if(MessageManager::getInstance()->isThisTheMessageThread()&&!rendering&&!restoring&&!switching)snapshot();
        std::lock_guard lock(stateMutex);
        MemoryOutputStream stream(out,false);cache.writeToStream(stream);
    }
    void setStateInformation(const void* ptr,int n)override{
        if(!ptr||n<=0)return;
        auto v=ValueTree::readFromData(ptr,size_t(n));
        if(!v.hasType("Virgil1")&&!v.hasType("Virgil2"))return;
        std::lock_guard lock(stateMutex);
        preview=false;pending=v;cache=v;
    }
    void timerCallback()override{
        if(restoring||rendering||switching)return;
        ValueTree v;
        {std::lock_guard lock(stateMutex);v=pending;pending={};}
        if(v.isValid()){
            const ScopedValueSetter<bool> guard(restoring,true);
            closeSession();clip.reset();output=File();anchorSeconds=-1;
            invalidState=!editors.read(v);
            if(invalidState){status="Unknown editor state. Archive protected.";return;}
            const auto path=v["path"].toString();
            if(path.isEmpty()){
                invalidState=editors.stored();
                status=invalidState?"Source missing. Archive protected.":"Open a WAV";
                return;
            }
            auto seconds=v.hasProperty("startSeconds")?double(v["startSeconds"]):
                legacyAnchor((juce::int64)v.getProperty("start",-1),double(v["rate"]));
            anchorSeconds=std::isfinite(seconds)&&seconds>=0?seconds:-1.0;
            auto c=std::make_shared<Clip>();
            if(!File::isAbsolutePath(path)||path.startsWith("\\\\")||c->load(File(path)).isNotEmpty()
               ||c->pcm.getNumSamples()!=int(v["samples"])||c->rate!=double(v["rate"])||c->pcm.getNumChannels()!=int(v["channels"])){
                invalidState=true;status="Source unavailable. Restore the original WAV and reopen the project.";
                return;
            }
            clip=c;origin="FLP";status="Source restored. Click Connect to reopen edits.";

        }
        if(session){
            session->document->getDocumentController().notifyModelUpdates();
            const double hz=sampleRate.load();
            if(validHz(hz)&&hz!=session->renderRate&&!session->updates->busy&&!running&&stopPreview()){
                const ScopedValueSetter<bool> guard(switching,true);
                session->prepareRenderer(hz);
                output=File();
                status="FL rate changed. Renderer updated. Preview off.";
            }
            if(seenRevision!=session->updates->revision){seenRevision=session->updates->revision;output=File();}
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
            if(clip!=before)pad->result(clip->file.getFileName(),"Full file imported   /   Click Connect in VIRGIL");
            else pad->result("Cannot import",status);
        }
    }
    void showPad(Component& editor){
        if(!pad)pad=std::make_unique<DropPad>([this](const StringArray& files,String method){
            receiveDrop(files,method);
        });
        pad->show(editor);
    }
    void load(const File& f,String method) {
        {std::lock_guard lock(stateMutex);
         if(pending.isValid()||restoring||rendering||switching){status="Busy. Drop again when ready.";return;}}
        if(protectedSource()){status="Use a new instance for a different source. Edits protected.";return;}
        auto c=std::make_shared<Clip>();
        auto err=c->load(f);if(err.isNotEmpty()){status=err;return;}
        clip=c;origin=method;anchorSeconds=-1; output=File();
        status="Full file received. Set its song start before enabling Edit.";
        remember();
    }
    void show(){
        if(!session)return;
        if(!window){
            auto* view=session->instance->createEditorIfNeeded();
            if(!view){status=name()+" did not provide an editor";return;}
            window=std::make_unique<Window>(name());
            window->setContentOwned(view,true);
            window->centreWithSize(window->getWidth(),window->getHeight());
        }
        window->setVisible(true);window->toFront(true);
    }
    void chooseEditor(Tool requested){
        if(invalidState||switching||rendering||restoring)return;
        {std::lock_guard lock(stateMutex);if(pending.isValid())return;}
        if(requested!=editors.selected){
            ScopedValueSetter<bool> guard(switching,true);
            if(session){
                if(running||session->updates->busy){
                    status="Stop FL and wait for analysis before switching.";return;
                }
                if(!stopPreview()||!snapshot()){
                    status="Could not save "+name()+". Editor kept open.";return;
                }
                closeSession();
            }
            editors.selected=requested;
            output=File();
            remember();
        }
        if(clip)connect();
        else status=name()+" selected. Drop one WAV or Ogg file.";
    }
    void connect(){
        if(invalidState||switching||rendering||restoring)return;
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
        session=std::move(next);seenRevision=0;
        status=name()+(current.stored()?" edits restored.":" connected via ARA.");
        if(hz!=clip->rate)status+="  "+String(int(clip->rate))+" -> "+String(int(hz))+" Hz";
        remember();show();
    }
    bool stopPreview(){
        preview=false;
        if(processing.test_and_set(std::memory_order_acquire))return false;
        processing.clear(std::memory_order_release);return true;
    }
    void render(){
        if(!session||session->renderRate!=sampleRate.load()||session->updates->busy||running||!stopPreview()){status="Stop FL and wait for analysis before rendering";return;}
        ScopedValueSetter<bool> guard(rendering,true);
        auto folder=File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("VIRGIL Renders");
        if(folder.createDirectory().failed()){status="Cannot create render folder";return;}
        auto target=folder.getNonexistentChildFile(clip->file.getFileNameWithoutExtension()+"-virgil",".wav",false);
        TemporaryFile tmp(target);
        auto stream=tmp.getFile().createOutputStream();
        if(!stream){status="Cannot write WAV";return;}
        auto writer=std::unique_ptr<AudioFormatWriter>(WavAudioFormat().createWriterFor(stream.get(),session->renderRate,2,32,{},0));
        if(!writer){status="WAV writer failed";return;}
        stream.release();
        const auto length=session->renderFrames;
        for(int64_t i=0;i<length;i+=Session::block){
            int n=int(jmin<int64_t>(Session::block,length-i));
            session->process(i,n);
            if(!writer->writeFromAudioSampleBuffer(session->bus,0,n)){status="Render failed";return;}
        }
        if(!writer->flush()){status="WAV flush failed";return;}
        writer.reset();
        if(target.exists()||!tmp.overwriteTargetFileWithTemporary()){status="Could not finalise WAV";return;}
        output=target;status="Rendered to Documents / VIRGIL Renders. Drag WAV to Playlist.";
    }
};
}
namespace virgil {
struct DragButton final : TextButton {
    Bridge& p;
    bool started=false;
    DragButton(Bridge& b):TextButton("Drag WAV"),p(b){}
    void mouseDown(const MouseEvent& e)override {started=false;TextButton::mouseDown(e);}
    void mouseDrag(const MouseEvent& e)override{
        if(started||e.getDistanceFromDragStart()<5||!p.output.existsAsFile())return;
        started=DragAndDropContainer::performExternalDragDropOfFiles({p.output.getFullPathName()},false,this);
    }
};
class Panel final : public AudioProcessorEditor, public ClipTarget,private Timer {
    Bridge& p;
    Colour mint{0xff78eed1},base{0xff13171e},muted{0xff9caab9};
    TextButton open{"Open WAV"},locate{"Locate"},connect{"Connect"},set{"At cursor"},edit{"Edit"},save{"Save edits"},render{"Render WAV"},folder{"Folder"},report{"Copy info"};
    DragButton drag;
    TextEditor seconds;
    std::unique_ptr<FileChooser> picker;
    TextButton drop{"Drop pad"},vovious{"Vovious"},melodyne{"Melodyne"};
    const Clip* plotted=nullptr;
    Path wave;
    void choose(bool plugin){
        auto target=p.editors.selected;
        picker=std::make_unique<FileChooser>(plugin?"Select "+fileOf(target):"Open vocal WAV",
             plugin?File::getSpecialLocation(File::globalApplicationsDirectory).getChildFile("Common Files/VST3"):File(),
             plugin?"*.vst3":"*.wav;*.ogg");
        picker->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles|
                            (plugin?FileBrowserComponent::canSelectDirectories:0),
            [safe=Component::SafePointer<Panel>(this),plugin,target](const FileChooser& fc){
                auto f=fc.getResult();if(!safe||!f.exists())return;
                if(plugin){
                    if(target!=safe->p.editors.selected||safe->p.session)return;
                    if(!f.getFileName().equalsIgnoreCase(fileOf(target))){safe->p.status="Choose "+fileOf(target);return;}
                    safe->p.module()=f;safe->p.status=nameOf(target)+" located. Click Connect.";
                } else safe->p.load(f,"Open");
            });
    }
    void pin(double start){
        if(!p.clip||!std::isfinite(start)||start<0){p.status="No cursor time. Enter start in seconds and press Enter.";return;}
        p.anchorSeconds=start; seconds.setText(String(start,4),false);
        p.remember();p.status="Song start set to "+String(start,4)+" s";
    }
    void timerCallback()override{
        auto* s=p.session.get();
        if(p.clip.get()!=plotted){
            plotted=p.clip.get();wave.clear();
            if(plotted){
                const auto& buf=plotted->pcm;
                for(int x=0;x<680;++x){
                    auto a=int(int64_t(x)*buf.getNumSamples()/680),b=int(int64_t(x+1)*buf.getNumSamples()/680);
                    auto range=buf.findMinMax(0,a,jmax(1,b-a));
                    wave.startNewSubPath(20.f+x,144-jlimit(-1.f,1.f,range.getEnd())*32);
                    wave.lineTo(20.f+x,145-jlimit(-1.f,1.f,range.getStart())*32);
                }
                if(p.anchorSeconds<0)seconds.clear();
                else seconds.setText(String(p.anchorSeconds.load(),4),false);
            }
        }
        open.setEnabled(!p.protectedSource());locate.setEnabled(!s&&!p.switching);
        const bool canSwitch=!p.invalidState&&!p.switching&&!p.rendering&&(!s||(!s->updates->busy&&!p.running));
        const bool first=p.editors.selected==Tool::vovious;
        vovious.setToggleState(first,dontSendNotification);
        melodyne.setToggleState(!first,dontSendNotification);
        vovious.setEnabled(canSwitch||(s&&first));melodyne.setEnabled(canSwitch||(s&&!first));
        connect.setEnabled(plotted!=nullptr);connect.setButtonText(s?"Show editor":"Connect");
        bool ready=s&&!s->updates->busy&&s->renderRate==p.sampleRate.load();
        edit.setEnabled(ready&&p.anchorSeconds>=0);
        edit.setButtonText(p.preview?"Original":"Edit");
        save.setEnabled(ready);render.setEnabled(ready);
        drag.setEnabled(p.output!=File());folder.setEnabled(drag.isEnabled());repaint();
    }
public:
    explicit Panel(Bridge& processor):AudioProcessorEditor(processor),p(processor),drag(processor){
        changed=[this]{repaint();};
        receive=[this](const StringArray& files,String method){p.receiveDrop(files,method);};
        setSize(720,350);
        for(TextButton* b:std::array<TextButton*,13>{&vovious,&melodyne,&drop,&open,&locate,&connect,&set,&edit,&save,&render,&drag,&folder,&report}){
            addAndMakeVisible(b);
            bool strong=b==&connect||b==&drop;
            b->setColour(TextButton::buttonColourId,strong?mint:Colour(0xff303b48));
            b->setColour(TextButton::textColourOffId,strong?base:Colours::white);
        }
        for(auto* b:{&vovious,&melodyne}){
            b->setColour(TextButton::buttonOnColourId,mint);
            b->setColour(TextButton::textColourOnId,base);
        }
        vovious.setConnectedEdges(Button::ConnectedOnRight);
        melodyne.setConnectedEdges(Button::ConnectedOnLeft);
        vovious.setBounds(123,17,83,33);melodyne.setBounds(206,17,90,33);
        vovious.onClick=[this]{p.chooseEditor(Tool::vovious);};
        melodyne.onClick=[this]{p.chooseEditor(Tool::melodyne);};
        drop.setBounds(309,17,91,33);
        drop.onClick=[this]{p.showPad(*this);};
        open.setBounds(407,17,88,33);locate.setBounds(502,17,86,33);connect.setBounds(596,17,104,33);
        addAndMakeVisible(seconds); seconds.setBounds(115,210,96,33);seconds.setInputRestrictions(12,"0123456789.,");
        seconds.setTextToShowWhenEmpty("seconds",muted);
        seconds.onReturnKey=[this]{
            auto val=seconds.getText().replaceCharacter(',','.');
            if(val.isEmpty()||!val.containsAnyOf("0123456789")||val.getDoubleValue()>86400||val.indexOfChar('.')!=val.lastIndexOfChar('.')){
                p.status="Enter 0 to 86400 seconds";return;
            }
            if(p.clip)pin(val.getDoubleValue());
        };
        set.setBounds(219,210,94,33);edit.setBounds(321,210,90,33);save.setBounds(419,210,107,33);
        report.setBounds(601,210,99,33);
        render.setBounds(366,295,115,35);drag.setBounds(489,295,112,35);folder.setBounds(609,295,91,35);
        open.onClick=[this]{choose(false);};locate.onClick=[this]{choose(true);};
        connect.onClick=[this]{p.connect();};set.onClick=[this]{pin(legacyAnchor(p.position.load(),p.sampleRate.load()));};
        edit.onClick=[this]{
            if(!p.session||p.session->renderRate!=p.sampleRate.load()){p.status="Waiting for FL sample rate";return;}
            p.preview=!p.preview.load();p.status=p.preview?"Edit replaces input within the pinned interval":"Original input";
        };
        save.onClick=[this]{p.status=p.snapshot()?"Edits captured. Save your FL project now.":"Archive failed. Keep the editor open.";};
        render.onClick=[this]{p.render();};folder.onClick=[this]{p.output.revealToUser();};
        report.onClick=[this]{
            String info="VIRGIL " JucePlugin_VersionString " / Windows x64, host Hz "+String(p.sampleRate.load())+"\n";
            if(p.session)info+="Output "+String(p.session->renderRate)+" Hz, frames "+String(p.session->renderFrames)+"\n";
            info+="Editor "+p.name()+"\n";
            info+="Drops "+String(p.dropCount)+" "+p.lastDrop+"\n";
            if(p.clip)info+=p.origin+" WAV, frames "+String(p.clip->pcm.getNumSamples())+", channels "+String(p.clip->pcm.getNumChannels())
                            +", Hz "+String(p.clip->rate)+", ARA reads "+String(p.clip->reads.load())+"\n";
            SystemClipboard::copyTextToClipboard(info);
            p.status="Diagnostic copied without file paths";
        };
        timerCallback();startTimerHz(8);
    }
    void paint(Graphics& g)override{
        g.fillAll(base);
        auto label=[&](String text,int x,int y,int w,float size,Colour colour){
            g.setColour(colour);g.setFont(FontOptions(size));g.drawText(text,x,y,w,24,Justification::centredLeft,true);
        };
        label("V I R G I L",18,13,104,19,mint);
        label("ARA 2  /  " JucePlugin_VersionString,19,34,103,12,muted);
        g.setColour(hover?Colour(0xff234a44):Colour(0xff1d2530));g.fillRoundedRectangle(16,65,688,126,9);
        if(auto c=p.clip){
            label(c->file.getFileName(),28,73,340,16,Colours::white);
            label(p.origin+(c->ogg?" Ogg":" WAV")+"   /   "+String(c->pcm.getNumSamples()/c->rate,3)+" s   /   "+String((int)c->rate)+" Hz   /   "+String(c->pcm.getNumChannels())+" ch",382,73,310,15,muted);
            g.setColour(mint);g.strokePath(wave,PathStrokeType(1.f));
        }else {
            label("Drop one WAV or Ogg here",249,94,410,18,mint);
            label("Use Drop pad to keep a target above the Playlist",193,130,495,15,muted);
        }
        label("Song start",20,214,92,16,muted);
        label(p.status,20,255,677,15,Colours::white);
        label(String(p.session?(p.session->updates->busy?"Analyzing":"ARA bound"):"Input")+"   /   "+String(p.clip?p.clip->reads.load():0)+" reads   /   FL "+String((int)p.sampleRate.load())+" Hz",20,300,340,15,mint);
    }
};
AudioProcessorEditor* Bridge::createEditor(){return new Panel(*this);}
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new virgil::Bridge();}
