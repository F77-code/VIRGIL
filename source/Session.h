#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <ARA_Library/Dispatch/ARAHostDispatch.h>
#include "Playback.h"
#include "EditorDiscovery.h"

namespace virgil {
using namespace juce;
using namespace ARA;
namespace model = juce::ARAHostModel;
struct Clip {
    File file;
    AudioBuffer<float> pcm;
    double rate = 0;
    bool ogg=false;
    std::atomic<int> reads{0};
    String load(const File& f) {
        if (!f.hasFileExtension("wav;ogg") || !f.existsAsFile()) return "Choose a local WAV or Ogg file";
        auto in = f.createInputStream();
        if (!in) return "Cannot open WAV";
        // Some FL packs give Vorbis streams a .wav extension.
        const bool vorbis=in->readIntBigEndian()==0x4f676753;
        if(!in->setPosition(0))return "Could not seek source";
        std::unique_ptr<AudioFormatReader> reader(vorbis
            ? OggVorbisAudioFormat().createReaderFor(in.release(),true)
            : WavAudioFormat().createReaderFor(in.release(),true));
        if (!reader || reader->sampleRate < 8000 || reader->sampleRate > 192000
            || reader->numChannels < 1 || reader->numChannels > 2 || reader->lengthInSamples <= 0)
            return "Expected PCM, float WAV or Ogg Vorbis";
        if (reader->lengthInSamples > 64000000 / reader->numChannels)
            return "WAV exceeds the 256 MB decoded limit";
        rate=reader->sampleRate;
        pcm.setSize((int)reader->numChannels,(int)reader->lengthInSamples);
        if (!reader->read(&pcm,0,pcm.getNumSamples(),0,true,true)) return "WAV read failed";
        file=f; ogg=vorbis;
        return {};
    }
};

// Readers share immutable decoded PCM. ARA allows reads on worker threads and
// outside the source range. Both precision modes receive zero-padded samples.
struct Access final : Host::AudioAccessControllerInterface {
    struct Reader { Clip* clip; bool wide; };
    ARAAudioReaderHostRef createAudioReaderForSource(ARAAudioSourceHostRef ref,bool wide) noexcept override {
        return reinterpret_cast<ARAAudioReaderHostRef>(new(std::nothrow) Reader{reinterpret_cast<Clip*>(ref),wide});
    }
    void destroyAudioReader(ARAAudioReaderHostRef r) noexcept override { delete reinterpret_cast<Reader*>(r); }
    template<class T> static void transfer(Clip& clip, int64_t pos,int n,void* const* dest) {
        auto& b=clip.pcm;
        for(int ch=0;ch<b.getNumChannels();++ch) {
            auto out=static_cast<T*>(dest[ch]);
            std::fill_n(out,n,T{});
            if(pos <= -int64_t(n) || pos>=b.getNumSamples()) continue;
            const int pad=pos<0 ? int(-pos):0, first=pos<0?0:int(pos);
            std::copy_n(b.getReadPointer(ch)+first,std::min(n-pad,b.getNumSamples()-first),out+pad);
        }
        clip.reads.fetch_add(1,std::memory_order_relaxed);
    }
    bool readAudioSamples(ARAAudioReaderHostRef r,ARASamplePosition pos,ARASampleCount n,void* const* dest) noexcept override {
        auto p=reinterpret_cast<Reader*>(r);
        if(!p||!dest||n<0||n>INT_MAX) return false;
        if(p->wide) transfer<double>(*p->clip,pos,int(n),dest);
        else transfer<float>(*p->clip,pos,int(n),dest);
        return true;
    }
};
struct Archive final : Host::ArchivingControllerInterface {
    String id;
    explicit Archive(String i):id(i){}
    static MemoryBlock& data(ARAArchiveReaderHostRef ref){return *reinterpret_cast<MemoryBlock*>(ref);}
    ARASize getArchiveSize(ARAArchiveReaderHostRef r) noexcept override {return data(r).getSize();}
    bool readBytesFromArchive(ARAArchiveReaderHostRef r,ARASize offset,ARASize size,ARAByte* out) noexcept override {
        auto& b=data(r);
        if(offset>b.getSize()||size>b.getSize()-offset) return false;
        if(size) std::memcpy(out,static_cast<const char*>(b.getData())+offset,size);
        return true;
    }
    bool writeBytesToArchive(ARAArchiveWriterHostRef r,ARASize offset,ARASize size,const ARAByte* in) noexcept override {
        constexpr size_t limit=128u<<20;
        if(offset>limit||size>limit-offset) return false;
        auto& b=*reinterpret_cast<MemoryBlock*>(r);
        b.ensureSize(offset+size,true);
        if(size) std::memcpy(static_cast<char*>(b.getData())+offset,in,size);
        return true;
    }
    void notifyDocumentArchivingProgress(float) noexcept override {}
    void notifyDocumentUnarchivingProgress(float) noexcept override {}
    ARAPersistentID getDocumentArchiveID(ARAArchiveReaderHostRef) noexcept override {return id.toRawUTF8();}
};
struct Tempo final : Host::ContentAccessControllerInterface {
    ARAContentTempoEntry points[2]{{0,0},{2,4}};
    ARAContentBarSignature bar{4,4,0};
    explicit Tempo(double bpm){points[1].timePosition=240.0/bpm;}
    bool isMusicalContextContentAvailable(ARAMusicalContextHostRef,ARAContentType t) noexcept override {
        return t==kARAContentTypeTempoEntries||t==kARAContentTypeBarSignatures;
    }
    ARAContentGrade getMusicalContextContentGrade(ARAMusicalContextHostRef,ARAContentType) noexcept override{return kARAContentGradeInitial;}
    ARAContentReaderHostRef createMusicalContextContentReader(ARAMusicalContextHostRef,ARAContentType t,const ARAContentTimeRange*) noexcept override{
        return reinterpret_cast<ARAContentReaderHostRef>(t==kARAContentTypeTempoEntries?(void*)points:(void*)&bar);
    }
    bool isAudioSourceContentAvailable(ARAAudioSourceHostRef,ARAContentType) noexcept override{return false;}
    ARAContentGrade getAudioSourceContentGrade(ARAAudioSourceHostRef,ARAContentType) noexcept override{return 0;}
    ARAContentReaderHostRef createAudioSourceContentReader(ARAAudioSourceHostRef,ARAContentType,const ARAContentTimeRange*) noexcept override{return nullptr;}
    ARAInt32 getContentReaderEventCount(ARAContentReaderHostRef r) noexcept override{return (void*)r==points?2:1;}
    const void* getContentReaderDataForEvent(ARAContentReaderHostRef r,ARAInt32 i) noexcept override {
        if(i<0||i>=getContentReaderEventCount(r)) return nullptr;
        return (void*)r==points?(void*)&points[i]:(void*)&bar;
    }
    void destroyContentReader(ARAContentReaderHostRef) noexcept override{}
};
struct Updates final : Host::ModelUpdateControllerInterface {
    std::atomic<bool> busy{false};
    int revision=0;
    void notifyAudioSourceAnalysisProgress(ARAAudioSourceHostRef,ARAAnalysisProgressState s,float) noexcept override{
        busy=s!=kARAAnalysisProgressCompleted;
        ++revision;
    }
    void notifyAudioSourceContentChanged(ARAAudioSourceHostRef,const ARAContentTimeRange*,ContentUpdateScopes) noexcept override{++revision;}
    void notifyAudioModificationContentChanged(ARAAudioModificationHostRef,const ARAContentTimeRange*,ContentUpdateScopes) noexcept override{++revision;}
    void notifyPlaybackRegionContentChanged(ARAPlaybackRegionHostRef,const ARAContentTimeRange*,ContentUpdateScopes) noexcept override{++revision;}
};
struct Clock final : AudioPlayHead {
    PositionInfo info;
    Optional<PositionInfo> getPosition() const override{return info;}
};
struct PlaybackRequests final : Host::PlaybackControllerInterface {
    LocalTransport& transport;
    explicit PlaybackRequests(LocalTransport& t):transport(t){}
    void requestStartPlayback() noexcept override {
        if(!transport.link.start())transport.start();
    }
    void requestStopPlayback() noexcept override {
        if(transport.requested()||!transport.link.halt())transport.stop();
    }
    void requestSetPlaybackPosition(ARATimePosition t) noexcept override {
        if(transport.requested()||!transport.link.seek(t))transport.seek(t);
    }
    void requestSetCycleRange(ARATimePosition t, ARATimeDuration d) noexcept override { transport.setCycle(t,d); }
    void requestEnableCycle(bool enable) noexcept override { transport.enableCycle(enable); }
};
struct Session {
    VST3PluginFormat format;
    std::shared_ptr<Clip> clip;
    Clock clock;
    LocalTransport transport;
    // The component owns JUCE's DLL handle. Destroy the ARA document and
    // release its factory while that component still holds the module open.
    std::unique_ptr<AudioPluginInstance> instance;
    std::unique_ptr<ARAHostDocumentController> document;
    Updates* updates=nullptr;
    model::PlaybackRendererInterface playback;
    model::EditorRendererInterface editor;
    std::unique_ptr<model::MusicalContext> context;
    std::unique_ptr<model::RegionSequence> sequence;
    std::unique_ptr<model::AudioSource> source;
    std::unique_ptr<model::AudioModification> modification;
    std::unique_ptr<model::PlaybackRegion> region;
    AudioBuffer<float> bus;
    MidiBuffer midi;
    String archiveId,uid,sourceKey,editKey,docName,editorVersion;
    double bpm=120;
    // Source samples stay on their original timebase. The ARA renderer is
    // responsible for rate conversion (ARAAudioSourceProperties::sampleRate).
    double renderRate=0;
    int64_t renderFrames=0;
    bool prepared=false;
    static constexpr int block=1024;
    ~Session() {
        if(prepared) instance->releaseResources();
        if(source) source->enableAudioSourceSamplesAccess(false);
        region.reset();
        modification.reset(); source.reset(); sequence.reset(); context.reset();
        if(instance) instance->setPlayHead(nullptr);
    }
    String open(const File& module,std::shared_ptr<Clip> input,double tempo,
                MemoryBlock* restored=nullptr, const String& expectedId={},MemoryBlock* vst=nullptr,
                Tool tool=Tool::vovious,const String& restoredUid={},double projectHz=0) {
        // Old archives refer to the literal IDs source-1 and edit-1. Reuse
        // their exact keys, but never assign them to a new document.
        uid=restored?restoredUid:Uuid().toString();
        sourceKey=uid.isEmpty()?String("source-1"):"source-"+uid;
        editKey=uid.isEmpty()?String("edit-1"):"edit-"+uid;
        docName=uid.isEmpty()?String("VIRGIL"):"VIRGIL "+uid;
        PluginDescription desc;
        auto error=discovery::describe(module,tool,desc);
        if(error.isNotEmpty())return error;
        clip=std::move(input);
        bpm=tempo>0?tempo:120;
        auto hz=projectHz==0?clip->rate:projectHz;
        if(!validHz(hz))return "Invalid host sample rate";
        instance=format.createInstanceFromDescription(desc,hz,block,error);
        if(!instance)return error.isEmpty()?"VST3 load failed":error;
        instance->setPlayHead(&clock);
        instance->enableAllBuses();
        auto layout=instance->getBusesLayout();
        if(layout.inputBuses.isEmpty()||layout.outputBuses.isEmpty())return "Missing VST3 audio bus";
        layout.inputBuses.getReference(0)=layout.outputBuses.getReference(0)=AudioChannelSet::stereo();
        if(!instance->setBusesLayout(layout))return "Stereo bus unavailable";
        // JUCE 8.0.12's VST3 extension delivers the factory synchronously.
        auto slot=std::make_shared<ARAFactoryWrapper>();
        createARAFactoryAsync(*instance,[slot](ARAFactoryWrapper f){*slot=std::move(f);});
        if(!slot->get())return "ARA factory unavailable";
        archiveId=String::fromUTF8(slot->get()->documentArchiveID);
        editorVersion=String::fromUTF8(slot->get()->version).retainCharacters("0123456789.").substring(0,32);
        if(restored && expectedId!=archiveId)return "Incompatible ARA archive";
        auto changes=std::make_unique<Updates>();
        updates=changes.get();
        document=ARAHostDocumentController::create(std::move(*slot),docName,std::make_unique<Access>(),
            std::make_unique<Archive>(archiveId),std::make_unique<Tempo>(bpm),std::move(changes),
            std::make_unique<PlaybackRequests>(transport));
        if(!document)return "Could not create ARA document";
        const auto roles=kARAPlaybackRendererRole|kARAEditorRendererRole|kARAEditorViewRole;
        auto binding=document->bindDocumentToPluginInstance(*instance,roles,roles);
        if(!binding.isValid())return "ARA binding failed";
        playback=binding.getPlaybackRendererInterface();
        editor=binding.getEditorRendererInterface();
        if(!playback.isValid()||!editor.isValid())return "ARA renderer missing";
        auto& dc=document->getDocumentController();
        const auto title=clip->file.getFileName();
        {
            ARAEditGuard guard(dc);
            auto m=model::MusicalContext::getEmptyProperties(); m.name="Song";
            context=std::make_unique<model::MusicalContext>(reinterpret_cast<ARAMusicalContextHostRef>(&context),dc,m);
            auto q=model::RegionSequence::getEmptyProperties(); q.name="Vocal"; q.musicalContextRef=context->getPluginRef();
            sequence=std::make_unique<model::RegionSequence>(reinterpret_cast<ARARegionSequenceHostRef>(&sequence),dc,q);
            auto s=model::AudioSource::getEmptyProperties();
            s.name=title.toRawUTF8(); s.persistentID=sourceKey.toRawUTF8(); s.sampleRate=clip->rate;
            s.channelCount=clip->pcm.getNumChannels(); s.sampleCount=clip->pcm.getNumSamples();
            source=std::make_unique<model::AudioSource>(reinterpret_cast<ARAAudioSourceHostRef>(clip.get()),dc,s);
            auto a=model::AudioModification::getEmptyProperties();a.persistentID=editKey.toRawUTF8();a.name=s.name;
            modification=std::make_unique<model::AudioModification>(reinterpret_cast<ARAAudioModificationHostRef>(&modification),dc,*source,a);
            auto r=model::PlaybackRegion::getEmptyProperties();
            r.name=s.name;r.regionSequenceRef=sequence->getPluginRef();r.musicalContextRef=context->getPluginRef();
            r.durationInPlaybackTime=r.durationInModificationTime=s.sampleCount/s.sampleRate;
            region=std::make_unique<model::PlaybackRegion>(reinterpret_cast<ARAPlaybackRegionHostRef>(&region),dc,*modification,r);
            if(restored&&!dc.restoreObjectsFromArchive(reinterpret_cast<ARAArchiveReaderHostRef>(restored),nullptr))
                return "ARA restore failed";
        }
        source->enableAudioSourceSamplesAccess(true);
        playback.add(*region); editor.add(*region);
        if(vst&&vst->getSize())instance->setStateInformation(vst->getData(),(int)vst->getSize());
        auto* factory=dc.getFactory();
        if(!restored && factory->analyzeableContentTypesCount)
            dc.requestAudioSourceContentAnalysis(source->getPluginRef(),factory->analyzeableContentTypesCount,factory->analyzeableContentTypes);
        bus.setSize(jmax(instance->getTotalNumInputChannels(),instance->getTotalNumOutputChannels()),block);
        prepareRenderer(hz);
        dc.notifyModelUpdates();
        return {};
    }
    void prepareRenderer(double hz){
        transport.cancel();
        if(prepared)instance->releaseResources();
        renderRate=hz;
        renderFrames=outputFrames(clip->pcm.getNumSamples(),clip->rate,hz);
        instance->setRateAndBufferSizeDetails(hz,block);
        instance->prepareToPlay(hz,block);
        prepared=true;
    }
    void process(int64_t start,int n,bool playing=true) {
        const double seconds=double(start)/renderRate;
        clock.info.setIsPlaying(playing);
        clock.info.setTimeInSamples(start);
        clock.info.setTimeInSeconds(seconds);
        clock.info.setPpqPosition(seconds*bpm/60.);
        clock.info.setBpm(bpm);
        clock.info.setTimeSignature(AudioPlayHead::TimeSignature{4,4});
        bus.setSize(bus.getNumChannels(),n,false,false,true);
        bus.clear();midi.clear();
        instance->processBlock(bus,midi);
    }
};
}
