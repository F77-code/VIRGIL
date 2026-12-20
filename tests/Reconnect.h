#pragma once
// Run only in the Windows test process, outside FL. The test WAV contains
// one impulse and silence. No transport, rendered music, or project files.
static int connectFixture(const File& module, Session& session, int channels,int bits,int rate,int frames,Session* other=nullptr){
    TemporaryFile marker(".wav");
    {
        auto out=marker.getFile().createOutputStream();
        if(!out)return fail("Temporary WAV");
        auto writer=std::unique_ptr<AudioFormatWriter>(WavAudioFormat().createWriterFor(out.get(),rate,channels,bits,{},0));
        if(!writer)return fail("WAV writer");
        out.release();
        AudioBuffer<float> pcm(channels,frames);
        pcm.clear();
        for(int ch=0;ch<channels;++ch)pcm.setSample(ch,0,0.125f);
        if(!writer->writeFromAudioSampleBuffer(pcm,0,frames))return fail("WAV write");
    }
    auto clip=std::make_shared<Clip>();
    auto err=clip->load(marker.getFile());
    if(err.isNotEmpty())return fail(err);
    if(clip->pcm.getNumSamples()!=frames||clip->pcm.getNumChannels()!=channels||clip->rate!=rate)
        return fail("WAV shape mismatch");
    printf("CONNECT %d Hz, %d ch, %d bit, %d frames ... ",rate,channels,bits,frames);
    err=session.open(module,clip,130);
    if(err.isNotEmpty())return fail(err);
    auto& dc=session.document->getDocumentController();
    for(int attempt=0;attempt<350;++attempt){
        pump(50);dc.notifyModelUpdates();
        if(other)other->document->getDocumentController().notifyModelUpdates();
        if(attempt>=25&&!session.updates->busy&&clip->reads>0)break;
    }
    if(session.updates->busy||clip->reads==0){
        printf("FAIL, busy=%d reads=%d\n",int(session.updates->busy.load()),clip->reads.load());
        return 1;
    }
    printf("PASS, %d reads\n",clip->reads.load());
    return 0;
}
static int reconnect(){
    const auto path=findModule(Tool::vovious);
    if(!path.exists())return fail("Vovious not found");
    PluginDescription d;
    auto err=discovery::describe(path,Tool::vovious,d);
    if(err.isNotEmpty())return fail(err);
    if(!d.hasARAExtension||!d.uniqueId||d.name.isEmpty())return fail("Class metadata");
    puts("PASS  Vovious factory metadata (no probe component)");
    puts("TEST  Independent sessions, short WAVs, no overlapping documents");
    int failures=0;
    for(auto shape:std::array<std::array<int,4>,4>{{
        {1,16,48000,144000},{1,32,44100,162817},{2,32,44100,58673},{2,24,48000,72113}
    }}){
        {
            Session single;
            failures+=connectFixture(path,single,shape[0],shape[1],shape[2],shape[3]);
            printf("Closing ... ");
        }
        puts("closed");
        fflush(stdout);
    }
    printf("SERIAL  %d/4 passed\n",4-failures);
    if(failures)return 1;
    puts("TEST  Second document, same sample rate, both serviced");
    MemoryBlock archive, vst;
    std::shared_ptr<Clip> source;
    String id,uid;
    {
        Session first;
        if(connectFixture(path,first,1,16,44100,132300))return 1;
        Session second;
        if(connectFixture(path,second,2,32,44100,58673,&first))return 1;
        if(second.uid.isEmpty()||first.uid==second.uid)return fail("Document identity");
        source=second.clip;
        id=second.archiveId;
        uid=second.uid;
        auto& dc=second.document->getDocumentController();
        if(!dc.storeObjectsToArchive(reinterpret_cast<ARAArchiveWriterHostRef>(&archive),nullptr)
           ||!archive.getSize())return fail("Archive save");
        second.instance->getStateInformation(vst);
    }
    puts("TEST  Restore second ARA archive after closing both documents");
    Session reopened;
    err=reopened.open(path,source,130,&archive,id,&vst,Tool::vovious,uid);
    if(err.isNotEmpty())return fail(err);
    if(reopened.uid!=uid||reopened.sourceKey!="source-"+uid||reopened.editKey!="edit-"+uid)
        return fail("Restored IDs");
    puts("PASS  ARA archive reopened with original IDs");
    return 0;
}
