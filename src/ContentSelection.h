#pragma once
#include "Admission.h"

namespace diamond {
// ambiguous: more than one pack claims the configuration. The newest
// installed pack (entries exposing `installed`) is selected and `ignored`
// names the other claimant (owner, 2026-10-08: a conflict is logged, never
// a disabled reload). Equal times keep the first in catalog order.
struct ContentSelection {std::size_t index{};int variant{-1};bool ambiguous{};std::size_t ignored{};};
// Range entries expose their resolved forms. Reuse the existing concrete
// composition admission, without allocating.
template<class Range>
ContentSelection selectContentVariant(const Range& catalog,const rock::api::weapon::WeaponCompositionStateV1& state,
    std::span<const rock::api::weapon::WeaponCompositionEntryV1> parts,CompatiblePart compatible=nullptr) noexcept {
    ContentSelection result;
    for(std::size_t i=0;i<catalog.size();++i) {
        const auto candidate=selectSlideVariant(catalog[i].forms,state,parts,compatible);
        if(candidate<0)continue;
        if(result.variant>=0) {
            result.ambiguous=true;
            bool newer=false;
            if constexpr(requires{catalog[i].installed;})newer=catalog[i].installed>catalog[result.index].installed;
            if(!newer){result.ignored=i;continue;}
            result.ignored=result.index;
        }
        result.index=i;result.variant=candidate;
    }
    return result;
}
}
