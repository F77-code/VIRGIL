#pragma once
#include "WindowsDrop.h"
namespace virgil {
using namespace juce;
struct ClipTarget : FileDragAndDropTarget, TextDragAndDropTarget {
    std::function<void(const StringArray&,String)> receive;
    std::function<void()> changed;
    bool hover=false;
    void highlight(bool on){hover=on;changed();}
    bool isInterestedInFileDrag(const StringArray&)override{return true;}
    void fileDragEnter(const StringArray&,int,int)override{highlight(true);}
    void fileDragExit(const StringArray&)override{highlight(false);}
    void filesDropped(const StringArray& files,int,int)override{
        highlight(false);receive(files,"Drop");
    }
    static String localPath(String path){
        path=path.trim().unquoted().replaceCharacter('/','\\');
        if(path.length()<4||!String("ABCDEFGHIJKLMNOPQRSTUVWXYZ").containsChar(path.toUpperCase()[0])
           ||path[1]!=':'||path[2]!='\\'||path.substring(2).containsChar(':')
           ||path.containsAnyOf("\r\n\"<>|*?"))return {};
        return path;
    }
    bool isInterestedInTextDrag(const String& text)override{return localPath(text).isNotEmpty();}
    void textDragEnter(const String&,int,int)override{highlight(true);}
    void textDragExit(const String&)override{highlight(false);}
    void textDropped(const String& text,int,int)override{highlight(false);receive({text},"Path");}
};

class DropPad final : public Component, public ClipTarget {
    WindowsDrop native;
    TextButton close{"X"};
    ComponentDragger mover;
    String title="Drop one audio file", detail="WAV or Ogg   /   full source";
public:
    explicit DropPad(std::function<void(const StringArray&,String)> onDrop){
        receive=std::move(onDrop);
        changed=[this]{repaint();};
        setName("VIRGIL");
        setOpaque(true);
        setSize(360,144);
        close.setBounds(319,7,32,25);
        close.onClick=[this]{setVisible(false);};
        addAndMakeVisible(close);
        setAlwaysOnTop(true);
        addToDesktop(ComponentPeer::windowIsTemporary
                     |ComponentPeer::windowIgnoresKeyPresses);
        native.attach(*this,[safe=Component::SafePointer<DropPad>(this)](StringArray files){
            MessageManager::callAsync([safe,files=std::move(files)]{
                if(safe)safe->receive(files,"HDROP");
            });
        });
    }
    void show(Component& editor){
        auto area=Desktop::getInstance().getDisplays().getDisplayForRect(editor.getScreenBounds());
        if(!isVisible()&&area){
            auto u=area->userArea;
            setTopLeftPosition(u.getRight()-getWidth()-38,u.getCentreY()-getHeight()/2);
        }
        setVisible(true);toFront(false);
    }
    void result(String name,String message){title=name;detail=message;repaint();}
    void mouseDown(const MouseEvent& e)override{mover.startDraggingComponent(this,e);}
    void mouseDrag(const MouseEvent& e)override{mover.dragComponent(this,e,nullptr);}
    void paint(Graphics& g)override{
        g.fillAll(Colour(0xff13171e));
        g.setColour(hover?Colour(0xff28564f):Colour(0xff1d2833));
        g.fillRoundedRectangle(9,39,342,96,7);
        g.setColour(Colour(0xff78eed1));
        g.setFont(FontOptions(15.f));
        g.drawText("V I R G I L    /    PLAYLIST",16,7,295,25,Justification::centredLeft);
        g.setFont(FontOptions(18.f));
        g.drawText(hover?"Release to import":title,17,51,326,30,Justification::centred);
        g.setColour(Colours::white);g.setFont(FontOptions(14.f));
        g.drawFittedText(detail,18,83,324,42,Justification::centred,2);
    }
};
}
