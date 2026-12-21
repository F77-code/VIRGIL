#pragma once
#include "EditorDiscovery.h"
#include <cstring>

struct ValidationFactory final : Steinberg::IPluginFactory {
    std::vector<Steinberg::PClassInfo> classes;
    int countOverride=-1, badIndex=-1;
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID,void** p) override {*p=nullptr;return Steinberg::kNoInterface;}
    Steinberg::uint32 PLUGIN_API addRef() override {return 1;}
    Steinberg::uint32 PLUGIN_API release() override {return 1;}
    Steinberg::tresult PLUGIN_API getFactoryInfo(Steinberg::PFactoryInfo*) override {return Steinberg::kNotImplemented;}
    Steinberg::int32 PLUGIN_API countClasses() override {return countOverride<0?int(classes.size()):countOverride;}
    Steinberg::tresult PLUGIN_API getClassInfo(Steinberg::int32 i,Steinberg::PClassInfo* p) override {
        if(i==badIndex||i<0||size_t(i)>=classes.size())return Steinberg::kResultFalse;
        *p=classes[size_t(i)];return Steinberg::kResultOk;
    }
    Steinberg::tresult PLUGIN_API createInstance(Steinberg::FIDString,Steinberg::FIDString,void**) override {return Steinberg::kNotImplemented;}
    void add(const char* name,const char* category){
        Steinberg::PClassInfo c{};
        std::strncpy(c.name,name,sizeof(c.name)-1);std::strncpy(c.category,category,sizeof(c.category)-1);
        c.cid[0]=char(classes.size()+1);classes.push_back(c);
    }
};

static int validationTests(){
    using namespace virgil;
    auto check=[](bool ok,const char* what){if(!ok)printf("FAIL  validation: %s\n",what);return ok;};
    ValidationFactory f; PluginDescription d;
    discovery::Cached cached;
    cached.desc.fileOrIdentifier="test";cached.bytes=48;cached.desc.lastFileModTime=Time(123);
    if(!check(cached.matches("test",48,Time(123))&&!cached.matches("other",48,Time(123))
        &&!cached.matches("test",49,Time(123))&&!cached.matches("test",48,Time(124)),"module cache invalidation"))return 1;
    {discovery::Factory noEntry;
     if(!check(!noEntry.open(File::getSpecialLocation(File::currentExecutableFile)),"non-plugin module"))return 1;}
    if(!check(discovery::inspect(f,Tool::vovious,d)=="Invalid VST3 class list","empty classes"))return 1;
    f.countOverride=4097;
    if(!check(discovery::inspect(f,Tool::vovious,d)=="Invalid VST3 class list","class limit"))return 1;
    f.countOverride=-1;f.add("Other",kVstAudioEffectClass);
    if(!check(discovery::inspect(f,Tool::vovious,d)=="No matching VST3 effect","unrelated class"))return 1;
    f.add(" Vovious ",kVstAudioEffectClass);
    if(!check(discovery::inspect(f,Tool::vovious,d)=="Matching ARA factory not found","missing ARA"))return 1;
    f.add("Vovious",kARAMainFactoryClass);
    if(!check(discovery::inspect(f,Tool::vovious,d).isEmpty()&&d.hasARAExtension&&d.name=="Vovious","matching classes"))return 1;
    f.add("Vovious",kVstAudioEffectClass);d=PluginDescription{};
    if(!check(discovery::inspect(f,Tool::vovious,d)=="Multiple matching ARA effects","duplicate effects"))return 1;
    f.badIndex=3;d=PluginDescription{};
    if(!check(discovery::inspect(f,Tool::vovious,d).isEmpty(),"failed class info"))return 1;
    if(!check(discovery::describe(File("wrong.vst3"),Tool::melodyne,d)=="Select Melodyne.vst3","module name"))return 1;
    EditState edit; ValueTree node("Vovious");
    if(!check(edit.read(node)&&!edit.stored(),"empty edit"))return 1;
    node.setProperty("id","orphan",nullptr);
    if(!check(!edit.read(node),"orphan id"))return 1;
    MemoryBlock bytes("abc",3);node.setProperty("ara",var(bytes),nullptr);
    node.setProperty("documentUid","invalid",nullptr);
    if(!check(!edit.read(node),"invalid uid"))return 1;
    node.setProperty("documentUid","0123456789abcdef0123456789ABCDEF",nullptr);
    node.setProperty("tempo",0,nullptr);
    if(!check(!edit.read(node),"invalid tempo"))return 1;
    node.setProperty("tempo",120,nullptr);
    if(!check(edit.read(node)&&edit.stored(),"valid edit"))return 1;
    EditorState state; ValueTree root("Virgil2");root.setProperty("editor","Vovious",nullptr);root.addChild(node,-1,nullptr);root.addChild(node.createCopy(),-1,nullptr);
    if(!check(!state.read(root),"duplicate editor"))return 1;
    Archive archive("test");MemoryBlock block;ARAByte input[3]{1,2,3},out[3]{};
    auto wr=reinterpret_cast<ARAArchiveWriterHostRef>(&block);auto rd=reinterpret_cast<ARAArchiveReaderHostRef>(&block);
    if(!check(archive.writeBytesToArchive(wr,1,3,input)&&archive.getArchiveSize(rd)==4&&archive.readBytesFromArchive(rd,1,3,out)&&std::memcmp(input,out,3)==0&&
        !archive.readBytesFromArchive(rd,4,1,out)&&!archive.writeBytesToArchive(wr,(128u<<20)+1,0,input),"archive bounds"))return 1;
    Tempo tempo(120);auto tr=tempo.createMusicalContextContentReader(nullptr,kARAContentTypeTempoEntries,nullptr);
    auto br=tempo.createMusicalContextContentReader(nullptr,kARAContentTypeBarSignatures,nullptr);
    if(!check(tempo.isMusicalContextContentAvailable(nullptr,kARAContentTypeTempoEntries)&&tempo.getContentReaderEventCount(tr)==2&&tempo.getContentReaderEventCount(br)==1&&
       tempo.getContentReaderDataForEvent(tr,-1)==nullptr&&tempo.getContentReaderDataForEvent(tr,2)==nullptr&&tempo.getContentReaderDataForEvent(br,0)!=nullptr&&tempo.points[1].timePosition==2.0,"tempo"))return 1;
    Updates updates;updates.notifyAudioSourceAnalysisProgress(nullptr,kARAAnalysisProgressCompleted,1.f);
    if(!check(!updates.busy&&updates.revision==1,"analysis updates"))return 1;
    Access access;Clip clip;clip.pcm.setSize(1,2);clip.pcm.setSample(0,0,0.25f);clip.pcm.setSample(0,1,-0.5f);
    auto reader=access.createAudioReaderForSource(reinterpret_cast<ARAAudioSourceHostRef>(&clip),false);
    float samples[4]{};void* dest[]{samples};
    bool ok=access.readAudioSamples(reader,-1,4,dest)&&samples[0]==0&&samples[1]==0.25f&&samples[2]==-0.5f&&samples[3]==0&&!access.readAudioSamples(nullptr,0,1,dest)&&!access.readAudioSamples(reader,0,-1,dest);
    access.destroyAudioReader(reader);
    if(!check(ok,"audio access"))return 1;
    // Exercise both reader precisions entirely outside and across the source.
    for(bool wide:{false,true}){
        auto r=access.createAudioReaderForSource(reinterpret_cast<ARAAudioSourceHostRef>(&clip),wide);
        float a[4]{1,1,1,1};double b[4]{1,1,1,1};void* ptr[]{wide?(void*)b:(void*)a};
        auto read=[&](int64_t start){return access.readAudioSamples(r,start,4,ptr);};
        auto value=[&](int i){return wide?b[i]:double(a[i]);};
        if(!check(read(-4)&&value(0)==0&&value(3)==0&&read(2)&&value(0)==0&&value(3)==0&&
                  read(1)&&value(0)==-0.5&&value(1)==0&&
                  !access.readAudioSamples(r,0,1,nullptr)&&
                  !access.readAudioSamples(r,0,ARASampleCount(INT_MAX)+1,ptr),"reader padding and arguments")){
            access.destroyAudioReader(r);return 1;
        }
        access.destroyAudioReader(r);
    }
    if(!check(archive.writeBytesToArchive(wr,4,0,nullptr)&&archive.readBytesFromArchive(rd,4,0,nullptr)&&
              !archive.readBytesFromArchive(rd,5,0,nullptr)&&
              !archive.writeBytesToArchive(wr,128u<<20,1,input)&&
              String(archive.getDocumentArchiveID(rd))=="test","archive zero and limits"))return 1;
    if(!check(tempo.isMusicalContextContentAvailable(nullptr,kARAContentTypeBarSignatures)&&
              !tempo.isMusicalContextContentAvailable(nullptr,kARAContentTypeNotes)&&
              !tempo.isAudioSourceContentAvailable(nullptr,kARAContentTypeTempoEntries)&&
              tempo.createAudioSourceContentReader(nullptr,kARAContentTypeTempoEntries,nullptr)==nullptr&&
              tempo.getMusicalContextContentGrade(nullptr,kARAContentTypeTempoEntries)==kARAContentGradeInitial&&
              tempo.getAudioSourceContentGrade(nullptr,kARAContentTypeTempoEntries)==0&&
              tempo.getContentReaderDataForEvent(tr,0)==&tempo.points[0]&&
              tempo.getContentReaderDataForEvent(tr,1)==&tempo.points[1]&&
              tempo.getContentReaderDataForEvent(br,1)==nullptr,"tempo content"))return 1;
    tempo.destroyContentReader(tr);tempo.destroyContentReader(br);
    archive.notifyDocumentArchivingProgress(0.5f);archive.notifyDocumentUnarchivingProgress(1.f);
    updates.notifyAudioSourceAnalysisProgress(nullptr,kARAAnalysisProgressStarted,0.f);
    if(!check(updates.busy&&updates.revision==2,"analysis started"))return 1;
    updates.notifyAudioSourceAnalysisProgress(nullptr,kARAAnalysisProgressCompleted,1.f);
    if(!check(!updates.busy&&updates.revision==3,"analysis completed"))return 1;
    EditState empty;ValueTree destination("Virgil2");empty.write(destination,Tool::vovious);
    if(!check(destination.getNumChildren()==0&&empty.read(ValueTree()),"empty edit write"))return 1;
    ValueTree bad("Vovious");bad.setProperty("vst",var(bytes),nullptr);
    if(!check(!empty.read(bad),"plugin without archive"))return 1;
    for(const char* uid:{"0123456789abcdef0123456789abcdeg","0123"}){
        EditState e;auto n=node.createCopy();n.setProperty("documentUid",uid,nullptr);
        if(!check(!e.read(n),"uid validation"))return 1;
    }
    { EditState e;auto n=node.createCopy();n.setProperty("id","",nullptr);
      if(!check(!e.read(n),"archive without id"))return 1; }
    { EditState e;auto n=node.createCopy();n.setProperty("tempo",std::numeric_limits<double>::infinity(),nullptr);
      if(!check(!e.read(n),"infinite tempo"))return 1; }
    { EditorState e;ValueTree invalid("Unknown");
      if(!check(!e.read(invalid),"state type"))return 1;
      ValueTree unknown("Virgil2");unknown.setProperty("editor","unknown",nullptr);
      if(!check(!e.read(unknown),"state editor"))return 1;
      unknown.setProperty("editor","Melodyne",nullptr);unknown.addChild(ValueTree("Other"),-1,nullptr);
      if(!check(!e.read(unknown),"state child"))return 1;
      unknown.removeAllChildren(nullptr);
      if(!check(e.read(unknown)&&e.selected==Tool::melodyne&&!e.stored(),"empty melodyne state"))return 1;
      unknown.addChild(ValueTree("Melodyne"),-1,nullptr);
      if(!check(!e.read(unknown),"missing editor archive"))return 1;
      auto melodyne=ValueTree("Melodyne");
      melodyne.copyPropertiesFrom(node,nullptr);
      melodyne.removeProperty("documentUid",nullptr);
      unknown.removeAllChildren(nullptr);unknown.addChild(melodyne,-1,nullptr);
      if(!check(e.read(unknown)&&e.stored(),"standalone Melodyne archive"))return 1;
      ValueTree saved("Virgil2");e.write(saved);
      if(!check(!saved.getChild(0).hasProperty("documentUid"),"preserve legacy identifiers"))return 1;
      ValueTree legacy("Virgil1");
      if(!check(e.read(legacy)&&e.selected==Tool::vovious,"legacy state"))return 1;
    }
    // The test owns this unique directory and removes only its own fixtures.
    TemporaryFile marker(".validation");auto dir=marker.getFile();
    if(!check(dir.createDirectory().wasOk(),"temporary directory"))return 1;
    struct Cleanup {File dir;~Cleanup(){dir.deleteRecursively();}} cleanup{dir};
    if(!check(findModuleIn(Tool::vovious,dir)==File(),"absent editor"))return 1;
    auto invalidModule=dir.getChildFile("Nested/Vovious.vst3");
    if(!check(invalidModule.getParentDirectory().createDirectory().wasOk()&&invalidModule.replaceWithText("invalid")&&
       findModuleIn(Tool::vovious,dir)==invalidModule&&findModuleIn(Tool::melodyne,dir)==File(),"isolated editor lookup"))return 1;
    {
        // The deliberately malformed DLL would otherwise prompt for OK in an interactive session.
        DWORD previous=0;
        if(!SetThreadErrorMode(GetThreadErrorMode()|SEM_FAILCRITICALERRORS,&previous))
            return fail("Set test thread error mode");
        struct RestoreMode { DWORD mode; ~RestoreMode(){SetThreadErrorMode(mode,nullptr);} } restoreMode{previous};
        if(!check(discovery::describe(invalidModule,Tool::vovious,d)=="Could not open VST3 factory","corrupt module"))return 1;
    }
    auto candidate=dir.getChildFile("Melodyne.vst3");
    auto ownModule=File::getSpecialLocation(File::currentExecutableFile).getSiblingFile("VIRGIL.vst3");
    if(ownModule.existsAsFile()){
        if(!check(ownModule.copyFileTo(candidate)&&
            discovery::describe(candidate,Tool::melodyne,d)=="No matching VST3 effect","wrong factory"))return 1;
    }
    auto missing=dir.getChildFile("missing.wav");Clip loaded;
    if(!check(loaded.load(missing).isNotEmpty()&&loaded.load(dir.getChildFile("bad.txt")).isNotEmpty(),"missing source"))return 1;
    auto corrupt=dir.getChildFile("corrupt.wav");
    if(!check(corrupt.replaceWithText("invalid")&&loaded.load(corrupt).isNotEmpty(),"invalid source"))return 1;
    HANDLE lock=CreateFileW(corrupt.getFullPathName().toWideCharPointer(),GENERIC_READ,0,nullptr,
                            OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(lock==INVALID_HANDLE_VALUE)return fail("Lock temporary source");
    const auto lockedError=loaded.load(corrupt);
    CloseHandle(lock);
    if(!check(lockedError=="Cannot open WAV","locked source"))return 1;
    AudioBuffer<float> signal(1,256);signal.clear();signal.setSample(0,0,0.5f);
    // A small header suffices to check validation before allocating decoded PCM.
    auto rejectedWav=[&](int hz,int channels,int frames){
        auto f=dir.getChildFile(Uuid().toString()+".wav");
        auto stream=f.createOutputStream();
        if(!stream)return false;
        auto bytes=frames*channels*2;
        stream->write("RIFF",4);stream->writeInt(36+bytes);stream->write("WAVEfmt ",8);
        stream->writeInt(16);stream->writeShort(1);stream->writeShort(short(channels));
        stream->writeInt(hz);stream->writeInt(hz*channels*2);
        stream->writeShort(short(channels*2));stream->writeShort(16);
        stream->write("data",4);stream->writeInt(bytes);stream->writeInt(0);stream.reset();
        Clip c;
        return c.load(f).isNotEmpty()&&c.pcm.getNumSamples()==0;
    };
    if(!check(rejectedWav(4000,1,1)&&rejectedWav(384000,1,1)&&rejectedWav(48000,4,1)&&
              rejectedWav(48000,1,0)&&rejectedWav(48000,2,32000001),"invalid WAV metadata"))return 1;
    for(bool vorbis:{false,true}){
        auto path=dir.getChildFile(vorbis?"source.ogg":"source.wav");
        OggVorbisAudioFormat ogg;WavAudioFormat wav;
        AudioFormat* format=vorbis?static_cast<AudioFormat*>(&ogg):&wav;
        auto stream=path.createOutputStream();
        if(!check(stream!=nullptr,"source stream"))return 1;
        std::unique_ptr<AudioFormatWriter> writer(format->createWriterFor(stream.get(),44100,1,16,{},0));
        if(!check(writer!=nullptr,"source writer"))return 1;
        stream.release();
        if(!check(writer->writeFromAudioSampleBuffer(signal,0,256),"source write"))return 1;
        writer.reset();
        if(!check(loaded.load(path).isEmpty()&&loaded.rate==44100&&loaded.pcm.getNumChannels()==1&&
                  loaded.pcm.getNumSamples()==256&&loaded.ogg==vorbis&&loaded.file==path,"source load"))return 1;
        if(!vorbis&&!check(std::abs(loaded.pcm.getSample(0,0)-0.5f)<0.001f,"WAV samples"))return 1;
    }
    puts("PASS  validation");return 0;
}
