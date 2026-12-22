#pragma once
#include "Session.h"
#include <windows.h>

namespace virgil {
// Only the message thread owns this job. Partial files disappear on cancellation.
// A completed file belongs to the user and may be referenced by an FLP indefinitely.
class PlaylistExport {
    File target;
    std::unique_ptr<TemporaryFile> temp;
    std::unique_ptr<AudioFormatWriter> writer;
    int64_t cursor=0, frames=0;
    int revision=0;
    double rate=0;
public:
    String begin(const File& folder,const File& source,double hz,int64_t count,int rev){
        if(!validHz(hz)||count<=0||count>0x1ffff000)return "Invalid WAV length or sample rate.";
        if(folder.createDirectory().failed())return "Cannot create render folder.";
        rate=hz;frames=count;revision=rev;
        auto stem=source.getFileNameWithoutExtension().substring(0,80);
        target=folder.getNonexistentChildFile(stem+"-virgil-"+Uuid().toString().substring(0,8),".wav",false);
        temp=std::make_unique<TemporaryFile>(target);
        auto stream=temp->getFile().createOutputStream();
        if(!stream)return "Cannot create WAV.";
        writer.reset(WavAudioFormat().createWriterFor(stream.get(),rate,2,32,{},0));
        if(!writer)return "Cannot open WAV writer.";
        stream.release();
        return {};
    }
    bool matches(double hz,int current)const{return rate==hz&&revision==current;}
    const File& destination() const { return target; }
    int percent()const{return frames?int(cursor*100/frames):0;}
    bool complete()const{return frames>0&&cursor==frames;}
    // Bound the time spent in a single UI callback. Never run the same renderer
    // concurrently on a worker and on FL's audio thread.
    template<class Process> bool advance(Process&& process){
        if(!writer)return false;
        const double start=Time::getMillisecondCounterHiRes();
        // Also bound the number of blocks when the platform timer is coarse.
        for(int batch=0;cursor<frames&&batch<16;++batch){
            const int n=int(jmin<int64_t>(Session::block,frames-cursor));
            const auto& bus=process(cursor,n);
            if(bus.getNumChannels()<2||bus.getNumSamples()<n||
               !writer->writeFromAudioSampleBuffer(bus,0,n))return false;
            cursor+=n;
            if(Time::getMillisecondCounterHiRes()-start>=10.0)break;
        }
        return true;
    }
    File finish(){
        if(!writer||!complete()||!writer->flush())return {};
        writer.reset();
        // Same directory, no overwrite even if another file appeared mid-render.
        if(!MoveFileW(temp->getFile().getFullPathName().toWideCharPointer(),
                      target.getFullPathName().toWideCharPointer()))return {};
        return target;
    }
};

struct PlaylistDrag final : TextButton {
    std::function<void(Component&)> beginDrag;
    std::function<void()> clicked;
    bool started=false;
    PlaylistDrag():TextButton("Drag to Playlist"){
        setMouseCursor(MouseCursor::DraggingHandCursor);
        setColour(TextButton::buttonColourId,Colour(0xff78eed1));
        setColour(TextButton::textColourOffId,Colour(0xff13171e));
        onClick=[this]{if(!started&&clicked)clicked();};
    }
    void mouseDown(const MouseEvent& e)override{started=false;TextButton::mouseDown(e);}
    void mouseDrag(const MouseEvent& e)override{
        if(started||!isEnabled()||!e.mods.isLeftButtonDown()||e.getDistanceFromDragStart()<5)return;
        started=true;
        if(beginDrag)beginDrag(*this);
    }
};

// Owned by the processor, so F5 can hide the mixer without losing the handle.
class PlaylistPad final : public Component {
    TextButton close{"X"};
    TextButton choose{"Choose folder"};
    ComponentDragger mover;
    String title,detail;
    PlaylistDrag drag;
public:
    std::function<void()> dismiss,selectFolder;
    explicit PlaylistPad(std::function<void(Component&)> start){
        setName("VIRGIL / Playlist");setOpaque(true);setSize(356,126);
        addAndMakeVisible(close);close.setBounds(314,7,33,25);
        close.onClick=[this]{setVisible(false);if(dismiss)dismiss();};
        addAndMakeVisible(drag);drag.setBounds(12,61,332,38);
        drag.beginDrag=std::move(start);
        addChildComponent(choose);choose.setBounds(drag.getBounds());
        choose.onClick=[this]{if(selectFolder)selectFolder();};
        setAlwaysOnTop(true);
        addToDesktop(ComponentPeer::windowIsTemporary|ComponentPeer::windowIgnoresKeyPresses);
    }
    void show(Component& panel){
        auto* display=Desktop::getInstance().getDisplays().getDisplayForRect(panel.getScreenBounds());
        if(!isVisible()&&display){
            auto area=display->userArea;
            setTopLeftPosition(area.getRight()-getWidth()-38,area.getCentreY()-getHeight()/2);
        }
        setVisible(true);toFront(false);
    }
    void update(String file,int percentage){
        title=std::move(file);
        choose.setVisible(false);drag.setVisible(true);
        drag.setEnabled(percentage==100);
        drag.setButtonText(percentage==100?"Drag to Playlist":"Preparing WAV   "+String(percentage)+"%");
        detail=drag.isEnabled()?"F5   /   Drag the green button onto a free track":"Keep FL stopped while preparing the audio";
        repaint();
    }
    void notice(String message,bool needFolder){
        title=std::move(message);
        drag.setEnabled(false);drag.setButtonText("Waiting to render");
        choose.setVisible(needFolder);drag.setVisible(!needFolder);
        detail=needFolder?"Select a local folder to render this WAV":"Close this panel to cancel";
        repaint();
    }
    void mouseDown(const MouseEvent& e)override{mover.startDraggingComponent(this,e);}
    void mouseDrag(const MouseEvent& e)override{mover.dragComponent(this,e,nullptr);}
    void paint(Graphics& g)override{
        g.fillAll(Colour(0xff13171e));g.setFont(FontOptions(14.f));
        g.setColour(Colour(0xff78eed1));g.drawText("V I R G I L    /    PLAYLIST",14,7,290,25,Justification::centredLeft);
        g.setColour(Colours::white);g.drawText(title,14,32,328,24,Justification::centredLeft,true);
        g.setColour(Colour(0xffc2cdd8));g.setFont(FontOptions(13.f));
        g.drawText(detail,8,100,340,23,Justification::centred);
    }
};
}
