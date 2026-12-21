#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
namespace virgil {
using namespace juce;
enum class Tool { vovious, melodyne };
inline String nameOf(Tool tool){return tool==Tool::melodyne?"Melodyne":"Vovious";}
inline String fileOf(Tool tool){return nameOf(tool)+".vst3";}
inline File findModuleIn(Tool tool,const File& base){
    auto name=fileOf(tool);
    for(auto prefix:{"","Celemony/","DoublePi/","DoublePi Technologies/"}){
        auto f=base.getChildFile(prefix+name);
        if(f.exists())return f;
    }
    auto found=base.findChildFiles(File::findFilesAndDirectories,true,name);
    return found.isEmpty()?File():found[0];
}
inline File findModule(Tool tool){
    return findModuleIn(tool,File::getSpecialLocation(File::globalApplicationsDirectory).getChildFile("Common Files/VST3"));
}
struct EditState {
    String id,uid;
    MemoryBlock archive,plugin;
    double tempo=120;
    bool stored()const{return archive.getSize()!=0;}
    bool read(const ValueTree& node){
        if(!node.isValid())return true;
        if(auto* blob=node.getProperty("ara").getBinaryData())archive=*blob;
        if(auto* blob=node.getProperty("vst").getBinaryData())plugin=*blob;
        id=node["id"].toString();
        uid=node["documentUid"].toString();
        if(uid.isNotEmpty()&&(uid.length()!=32||!uid.containsOnly("0123456789abcdefABCDEF")))return false;
        tempo=double(node.getProperty("tempo",120.));
        if(!stored())return id.isEmpty()&&plugin.getSize()==0;
        return id.isNotEmpty()&&std::isfinite(tempo)&&tempo>0;
    }
    void write(ValueTree& root,Tool tool)const{
        if(!stored())return;
        ValueTree v{Identifier(nameOf(tool))};
        v.setProperty("tempo",tempo,nullptr);
        v.setProperty("id",id,nullptr);
        if(uid.isNotEmpty())v.setProperty("documentUid",uid,nullptr);
        v.setProperty("ara",var(archive),nullptr);
        v.setProperty("vst",var(plugin),nullptr);
        root.addChild(v,-1,nullptr);
    }
};
struct EditorState {
    Tool selected=Tool::vovious;
    std::array<EditState,2> edits;
    EditState& current(){return edits[size_t(selected)];}
    bool stored()const{return edits[0].stored()||edits[1].stored();}
    void write(ValueTree& root)const{
        root.setProperty("editor",nameOf(selected),nullptr);
        edits[0].write(root,Tool::vovious);
        edits[1].write(root,Tool::melodyne);
    }
    bool read(const ValueTree& root){
        *this=EditorState{};
        if(root.hasType("Virgil1"))return edits[0].read(root);
        if(!root.hasType("Virgil2"))return false;
        const auto name=root["editor"].toString();
        if(name=="Melodyne")selected=Tool::melodyne;
        else if(name!="Vovious")return false;
        for(auto node:root){
            const auto key=node.getType().toString();
            if(key!="Vovious"&&key!="Melodyne")return false;
            auto& target=edits[key=="Melodyne"?1:0];
            if(target.stored()||!target.read(node)||!target.stored())return false;
        }
        return true;
    }
};
}
