#pragma once
#include "PlaylistExport.h"
#include <cstdio>
#include <cmath>

static int exportTests(){
    using namespace virgil;
    auto failExport=[](const char* message){printf("FAIL  export: %s\n",message);return 1;};
    TemporaryFile marker(".virgil-export-tests");
    auto dir=marker.getFile();
    if(dir.createDirectory().failed())return failExport("temporary directory");
    struct Cleanup { File dir; ~Cleanup(){dir.deleteRecursively();} } cleanup{dir};
    auto source=dir.getChildFile("original.wav");
    auto other=dir.getChildFile("other.txt");
    if(!source.replaceWithText("original")||!other.replaceWithText("keep"))return failExport("fixtures");
    {
        PlaylistExport job;
        if(job.complete()||job.percent()!=0||job.begin(dir,source,0,10,1).isEmpty()||job.begin(dir,source,48000,0,1).isEmpty()||
           job.begin(dir,source,48000,0x1ffff001,1).isEmpty()||job.advance([](int64_t,int)->const AudioBuffer<float>& {static AudioBuffer<float> b;return b;})||job.finish()!=File())
            return failExport("invalid input or uninitialized writer");
    }
    auto blocked=dir.getChildFile("blocked");
    if(!blocked.replaceWithText("file"))return failExport("blocked fixture");
    { PlaylistExport job; if(job.begin(blocked,source,48000,10,1).isEmpty())return failExport("directory error"); }
    {
        PlaylistExport job;
        if(job.begin(dir,source,48000,100,2).isNotEmpty()||!job.matches(48000,2)||job.matches(44100,2)||job.matches(48000,3)||job.percent()!=0||job.complete())return failExport("initial state");
        AudioBuffer<float> shortBuffer(1,1);
        if(job.advance([&](int64_t,int)->const AudioBuffer<float>&{return shortBuffer;})||job.finish()!=File())return failExport("buffer validation");
        shortBuffer.setSize(2,1);
        if(job.advance([&](int64_t,int)->const AudioBuffer<float>&{return shortBuffer;}))return failExport("short audio");
    }
    auto countBefore=dir.getNumberOfChildFiles(File::findFiles);
    {
        PlaylistExport cancelled;
        if(cancelled.begin(dir,source,44100,100,3).isNotEmpty())return failExport("cancel setup");
    }
    if(dir.getNumberOfChildFiles(File::findFiles)!=countBefore)return failExport("cancel cleanup");
    {
        PlaylistExport job;
        if(job.begin(dir,source,48000,2048,0).isNotEmpty())return failExport("collision setup");
        AudioBuffer<float> samples(2,Session::block);samples.clear();
        auto slow=[&](int64_t,int)->const AudioBuffer<float>&{Sleep(18);return samples;};
        if(!job.advance(slow)||job.complete()||job.percent()!=50)return failExport("UI time budget");
        if(!job.destination().replaceWithText("other session"))return failExport("collision fixture");
        if(!job.advance(slow)||!job.complete()||job.finish()!=File()||
           job.destination().loadFileAsString()!="other session")return failExport("overwrite on collision");
    }
    File previous;
    for(double rate:{44100.0,48000.0,96000.0}){
        constexpr int length=1237;
        PlaylistExport job;
        if(job.begin(dir,source,rate,length,7).isNotEmpty())return failExport("begin");
        AudioBuffer<float> bus(2,Session::block);
        while(!job.complete()){
            if(!job.advance([&](int64_t pos,int n)->const AudioBuffer<float>&{
                for(int ch=0;ch<2;++ch)for(int i=0;i<n;++i)
                    bus.setSample(ch,i,(pos+i==0?0.25f:(pos+i==length-1?-0.5f:0.0f))*(ch?0.5f:1.0f));
                return bus;
            }))return failExport("write");
        }
        if(job.percent()!=100||!job.matches(rate,7))return failExport("completion state");
        auto output=job.finish();
        if(!output.existsAsFile()||output==source||output==previous)return failExport("output uniqueness");
        WavAudioFormat wav;
        std::unique_ptr<AudioFormatReader> reader(wav.createReaderFor(output.createInputStream().release(),true));
        if(!reader||reader->lengthInSamples!=length||reader->sampleRate!=rate||reader->numChannels!=2)return failExport("WAV metadata");
        AudioBuffer<float> samples(2,length);
        if(!reader->read(&samples,0,length,0,true,true)||std::abs(samples.getSample(0,0)-0.25f)>0.00001f||
           std::abs(samples.getSample(1,0)-0.125f)>0.00001f||std::abs(samples.getSample(0,length-1)+0.5f)>0.00001f||
           std::abs(samples.getSample(1,length-1)+0.25f)>0.00001f)return failExport("WAV content");
        previous=output;
    }
    if(source.loadFileAsString()!="original"||other.loadFileAsString()!="keep")return failExport("existing files changed");
    puts("PASS  playlist export");return 0;
}
