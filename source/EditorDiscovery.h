#pragma once
#include "Editors.h"
#include <pluginterfaces/base/ipluginbase.h>
#include <pluginterfaces/vst/ivstaudioprocessor.h>
#include <ARA_API/ARAVST3.h>

namespace virgil {
// Only inspect the factory's class list. JUCE's slow scan would create an
// additional, temporary IComponent before the actual host context is set.
namespace discovery {
struct Factory {
    using Entry=bool (PLUGIN_API*)();
    DynamicLibrary library;
    Entry exitModule=nullptr;
    Steinberg::IPluginFactory* api=nullptr;
    Factory()=default;
    Factory(const Factory&)=delete;
    Factory& operator=(const Factory&)=delete;
    ~Factory(){
        if(api)api->release();
        if(exitModule)exitModule();
    }
    bool open(const File& binary){
        if(!library.open(binary.getFullPathName()))return false;
        auto get=reinterpret_cast<GetFactoryProc>(library.getFunction("GetPluginFactory"));
        if(!get)return false;
        auto init=reinterpret_cast<Entry>(library.getFunction("InitDll"));
        if(init&&!init())return false;
        exitModule=reinterpret_cast<Entry>(library.getFunction("ExitDll"));
        api=get();
        return api!=nullptr;
    }
};

// Match JUCE 8.0.12's VST3ModuleHandle lookup, including its legacy ID.
template<class Range> int cidHash(const Range& values){
    uint32_t h=0;
    for(auto x:values)h=h*31u+static_cast<uint32_t>(x);
    return static_cast<int>(h);
}
inline String inspect(Steinberg::IPluginFactory& api,Tool tool,PluginDescription& result){
    const auto count=api.countClasses();
    if(count<=0||count>4096)return "Invalid VST3 class list";
    StringArray ara;
    std::vector<Steinberg::PClassInfo> effects;
    for(int i=0;i<count;++i){
        Steinberg::PClassInfo info{};
        if(api.getClassInfo(i,&info)!=Steinberg::kResultOk)continue;
        info.category[sizeof(info.category)-1]=0;
        info.name[sizeof(info.name)-1]=0;
        auto name=String::fromUTF8(info.name).trim();
        if(!name.containsIgnoreCase(nameOf(tool)))continue;
        if(std::strcmp(info.category,kARAMainFactoryClass)==0)ara.add(name);
        if(std::strcmp(info.category,kVstAudioEffectClass)==0)effects.push_back(info);
    }
    if(effects.empty())return "No matching VST3 effect";
    for(const auto& info:effects){
        auto name=String::fromUTF8(info.name).trim();
        if(!ara.contains(name))continue;
        if(result.hasARAExtension)return "Multiple matching ARA effects";
        auto id=Steinberg::FUID(info.cid);
        result.name=result.descriptiveName=name;
        result.pluginFormatName="VST3";
        result.uniqueId=cidHash(std::array{ id.getLong1(),id.getLong2(),id.getLong3(),id.getLong4() });
        result.deprecatedUid=cidHash(info.cid);
        result.hasARAExtension=true;
    }
    return result.hasARAExtension?String{}:String("Matching ARA factory not found");
}
struct Cached {
    PluginDescription desc;
    int64_t bytes=0;
    bool matches(const String& path,int64_t size,Time modified)const{
        return desc.fileOrIdentifier==path&&bytes==size&&desc.lastFileModTime==modified;
    }
};
inline String describe(const File& module,Tool tool,PluginDescription& result){
    if(!module.getFileName().equalsIgnoreCase(fileOf(tool)))return "Select "+fileOf(tool);
    const auto binary=module.isDirectory()?module.getChildFile("Contents/x86_64-win").getChildFile(fileOf(tool)):module;
    if(!binary.existsAsFile())return "Missing Windows x64 module";
    // Access only on the host message thread. Cache metadata, never factory or context pointers.
    static std::array<Cached,2> cache;
    auto& hit=cache[size_t(tool)];
    auto path=binary.getFullPathName();
    auto size=binary.getSize();
    auto modified=binary.getLastModificationTime();
    if(hit.matches(path,size,modified)){
        result=hit.desc;return {};
    }
    Factory factory;
    if(!factory.open(binary))return "Could not open VST3 factory";
    PluginDescription d;
    auto error=inspect(*factory.api,tool,d);
    if(error.isNotEmpty())return error;
    d.fileOrIdentifier=path;
    d.lastFileModTime=modified;
    hit={d,size};
    result=d;
    return {};
}
}
}
