#pragma once
#include "Admission.h"

namespace diamond {
struct ContentSelection {std::size_t index{};int variant{-1};bool ambiguous{};};
// Range entries expose their resolved forms. Reuse the existing concrete
// composition admission, without allocating or choosing by folder order.
template<class Range>
ContentSelection selectContentVariant(const Range& catalog,const rock::api::weapon::WeaponCompositionStateV1& state,
    std::span<const rock::api::weapon::WeaponCompositionEntryV1> parts,CompatiblePart compatible=nullptr) noexcept {
    ContentSelection result;
    for(std::size_t i=0;i<catalog.size();++i) {
        const auto candidate=selectSlideVariant(catalog[i].forms,state,parts,compatible);
        if(candidate<0)continue;
        if(result.variant>=0){result.ambiguous=true;return result;}
        result.index=i;result.variant=candidate;
    }
    return result;
}
}
