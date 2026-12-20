#pragma once
#include "Timeline.h"
#include <cstdio>
#include <limits>
using namespace virgil;
int timelineCases(){
    static_assert(overlap(-5,8,0,9).offset==5);
    static_assert(overlap(0,512,512,30).count==0);
    static_assert(overlap(767999,512,768000,720000).count==511);
    static_assert(overlap(1487998,512,768000,720000).count==2);
    static_assert(overlap(1488000,512,768000,720000).count==0);
    static_assert(overlap(INT64_MIN,512,0,720000).count==0);
    static_assert(overlap(INT64_MAX,512,0,720000).count==0);
    static_assert(overlap(11,512,-1,20).count==0);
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
