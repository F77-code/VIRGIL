#include "Bridge.h"
namespace virgil {
class Panel final : public AudioProcessorEditor, public ClipTarget,private Timer {
    Bridge& p;
    Colour mint{0xff78eed1},base{0xff13171e},muted{0xff9caab9};
    TextButton open{"Open WAV"},locate{"Locate"},connect{"Connect"},set{"At cursor"},edit{"Edit"},save{"Save edits"},render{"Render WAV"},folder{"Folder"},report{"Copy info"};
    PlaylistDrag drag;
    TextButton local{"Play solo"},destination{"Render folder"},link{"Link FL"};
    TextButton ports{"Create ports"},receiveFL{"Receive FL"},reconnect{"Reconnect"};
    ToggleButton autoConnect{"Auto-connect"},autoFL{"Auto FL"},onClose{"Render on close"};
    TextButton projectAudio{"Project Audio"};
    TextEditor seconds;
    ComboBox files;
    uint64_t displayedRevision=0;
    std::unique_ptr<FileChooser> picker;
    TextButton drop{"Drop pad"},vovious{"Vovious"},melodyne{"Melodyne"};
    const Clip* plotted=nullptr;
    Path wave;
    void choose(bool plugin){
        auto target=p.editors.selected;
        picker=std::make_unique<FileChooser>(plugin?"Select "+fileOf(target):"Open vocal WAV",
             plugin?File::getSpecialLocation(File::globalApplicationsDirectory).getChildFile("Common Files/VST3"):File(),
             plugin?"*.vst3":"*.wav;*.ogg");
        p.desktop->browse(*picker,FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles|
                            (plugin?FileBrowserComponent::canSelectDirectories:0),
            [safe=Component::SafePointer<Panel>(this),plugin,target,revision=p.fileRevision](File f){
                if(!safe||!f.exists()||revision!=safe->p.fileRevision)return;
                if(plugin){
                    if(target!=safe->p.editors.selected||safe->p.session)return;
                    if(!f.getFileName().equalsIgnoreCase(fileOf(target))){safe->p.status="Choose "+fileOf(target);return;}
                    safe->p.module()=f;safe->p.status=nameOf(target)+" located. Click Connect.";
                }else if(safe->p.clip)safe->p.nextFile(f,"Open");
                else safe->p.load(f,"Open");
            });
    }
    void pin(double start){
        if(!p.clip||!std::isfinite(start)||start<0){p.status="No cursor time. Enter start in seconds and press Enter.";return;}
        if(p.linked())p.session->transport.link.reset(true);
        p.anchorSeconds=start; seconds.setText(String(start,4),false);
        p.remember();p.status="Song start set to "+String(start,4)+" s";
    }
    void timerCallback()override{
        auto* s=p.session.get();
        if(p.clip.get()!=plotted||displayedRevision!=p.fileRevision){
            displayedRevision=p.fileRevision;
            files.clear(dontSendNotification);
            files.setVisible(p.clip&&!p.history.empty());
            if(files.isVisible()){
                files.addItem(p.clip->file.getFileName(),1);
                for(const auto& item:p.history){
                    const File file(item["path"].toString());
                    files.addItem(file.getFileName()+"   /   "+file.getParentDirectory().getFileName(),files.getNumItems()+1);
                }
                files.setSelectedId(1,dontSendNotification);
            }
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
            }else seconds.clear();
        }
        const bool available=p.clip?p.canNext():p.canReceive();
        files.setEnabled(available);
        open.setButtonText(p.clip?"Next WAV":"Open WAV");
        open.setEnabled(available);locate.setEnabled(!s&&!p.switching);
        locate.setVisible(!s);
        reconnect.setVisible(s!=nullptr);
        reconnect.setEnabled(p.ready()&&!p.running&&!p.recording&&!p.isNonRealtime());
        receiveFL.setBounds(p.clip?juce::Rectangle<int>(236,429,117,33):juce::Rectangle<int>(288,141,144,34));
        receiveFL.setEnabled(available||p.inbox.active());
        receiveFL.setToggleState(p.inbox.active(),dontSendNotification);
        receiveFL.setButtonText(p.inbox.active()?"Cancel receive":p.clip?"Next FL":"Receive FL");
        const bool canSwitch=!p.unavailable()&&(!s||(!s->updates->busy&&!p.running));
        const bool first=p.editors.selected==Tool::vovious;
        vovious.setToggleState(first,dontSendNotification);
        melodyne.setToggleState(!first,dontSendNotification);
        vovious.setEnabled(canSwitch||(s&&first));melodyne.setEnabled(canSwitch||(s&&!first));
        connect.setEnabled(plotted!=nullptr);connect.setButtonText(s?"Show editor":"Connect");
        const bool ready=p.ready();
        edit.setEnabled(ready&&p.anchorSeconds>=0);
        edit.setButtonText(p.preview?"Original":"Edit");
        save.setEnabled(ready);render.setEnabled(ready&&!p.running&&!p.recording&&!p.isNonRealtime());
        local.setEnabled(ready&&!p.running);
        local.setButtonText(s&&s->transport.requested()?"Stop solo":"Play solo");
        link.setEnabled(p.linked()||(ready&&p.anchorSeconds>=0));
        ports.setEnabled(!p.linked()&&!p.running&&!p.unavailable());
        link.setToggleState(p.linked(),dontSendNotification);
        link.setButtonText(p.linked()?"Unlink FL":"Link FL");
        autoFL.setToggleState(p.automatic.enabled(),dontSendNotification);
        autoFL.setEnabled(p.automatic.prefs!=nullptr);
        destination.setEnabled(!p.unavailable());
        projectAudio.setEnabled(!p.unavailable());
        projectAudio.setToggleState(p.renderFolder==File(),dontSendNotification);
        onClose.setToggleState(p.renderOnClose,dontSendNotification);
        onClose.setEnabled(!p.unavailable());
        autoConnect.setToggleState(p.autoConnect,dontSendNotification);
        autoConnect.setEnabled(!p.protectedSource());
        render.setButtonText(p.job?String(p.job->percent())+"%":"Render WAV");
        drag.setEnabled(p.output!=File());folder.setEnabled(drag.isEnabled());repaint();
    }
public:
    explicit Panel(Bridge& processor):AudioProcessorEditor(processor),p(processor){
        changed=[this]{repaint();};
        receive=[this](const StringArray& files,String method){p.receiveDrop(files,method);};
        setSize(720,478);
        open.setExplicitFocusOrder(1);
        connect.setExplicitFocusOrder(2);
        local.setExplicitFocusOrder(3);
        for(TextButton* b:std::array<TextButton*,20>{&receiveFL,&ports,&link,&local,&destination,&projectAudio,&vovious,&melodyne,&drop,&open,&locate,&reconnect,&connect,&set,&edit,&save,&render,&drag,&folder,&report}){
            addAndMakeVisible(b);
            bool strong=b==&connect||b==&drop||b==&drag||b==&save;
            b->setColour(TextButton::buttonColourId,strong?mint:Colour(0xff303b48));
            b->setColour(TextButton::textColourOffId,strong?base:Colours::white);
        }
        for(auto* b:{&vovious,&melodyne,&link,&receiveFL,&projectAudio}){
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
        receiveFL.onClick=[this]{p.toggleReceive(p.clip!=nullptr);};
        addChildComponent(files);
        files.setBounds(24,72,318,27);
        files.onChange=[this]{
            const auto index=files.getSelectedId()-2;
            if(displayedRevision!=p.fileRevision||index<0||index>=int(p.history.size()))return;
            files.setSelectedId(1,dontSendNotification);
            p.nextFile(File(p.history[size_t(index)]["path"].toString()),"Recall");
        };
        open.setBounds(407,17,88,33);locate.setBounds(502,17,86,33);connect.setBounds(596,17,104,33);
        reconnect.setBounds(locate.getBounds());
        reconnect.onClick=[this]{p.reconnect();};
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
        local.setBounds(535,210,90,33);
        report.setBounds(633,210,67,33);
        addAndMakeVisible(autoConnect);autoConnect.setBounds(16,286,140,34);
        autoConnect.onClick=[this]{p.autoConnect=autoConnect.getToggleState();p.remember();};
        addAndMakeVisible(onClose);onClose.setBounds(164,286,181,34);
        onClose.onClick=[this]{
            p.renderOnClose=onClose.getToggleState();
            if(!p.renderOnClose)p.cancelRequest();
            p.remember();
        };
        projectAudio.setBounds(362,286,159,33);
        projectAudio.onClick=[this]{
            p.renderFolder=File();p.folderChosen=false;p.remember();
            p.status="Using Audio next to the open FLP when the path can be verified.";
            if(p.request==Bridge::Request::folder)p.request=Bridge::Request::waiting;
        };
        destination.setBounds(529,286,171,33);
        destination.onClick=[this]{p.chooseFolder(*this,false);};
        link.setBounds(16,429,115,33);
        link.onClick=[this]{p.toggleLink();};
        addAndMakeVisible(autoFL);
        autoFL.setBounds(140,429,93,33);
        autoFL.onClick=[this]{p.setAutoFL(autoFL.getToggleState());};
        ports.setBounds(588,429,112,33);
        ports.onClick=[this]{
            p.status=p.outbound.setup()?"F10 > MIDI > Refresh device list. Enable VIRGIL FL with VIRGIL Transport.":
                "Could not create ports. Check Windows MIDI Services or use local playback.";
        };
        local.onClick=[this]{
            if(!p.ready()||p.running)return;
            auto& t=p.session->transport;
            if(t.requested())t.stop();else t.start();
        };
        render.setBounds(362,385,106,35);drag.setBounds(476,385,141,35);folder.setBounds(625,385,75,35);
        open.onClick=[this]{choose(false);};locate.onClick=[this]{choose(true);};
        connect.onClick=[this]{p.connect();};set.onClick=[this]{pin(legacyAnchor(p.position.load(),p.sampleRate.load()));};
        edit.onClick=[this]{
            if(!p.ready()||p.anchorSeconds<0){p.status="Wait for analysis and set Song start.";return;}
            p.preview=!p.preview.load();p.status=p.preview?"Edit replaces input within the pinned interval":"Original input";
        };
        save.onClick=[this]{
            p.status=p.snapshot()?"Edits captured. Save your FL project.":"Could not capture edits. Keep the editor open.";
        };
        render.onClick=[this]{p.prepareExport(*this);};
        drag.beginDrag=[this](Component& source){p.dragOutput(source);};
        drag.clicked=[this]{if(p.outputReady())p.showPlaylist(*this);};
        folder.onClick=[this]{if(p.outputReady())p.desktop->reveal(p.output);};
        report.onClick=[this]{
            String info="VIRGIL " JucePlugin_VersionString " / Windows x64, host Hz "+String(p.sampleRate.load())+"\n";
            if(p.session)info+="Output "+String(p.session->renderRate)+" Hz, frames "+String(p.session->renderFrames)+"\n";
            info+="Editor "+p.name();
            if(p.session)info+=" "+p.session->editorVersion+" / "+(p.linked()?"Link FL":"Local");
            info+="\n";
            info+="Drops "+String(p.dropCount)+" "+p.lastDrop+"\n";
            if(p.clip)info+=p.origin+" WAV, frames "+String(p.clip->pcm.getNumSamples())+", channels "+String(p.clip->pcm.getNumChannels())
                            +", Hz "+String(p.clip->rate)+", ARA reads "+String(p.clip->reads.load())+"\n";
            info+="Stopped blocks "+String(p.stoppedBlocks.load())+", song blocks "+String(p.songBlocks.load())
                 +", audible render blocks "+String(p.audibleBlocks.load())+"\n";
            info+="FL position "+String(p.position.load())+" samples, anchor "+String(p.anchorSeconds.load(),5)+" s, edit "+String(int(p.preview.load()))+"\n";
            p.desktop->copy(info);
            p.status="Diagnostic copied without file paths";
        };
        timerCallback();startTimerHz(8);
    }
    void paint(Graphics& g)override{
        g.fillAll(base);
        auto label=[&](String text,int x,int y,int w,float size,Colour colour){
            g.setColour(colour);g.setFont(FontOptions(size));g.drawText(text,x,y,w,24,Justification::centredLeft,true);
        };
        g.setColour(mint);g.setFont(FontOptions(22.f,Font::bold));
        g.drawFittedText("VIRGIL",18,10,95,24,Justification::centredLeft,1);
        g.setColour(Colours::white);g.setFont(FontOptions(18.f,Font::bold));
        g.drawFittedText("v" JucePlugin_VersionString,18,34,95,21,Justification::centredLeft,1);
        g.setColour(hover?Colour(0xff234a44):Colour(0xff1d2530));g.fillRoundedRectangle(16,65,688,126,9);
        if(auto c=p.clip){
            if(!files.isVisible())label(c->file.getFileName(),28,73,315,16,Colours::white);
            label(p.origin+(c->ogg?" Ogg":" WAV")+"  /  "+String(c->pcm.getNumSamples()/c->rate,3)+" s  /  "+String((int)c->rate)+" Hz  /  "+String(c->pcm.getNumChannels())+" ch",352,73,340,15,muted);
            g.setColour(mint);g.strokePath(wave,PathStrokeType(1.f));
        }else {
            const bool armed=p.inbox.active();
            label(armed?"Waiting for one file from FL":"Drop one WAV or Ogg here",248,78,420,18,mint);
            label(armed?"Right-click the sample waveform and choose VIRGIL":
                    p.automatic.counted&&!p.automatic.unique()?"Multiple empty inserts. Click Receive FL on your target.":
                    "Use Drop pad for Playlist or Receive FL for the sample menu",armed?185:153,106,540,15,muted);
        }
        label("Song start",20,214,92,16,muted);
        label(p.linked()?"FL linked  /  SONG":
              !p.automatic.enabled()?"Manual receive and link":
              p.automatic.paused?"Auto link paused. Click Link FL.":
              "Set Song start to link Vovious",
              363,433,219,14,p.linked()?mint:muted);
        label(p.status,20,255,677,15,Colours::white);
        label(p.renderFolder==File()?"WAV destination   /   Audio next to the open FLP":p.renderFolder.getFullPathName(),20,324,680,14,muted);
        auto mode=[this]()->String{
            if(!p.session)return "Input";
            if(p.rendering)return "Exporting WAV";
            if(p.session->updates->busy)return "Analyzing";
            switch(p.route.load()){
                case Route::missingPosition:return "Input / FL position unavailable";
                case Route::missingAnchor:return "Input / Set Song start to sync";
                case Route::original:return "FL sync / Original";
                case Route::edit:return "FL sync / Edit";
                case Route::local:return "Local playback";
                case Route::editor:return "Editor preview";
                case Route::waiting:return "Input / Renderer not ready";
                default:return "Input";
            }
        };
        label(mode(),20,355,330,15,mint);
        if(p.session)label("Audio blocks   Stop "+String(p.stoppedBlocks.load())+"   Play "+String(p.songBlocks.load())+"   Signal "+String(p.audibleBlocks.load()),351,355,348,13,muted);
        label(String(p.session?(p.session->updates->busy?"Analyzing":"ARA bound"):"Input")+"   /   "+String(p.clip?p.clip->reads.load():0)+" reads   /   FL "+String((int)p.sampleRate.load())+" Hz",20,390,330,14,muted);
    }
};
AudioProcessorEditor* Bridge::createEditor(){return new Panel(*this);}
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){
    auto host=juce::File::getSpecialLocation(juce::File::hostApplicationPath).getFileName();
    if(!host.equalsIgnoreCase("FL64.exe"))return new virgil::Bridge();
    static virgil::FLPreferences preferences(HKEY_CURRENT_USER);
    return new virgil::Bridge(&preferences);
}
