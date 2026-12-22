#pragma once
#include "DropPad.h"
#include "PlaylistExport.h"
#include <cstring>
#include <shlobj.h>

static int dropTests(){
    using namespace virgil;
    int changed=0, received=0;
    StringArray files;
    String kind;
    ClipTarget target;
    target.changed=[&]{++changed;};
    target.receive=[&](const StringArray& f,String k){files=f;kind=k;++received;};
    StringArray sample{"C:\\test.wav"};
    if(!target.isInterestedInFileDrag(sample)||!target.isInterestedInTextDrag("\"C:/test.wav\"")||
       target.isInterestedInTextDrag("relative.wav"))return fail("Drop interest");
    target.fileDragEnter(sample,0,0);
    if(!target.hover)return fail("File hover");
    target.fileDragExit(sample);
    if(target.hover)return fail("File exit");
    target.fileDragEnter(sample,0,0);target.filesDropped(sample,0,0);
    if(target.hover||files!=sample||kind!="Drop")return fail("File drop");
    target.textDragEnter(sample[0],0,0);
    if(!target.hover)return fail("Text hover");
    target.textDragExit(sample[0]);
    target.textDragEnter(sample[0],0,0);target.textDropped(sample[0],0,0);
    if(target.hover||files!=sample||kind!="Path"||changed!=8||received!=2)return fail("Text drop");

    Component editor;
    editor.setSize(300,200);
    Image canvas(Image::ARGB,400,200,true);
    Graphics g(canvas);
    DropPad drop([&](const StringArray& f,String k){files=f;kind=k;++received;});
    drop.setVisible(false);drop.show(editor);
    drop.show(editor);
    if(!drop.isVisible())return fail("Show drop pad");
    drop.result("Loaded","Ready");drop.paint(g);
    drop.fileDragEnter(sample,0,0);drop.paint(g);drop.fileDragExit(sample);
    auto* close=dynamic_cast<Button*>(drop.getChildComponent(0));
    if(!close||!close->onClick)return fail("Drop close button");
    close->onClick();
    if(drop.isVisible())return fail("Close drop pad");

    int starts=0, clicks=0;
    PlaylistDrag drag;
    drag.beginDrag=[&](Component& c){if(&c==&drag)++starts;};
    drag.clicked=[&]{++clicks;};
    auto source=Desktop::getInstance().getMainMouseSource();
    auto now=Time::getCurrentTime();
    auto event=[&](float x,ModifierKeys mods){
        return MouseEvent(source,{x,0.0f},mods,0.0f,0.0f,0.0f,0.0f,0.0f,
                          &drag,&drag,now,{0.0f,0.0f},now,1,false);
    };
    auto down=event(0,ModifierKeys(ModifierKeys::leftButtonModifier));
    auto shortMove=event(3,ModifierKeys(ModifierKeys::leftButtonModifier));
    auto move=event(10,ModifierKeys(ModifierKeys::leftButtonModifier));
    auto noButton=event(10,ModifierKeys());
    drag.mouseDown(down);drag.mouseDrag(shortMove);drag.mouseDrag(noButton);
    drag.onClick();
    if(starts||clicks!=1)return fail("Drag threshold or click");
    drag.mouseDrag(move);drag.mouseDrag(move);drag.onClick();
    if(starts!=1||clicks!=1)return fail("Drag once");
    drag.mouseDown(down);drag.setEnabled(false);drag.mouseDrag(move);
    if(starts!=1)return fail("Disabled drag");
    PlaylistDrag withoutHandler;
    withoutHandler.onClick();
    withoutHandler.mouseDrag(move);
    if(!withoutHandler.started)return fail("Handle without destination");
    PlaylistPad pad([&](Component&){++starts;});
    pad.setVisible(false);pad.show(editor);
    pad.show(editor);
    if(!pad.isVisible())return fail("Show playlist pad");
    pad.update("voice.wav",50);pad.paint(g);
    auto* playlistButton=dynamic_cast<Button*>(pad.getChildComponent(1));
    if(!playlistButton||playlistButton->isEnabled())return fail("Preparing playlist");
    pad.update("voice.wav",100);pad.paint(g);
    if(!playlistButton->isEnabled())return fail("Ready playlist");
    pad.notice("Waiting for Stop",false);pad.paint(g);
    if(!playlistButton->isVisible()||playlistButton->isEnabled())return fail("Premature drag");
    pad.notice("Choose a local folder",true);pad.paint(g);
    auto* select=dynamic_cast<Button*>(pad.getChildComponent(2));
    if(!select||!select->isVisible()||playlistButton->isVisible())return fail("Folder prompt");
    select->onClick();
    pad.update("fresh.wav",100);
    if(select->isVisible()||!playlistButton->isVisible()||!playlistButton->isEnabled())
        return fail("Restore drag after folder prompt");
    pad.mouseDown(down.getEventRelativeTo(&pad));
    pad.mouseDrag(move.getEventRelativeTo(&pad));
    auto* playlistClose=dynamic_cast<Button*>(pad.getChildComponent(0));
    if(!playlistClose||!playlistClose->onClick)return fail("Playlist close button");
    playlistClose->onClick();
    if(pad.isVisible())return fail("Close playlist pad");

    Component own;
    own.setSize(100,100);
    WindowsDrop unattached;
    unattached.attach(own,[](StringArray){});
    own.addToDesktop(0);
    auto hwnd=static_cast<HWND>(own.getWindowHandle());
    if(!hwnd)return fail("Test HWND");
    int drops=0;
    WindowsDrop native;
    native.attach(own,[&](StringArray f){files=std::move(f);++drops;});
    auto send=[&](HWND targetWindow,const wchar_t* names,size_t chars){
        auto h=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,sizeof(DROPFILES)+chars*sizeof(wchar_t));
        if(!h)return false;
        auto* p=static_cast<DROPFILES*>(GlobalLock(h));
        if(!p){GlobalFree(h);return false;}
        p->pFiles=sizeof(DROPFILES);p->fWide=TRUE;
        std::memcpy(reinterpret_cast<char*>(p)+sizeof(DROPFILES),names,chars*sizeof(wchar_t));
        GlobalUnlock(h);
        SendMessageW(targetWindow,WM_DROPFILES,reinterpret_cast<WPARAM>(h),0);
        return true;
    };
    const wchar_t one[]=L"C:\\test.wav\0";
    const wchar_t two[]=L"C:\\a.wav\0C:\\b.wav\0";
    if(!send(hwnd,one,std::size(one))||drops!=1||files!=sample)return fail("HDROP single");
    if(!send(hwnd,two,std::size(two))||drops!=2||!files.isEmpty())return fail("HDROP multiple");
    std::wstring oversized(32768,L'a');
    oversized.append(2,L'\0');
    if(!send(hwnd,oversized.data(),oversized.size())||drops!=3||!files.isEmpty())return fail("HDROP length limit");
    auto dropHandle=static_cast<HWND>(drop.getWindowHandle());
    if(!send(dropHandle,one,std::size(one)))return fail("Floating HDROP");
    pump(50);
    if(received!=3||files!=sample||kind!="HDROP")return fail("Floating drop callback");
    {
        DropPad transient([&](const StringArray&,String){++received;});
        if(!send(static_cast<HWND>(transient.getWindowHandle()),one,std::size(one)))return fail("Late HDROP");
    }
    pump(50);if(received!=3)return fail("Callback after destruction");
    own.removeFromDesktop();
    puts("PASS  isolated drop and playlist controls");
    return 0;
}
