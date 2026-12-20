#pragma once
// Build a temporary 48 kHz mono WAV, one impulse followed by silence.
static String marker(Clip& clip,const File& path){
    {
        auto stream=path.createOutputStream();
        if(!stream)return "Temporary file unavailable";
        auto writer=std::unique_ptr<AudioFormatWriter>(
            WavAudioFormat().createWriterFor(stream.get(),48000,1,16,{},0));
        if(!writer)return "WAV writer unavailable";
        stream.release();
        AudioBuffer<float> pcm(1,144000);
        pcm.clear();
        pcm.setSample(0,0,0.125f);
        if(!writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples()))return "WAV write failed";
    }
    return clip.load(path);
}

static bool checkArchiveBounds(){
    Archive archive("test");
    MemoryBlock data;
    auto w=reinterpret_cast<ARAArchiveWriterHostRef>(&data);
    auto r=reinterpret_cast<ARAArchiveReaderHostRef>(&data);
    ARAByte bytes[]{42,15},out[4]{};
    if(!archive.writeBytesToArchive(w,2,2,bytes)||archive.getArchiveSize(r)!=4)return false;
    if(!archive.readBytesFromArchive(r,0,4,out)||out[0]||out[1]||out[2]!=42||out[3]!=15)return false;
    return !archive.readBytesFromArchive(r,3,2,out)
        && !archive.writeBytesToArchive(w,128u<<20,2,bytes)
        && !archive.readBytesFromArchive(r,std::numeric_limits<ARASize>::max(),1,out)
        && archive.getArchiveSize(r)==4;
}
