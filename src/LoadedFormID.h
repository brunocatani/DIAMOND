#pragma once
#include "Profile.h"
#include <cstring>

namespace diamond {
// The installed Daytripper assigns TESFile's light index but does not export
// GetCompiledFileCollectionExtern. CommonLib LookupFormID then takes its vanilla
// VR branch and drops that index (Thanatos FE00059E instead of FE00B59E).
// Use the assigned indexes and verify the actual form's originating plugin;
// neither an unavailable collection export nor a guessed load order is needed.
template<class Form,class DataHandler>
std::uint32_t loadedFormID(DataHandler& handler,const FormKey& key) {
    if(key.plugin.empty()||!key.localId||key.localId>0x00ffffff)return 0;
    const auto* file=handler.LookupModByName(key.plugin);
    if(!file||file->compileIndex==0xff)return 0;
    std::uint32_t id=(static_cast<std::uint32_t>(file->compileIndex)<<24)|key.localId;
    if(file->compileIndex==0xfe&&file->IsLight()) {
        if(file->smallFileCompileIndex>0xfff||key.localId>0xfff)return 0;
        id|=static_cast<std::uint32_t>(file->smallFileCompileIndex)<<12;
    }
    const auto* form=Form::GetFormByID(id);
    const auto* origin=form?form->GetFile(0):nullptr;
    if(!origin)return 0;
    const auto name=origin->GetFilename();
    if(name.size()!=key.plugin.size()||_strnicmp(name.data(),key.plugin.data(),name.size())!=0)return 0;
    return id;
}
}
