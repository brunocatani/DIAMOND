#include "Admission.h"
#include <algorithm>

namespace diamond {
bool matchesComposition(const ResolvedForms& expected,const rock::api::weapon::WeaponCompositionStateV1& state,
    std::span<const rock::api::weapon::WeaponCompositionEntryV1> entries) noexcept {
    if(!expected.weapon||state.weaponFormId!=expected.weapon||!state.weaponGenerationKey||
        expected.modCount==0||expected.modCount>expected.mods.size()||state.entryCount!=entries.size())return false;
    std::array<std::uint32_t,64> active{};std::size_t count=0;
    constexpr auto enabled=static_cast<std::uint32_t>(rock::api::weapon::WeaponCompositionFlagV1::Active);
    constexpr auto disabled=static_cast<std::uint32_t>(rock::api::weapon::WeaponCompositionFlagV1::Disabled);
    for(const auto& entry:entries) {
        if(!(entry.flags&enabled)||(entry.flags&disabled))continue;
        if(!entry.omodFormId||count==active.size())return false;
        if(std::find(active.begin(),active.begin()+count,entry.omodFormId)!=active.begin()+count)return false;
        active[count++]=entry.omodFormId;
    }
    if(count!=expected.modCount)return false;
    for(std::size_t i=0;i<count;++i)
        if(!expected.mods[i]||std::find(active.begin(),active.begin()+count,expected.mods[i])==active.begin()+count)return false;
    return true;
}
std::uint64_t resolveSource(std::string_view path,std::uint64_t generation,
    std::span<const rock::api::weaponparts::SourceV1> sources) noexcept {
    if(path.empty()||!generation)return 0;
    const auto name=[](const auto& node){
        const auto end=std::find(std::begin(node.name),std::end(node.name),'\0');
        return std::string_view(node.name,static_cast<std::size_t>(end-std::begin(node.name)));
    };
    std::uint64_t result=0;
    for(const auto& source:sources) {
        if(source.weaponGenerationKey!=generation||!source.sourceKey)continue;
        auto remaining=path;
        const auto* node=&source;
        bool matched=false;
        // Source path depth is bounded independently of a malformed/cyclic catalog.
        for(std::size_t depth=0;depth<64&&node;++depth) {
            const auto separator=remaining.find_last_of('/');
            const auto component=separator==std::string_view::npos?remaining:remaining.substr(separator+1);
            if(name(*node)!=component)break;
            if(separator==std::string_view::npos){matched=true;break;}
            remaining=remaining.substr(0,separator);
            const auto parentKey=node->parentKey;
            node=nullptr;
            for(const auto& parent:sources)if(parent.sourceKey==parentKey&&parent.weaponGenerationKey==generation){
                if(node)return 0;
                node=&parent;
            }
        }
        if(matched){if(result)return 0;result=source.sourceKey;}
    }
    return result;
}
}
