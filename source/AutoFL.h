#pragma once
#include "WindowsSetup.h"
#include <atomic>

namespace virgil {
// One preference per user. This shared state lives in the FL process only.
// Project state never turns on global settings or installs software.
struct FLPreferences {
    explicit FLPreferences(HKEY root):user(root),enabled(setup::automatic(root)){}
    HKEY user;
    bool enabled;
    std::atomic<int> candidates{0},instances{0};
    bool change(bool on){
        if(!setup::save(user,on))return false;
        enabled=on;
        return true;
    }
};

// All transitions are on the message thread apart from retirement, which may
// occur on a host worker. Count eligible instances without retaining pointers.
struct AutoFL {
    explicit AutoFL(FLPreferences* p):prefs(p){if(prefs)++prefs->instances;}
    ~AutoFL(){count(false);if(prefs)--prefs->instances;}
    AutoFL(const AutoFL&)=delete;
    FLPreferences* const prefs;
    bool enabled()const{return prefs&&prefs->enabled;}
    bool counted=false,waiting=false,cancelled=false;
    bool autoLinked=false,paused=false,portsChecked=false;
    int retry=0;
    void count(bool eligible){
        if(counted==eligible)return;
        counted=eligible;
        prefs->candidates.fetch_add(eligible?1:-1);
    }
    bool unique()const{return counted&&prefs->candidates==1;}
    void reset(){
        count(false);
        waiting=cancelled=paused=portsChecked=autoLinked=false;
        retry=0;
    }
};
}
