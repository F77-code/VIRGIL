#pragma once
#include "../source/Transport.h"
#include <cstdio>
#include <limits>
#include <thread>
inline int transportTests() {
    virgil::LocalTransport t;
    int errors = 0;
    auto check = [&](bool ok, int line) { if (!ok) { std::printf("Transport test failed: %d\n", line); ++errors; } };
#define TRANSPORT_CHECK(x) check((x), __LINE__)
    TRANSPORT_CHECK(!t.requested());
    TRANSPORT_CHECK(!t.next(64, 48000, 256, false).playing);
    t.start(); TRANSPORT_CHECK(t.requested());
    auto a = t.next(64, 48000, 256, false);
    TRANSPORT_CHECK(a.playing && a.start == 0 && a.count == 64);
    t.stop(); TRANSPORT_CHECK(!t.next(64, 48000, 256, false).playing);
    t.start(); TRANSPORT_CHECK(t.next(64, 48000, 256, false).start == 64);
    t.seek(0); TRANSPORT_CHECK(t.next(64, 48000, 256, false).start == 0);
    t.seek(192.0 / 48000); a = t.next(128, 48000, 256, false);
    TRANSPORT_CHECK(a.playing && a.start == 192 && a.count == 64 && !t.requested());
    t.start(); TRANSPORT_CHECK(t.next(64, 48000, 256, false).start == 0);
    t.setCycle(64.0 / 48000, 128.0 / 48000); t.enableCycle(true);
    t.seek(128.0 / 48000); a = t.next(128, 48000, 256, false);
    TRANSPORT_CHECK(a.start == 128 && a.count == 64);
    TRANSPORT_CHECK(t.next(64, 48000, 256, false).start == 64);
    t.seek(250.0 / 48000); TRANSPORT_CHECK(t.next(64, 48000, 256, false).start == 64);
    t.setCycle(192.0 / 48000, 128.0 / 48000); t.seek(192.0 / 48000);
    TRANSPORT_CHECK(t.next(64, 48000, 256, false).start == 192);
    TRANSPORT_CHECK(t.next(64, 48000, 256, false).start == 192);
    t.setCycle(220.0 / 48000, 128.0 / 48000); t.seek(220.0 / 48000);
    TRANSPORT_CHECK(t.next(64, 48000, 256, false).count == 36);
    TRANSPORT_CHECK(!t.requested());
    t.start(); TRANSPORT_CHECK(!t.next(64, 48000, 256, true).playing);
    TRANSPORT_CHECK(!t.next(64, 48000, 256, false).playing && !t.requested());
    t.start(); t.cancel(); TRANSPORT_CHECK(!t.requested());
    t.start(); TRANSPORT_CHECK(t.next(64, 48000, 256, false).start == 0);
    t.enableCycle(false); t.seek(-1); TRANSPORT_CHECK(t.next(64, 48000, 256, false).start == 0);
    t.seek(std::numeric_limits<double>::quiet_NaN()); TRANSPORT_CHECK(t.next(64, 48000, 256, false).start == 0);
    TRANSPORT_CHECK(!t.next(64, 0, 256, false).playing);
    TRANSPORT_CHECK(!t.next(64, 48000, 0, false).playing);
    TRANSPORT_CHECK(!t.next(0, 48000, 256, false).playing);
    t.setCycle(1,1);t.enableCycle(true);t.seek(0);t.start();
    TRANSPORT_CHECK(t.next(128,48000,256,false).count==128);
    t.setCycle(0,0);TRANSPORT_CHECK(t.next(64,48000,256,false).start==128);
    t.seek(7999.0);TRANSPORT_CHECK(!t.next(64,384000,-1,false).playing);
    TRANSPORT_CHECK(t.next(64,384000,3072000000LL,false).start==3071616000LL);
    t.stop();TRANSPORT_CHECK(!t.next(64,44100,800,true).playing);
    t.seek(1./384000);t.start();TRANSPORT_CHECK(t.next(64,384000,256,false).start==1);
    // Concurrent position and transport producers must preserve each other's bits.
    std::thread commands([&]{for(int j=0;j<10000;++j){t.stop();t.start();}});
    for(int j=0;j<10000;++j)t.seek(double(j)/48000);
    commands.join();
    TRANSPORT_CHECK(t.requested()&&t.next(64,48000,48000,false).start==9999);
#undef TRANSPORT_CHECK
    return errors ? 1 : 0;
}
