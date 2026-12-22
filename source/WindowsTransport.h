#pragma once
#include "WindowsMidiOutput.h"

namespace virgil {
class WindowsTransport : public WindowsMidiOutput {
public:
    bool setup()const{
        return device()!=UINT(-1)||WindowsMidiService::create(api.activate,[](LPCWSTR reply){
            return bool(juce::JSON::parse(juce::String(reply)).getProperty("success",false));
        });
    }
};
}
