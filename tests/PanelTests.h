#pragma once
#include "Bridge.h"

namespace virgil {
struct TestDesktop final : DesktopActions {
    File choice, revealed, dragged, projectFolder;
    File projectAudio(const File&,const String&,File*)override{return projectFolder;}
    String copied;
    bool defer=false, acceptDrag=false;
    std::function<void(File)> reply;
    void browse(FileChooser&,int,std::function<void(File)> done) override {
        if(defer)reply=std::move(done);
        else done(choice);
    }
    void copy(String text)override{copied=text;}
    void reveal(File file)override{revealed=file;}
    bool drag(File file,Component&)override{dragged=file;return acceptDrag;}
};

// Exercise the real JUCE components. No system dialog, clipboard write or
// desktop drag is needed for either the success or cancellation path.
struct PanelFixture {
    TestDesktop& os;
    std::unique_ptr<AudioProcessorEditor> view;
    TextEditor* seconds=nullptr;
    PlaylistDrag* drag=nullptr;
    static TestDesktop& install(Bridge& b){
        b.desktop=std::make_unique<TestDesktop>();
        return static_cast<TestDesktop&>(*b.desktop);
    }
    explicit PanelFixture(Bridge& b):os(install(b)),view(b.createEditor()){
        for(auto* c:view->getChildren()){
            if(auto* field=dynamic_cast<TextEditor*>(c))seconds=field;
            if(auto* handle=dynamic_cast<PlaylistDrag*>(c))drag=handle;
        }
    }
    Button* find(String name){
        for(auto* c:view->getChildren())
            if(auto* button=dynamic_cast<Button*>(c);button&&button->getButtonText()==name)return button;
        return nullptr;
    }
    bool invoke(String name){
        auto* button=find(name);
        if(!button||!button->onClick)return false;
        button->onClick();
        return true;
    }
    bool draw(){
        Image image(Image::ARGB,view->getWidth(),view->getHeight(),true,SoftwareImageType{});
        { Graphics g(image);view->paint(g); }
        for(auto* c:view->getChildren()){
            if(!dynamic_cast<Button*>(c)&&c!=seconds)continue;
            if(!view->getLocalBounds().contains(c->getBounds())){
                printf("Out of bounds: %s\n",c->getName().toRawUTF8());return false;
            }
        }
        if(image.getPixelAt(0,0).getAlpha()!=255){puts("Empty panel paint");return false;}
        // The build number must remain readable without opening Copy info.
        const juce::Rectangle<int> version(18,34,95,21);
        int brightRows=0;
        for(int y=version.getY();y<version.getBottom();++y){
            for(int x=version.getX();x<version.getRight();++x){
                if(image.getPixelAt(x,y).getPerceivedBrightness()>0.85f){++brightRows;break;}
            }
        }
        if(brightRows<8)return false;
        for(auto* c:view->getChildren())
            if(c->isVisible()&&c->getBounds().intersects(version))return false;
        return true;
    }
    void enter(String text){
        seconds->setText(text,false);
        seconds->onReturnKey();
    }
};
}

static int panelTests(){
    using namespace virgil;
    Bridge b;
    PanelFixture ui(b);
    if(!ui.draw()||!ui.seconds||!ui.drag||!ui.invoke("Copy info")||
        !ui.os.copied.contains("Stopped blocks 0")||!ui.invoke("Open WAV")||b.clip)return fail("Empty editor");
    ui.invoke("At cursor");ui.invoke("Save edits");ui.invoke("Edit");ui.invoke("Play solo");
    ui.invoke("Folder");ui.invoke("Drag to Playlist");ui.invoke("Render WAV");
    b.showPlaylist(*ui.view);
    b.prepareExport(*ui.view);
    b.show();
    if(b.preview||b.window||b.playlist||ui.os.revealed!=File())return fail("Unavailable commands");
    for(auto s:{"",".","1.2.3","86401"}){
        ui.enter(s);
        if(!b.status.contains("86400"))return fail("Invalid time");
    }
    ui.enter("1");if(b.anchorSeconds!=-1)return fail("Time without source");
    if(!ui.invoke("Melodyne")||b.editors.selected!=Tool::melodyne||!ui.invoke("Vovious"))return fail("Tool buttons");
    ui.os.defer=true;ui.invoke("Locate");
    ui.invoke("Melodyne");
    ui.os.reply(File::getSpecialLocation(File::tempDirectory));
    if(b.module()!=File())return fail("Stale module picker");
    ui.invoke("Vovious");ui.os.defer=false;
    TemporaryFile file(".wav");
    Clip clip;
    if(marker(clip,file.getFile()).isNotEmpty())return fail("Panel fixture");
    ui.os.choice=file.getFile();
    ui.invoke("Locate");if(!b.status.contains("Choose Vovious"))return fail("Wrong module");
    auto folder=file.getFile().getParentDirectory();
    TemporaryFile temp(".folder");
    auto fake=temp.getFile().getChildFile("Vovious.vst3");
    if(fake.createDirectory().failed())return fail("Test VST3 bundle");
    struct Cleanup {File file;~Cleanup(){file.deleteRecursively();}} cleanup{temp.getFile()};
    ui.os.choice=fake;
    ui.invoke("Locate");if(b.module()!=fake)return fail("Locate");
    ui.os.choice=folder;
    ui.os.defer=true;ui.invoke("Render folder");
    ui.os.defer=false;ui.os.choice=file.getFile();ui.invoke("Open WAV");
    ui.os.reply(folder);
    if(!b.clip||b.renderFolder!=File())return fail("Stale folder picker");
    ui.os.choice=folder;
    ui.invoke("Render folder");if(b.renderFolder!=folder)return fail("Folder selection");
    auto* automatic=ui.find("Render on close");
    if(!automatic||!b.renderOnClose||!b.folderChosen)return fail("Render defaults");
    automatic->setToggleState(false,dontSendNotification);
    ui.invoke("Render on close");
    if(b.renderOnClose||bool(b.cache["renderOnClose"]))return fail("Manual export setting");
    automatic->setToggleState(true,dontSendNotification);
    ui.invoke("Render on close");
    if(!b.renderOnClose)return fail("Enable close export");
    if(!ui.invoke("Project Audio")||b.renderFolder!=File()||b.folderChosen||
       b.cache.hasProperty("renderFolder"))return fail("Return to automatic folder");
    ui.invoke("Render folder");
    ui.invoke("Connect");if(b.session||!b.status.contains("Waiting"))return fail("Waiting for rate");
    b.prepareToPlay(48000,512);ui.invoke("Connect");
    if(b.session||!b.status.contains("Missing Windows"))return fail("Unavailable bundle");
    ui.invoke("At cursor");if(b.anchorSeconds!=-1)return fail("Unknown position");
    b.position=48000;ui.invoke("At cursor");
    if(b.anchorSeconds!=1)return fail("Cursor time");
    pump(180);
    if(ui.seconds->getText().getDoubleValue()!=1)return fail("Plotted start");
    ui.enter("0,25");if(b.anchorSeconds!=0.25)return fail("Decimal comma");
    ui.enter("86400");if(b.anchorSeconds!=86400)return fail("Last time");
    ui.invoke("Copy info");
    if(ui.os.copied.contains(folder.getFullPathName())||!ui.os.copied.contains("144000"))return fail("Anonymous report");
    auto* button=ui.find("Auto-connect");
    if(!button)return fail("Auto-connect missing");
    button->setToggleState(true,dontSendNotification);
    ui.invoke("Auto-connect");
    if(!b.autoConnect||!bool(b.cache["autoConnect"]))return fail("Auto-connect setting");
    auto* drop=dynamic_cast<ClipTarget*>(ui.view.get());
    if(!drop)return fail("Panel drop target");
    drop->fileDragEnter({},0,0);
    if(!ui.draw())return fail("Hover panel");
    b.clip->ogg=true;
    if(!ui.draw())return fail("Ogg panel");
    drop->filesDropped({file.getFile().getFullPathName()},0,0);
    if(!b.clip||b.dropCount!=1||b.anchorSeconds!=-1)return fail("Panel drop");
    ui.invoke("Drop pad");if(!b.pad)return fail("Open pad");
    b.pad->filesDropped({},0,0);
    if(b.dropCount!=2)return fail("Floating target");
    b.pad->filesDropped({file.getFile().getFullPathName()},0,0);
    if(b.dropCount!=3||b.session)return fail("Floating drop retry");
    ui.os.choice=File(folder.getFullPathName().substring(0,3));
    ui.invoke("Render folder");
    if(b.renderFolder!=folder)return fail("Unexpected destination");
    if(!ui.invoke("Render WAV")||b.rendering)return fail("Render without editor");
    b.switching=true;pump(160);b.switching=false;
    b.invalidState=true;ui.invoke("Render folder");b.invalidState=false;
    b.load(folder,"Open");if(!b.status.contains("local WAV"))return fail("Invalid source");
    ui.os.defer=true;ui.invoke("Render folder");
    auto afterClose=ui.os.reply;
    ui.invoke("Open WAV");
    ui.view.reset();
    afterClose(folder);
    ui.os.reply(file.getFile());
    if(!b.status.contains("local WAV"))return fail("Picker outlived editor");
    puts("PASS  editor actions, time, privacy, drop, stale and cancelled dialogs");
    return 0;
}
