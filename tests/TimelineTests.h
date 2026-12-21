#pragma once
#include "Timeline.h"
#include <cstdio>
#include <limits>
using namespace virgil;
static int timelineBoundaryCases();
int timelineCases(){
    static_assert(overlap(-5,8,0,9).offset==5);
    static_assert(overlap(0,512,512,30).count==0);
    static_assert(overlap(767999,512,768000,720000).count==511);
    static_assert(overlap(1487998,512,768000,720000).count==2);
    static_assert(overlap(1488000,512,768000,720000).count==0);
    static_assert(overlap(INT64_MIN,512,0,720000).count==0);
    static_assert(overlap(INT64_MAX,512,0,720000).count==0);
    static_assert(overlap(11,512,-1,20).count==0);
    if(timelineBoundaryCases())return 3;
    int cases=0;
    for(int p=-20;p<60;++p)for(int start=0;start<25;++start)
    for(int len=0;len<19;++len)for(int n:{1,4,7,32,63}){
        auto r=overlap(p,n,start,len);
        for(int i=0;i<n;++i){
            bool expected=p+i>=start&&p+i<start+len;
            if(expected!=(i>=r.offset && i<r.offset+r.count))return 1;
            if(expected&&r.local+i-r.offset!=p+i-start)return 2;
        }
        ++cases;
    }
    printf("PASS %d interval cases and 8 edge checks\n",cases);return 0;
}

static int timelineBoundaryCases(){
    const auto nan=std::numeric_limits<double>::quiet_NaN();
    const auto inf=std::numeric_limits<double>::infinity();
    if(validHz(nan)||validHz(inf)||validHz(7999)||validHz(384001)||!validHz(8000)||!validHz(384000))return 1;
    if(frameAt(-1,48000)!=-1||frameAt(nan,48000)!=-1||frameAt(inf,48000)!=-1||
       frameAt(1,0)!=-1||frameAt(0,48000)!=0||frameAt(0.5,48000)!=24000||
       frameAt(double(std::numeric_limits<int64_t>::max()),48000)!=-1)return 1;
    if(outputFrames(0,48000,44100)!=0||outputFrames(-1,48000,44100)!=0||
       outputFrames(1,0,44100)!=0||outputFrames(1,48000,0)!=0||
       outputFrames(1,384000,8000)!=1||outputFrames(48000,48000,44100)!=44100)return 1;
    if(legacyAnchor(-1,48000)!=-1||legacyAnchor(1,0)!=-1||legacyAnchor(48000,48000)!=1)return 1;
    for(int n=-2;n<=0;++n)
        if(overlap(1,n,0,2).count||overlap(0,1,n-1,2).count)return 1;
    if(overlap(0,0,0,1).count||overlap(0,1,0,0).count||overlap(0,1,-1,1).count||
       overlap(-1,1,0,1).count||overlap(1,1,0,1).count)return 1;
    return 0;
}
