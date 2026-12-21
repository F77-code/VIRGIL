#pragma once
// Only synthetic impulses go through the renderer. No DAW, audio device,
// playback of user material, or file export is needed for this test.
static int rateCase(int sourceHz,int hostHz,int channels, Tool tool){
    const int frames=int(std::llround(3.923*sourceHz));
    auto clip=std::make_shared<Clip>();
    clip->rate=sourceHz;
    clip->pcm.setSize(channels,frames);
    clip->pcm.clear();
    clip->file=File::getSpecialLocation(File::tempDirectory).getChildFile("RateMarker.wav");
    for(int ch=0;ch<channels;++ch)clip->pcm.setSample(ch,sourceHz,0.5f);
    printf("TEST %d -> %d Hz, %d ch\n",sourceHz,hostHz,channels);
    const auto path=findModule(tool);
    Session s;
    auto err=s.open(path,clip,130,nullptr,{},nullptr,tool,{},hostHz);
    if(err.isNotEmpty())return fail(err);
    auto& dc=s.document->getDocumentController();
    for(int i=0;i<350;++i){
        pump(50);dc.notifyModelUpdates();
        if(i>24&&!s.updates->busy&&clip->reads>0)break;
    }
    printf("ARA reads %d, output frames %lld\n",clip->reads.load(),(long long)s.renderFrames);
    if(s.updates->busy||clip->reads==0)return fail("Analysis");
    if(s.renderRate!=hostHz||s.clip->rate!=sourceHz||s.renderFrames!=std::llround(double(frames)*hostHz/sourceHz))
        return fail("Source or output timing");
    auto verify=[&](int hz){
        float peak=0;int64_t peakFrame=-1;
        for(int64_t start=0;start<s.renderFrames;start+=512){
            int n=(int)jmin<int64_t>(512,s.renderFrames-start);
            s.process(start,n);
            for(int i=0;i<n;++i){
                auto value=std::abs(s.bus.getSample(0,i));
                if(!std::isfinite(value))return fail("Non-finite sample");
                if(value>peak){peak=value;peakFrame=start+i;}
            }
        }
        printf("Impulse at %lld, expected %d, peak %.6f\n",(long long)peakFrame,hz,peak);
        if(peak<=0.00001f||std::abs(peakFrame-hz)>2)return fail("Impulse position");
        return 0;
    };
    if(verify(hostHz))return 1;
    s.prepareRenderer(sourceHz);
    if(s.renderFrames!=frames||verify(sourceHz))return fail("Change rate");
    puts("PASS  render timing + reprepare");
    return 0;
}
static int rateBoundaries(){
    if(frameAt(-1,44100)!=-1||frameAt(0,48000)!=0||frameAt(1,0)!=-1||
       frameAt(legacyAnchor(768000,48000),44100)!=705600||
       outputFrames(188304,48000,44100)!=173004||
       outputFrames(1,48000,8000)!=1||outputFrames(0,48000,44100)!=0)
        return fail("Anchor and length");
    for(int sr:{44100,48000,96000})for(int hz:{44100,48000,96000}){
        for(int n:{33,255,48000,188304,10000003}){
            const auto length=outputFrames(n,sr,hz), start=frameAt(7.5,hz);
            if(std::abs(double(length)/hz-double(n)/sr)>0.50001/hz||
                overlap(start+length-1,1024,start,length).count!=1||
                overlap(start+length,1024,start,length).count!=0)return fail("Rate region boundary");
        }
    }
    puts("PASS  anchors + 45 rate boundaries + state");
    return 0;
}
static int checkRates(Tool tool){
    int failures=rateCase(48000,44100,2,tool);
    failures+=rateCase(44100,48000,1,tool);
    return failures;
}
