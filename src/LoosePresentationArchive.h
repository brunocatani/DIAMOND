#pragma once
#include "MagazineAmmo.h"
#include <ROCK/WeaponPartsV1_7.h>
#include <cstring>
namespace diamond::loose_presentation {
    namespace contract=rock::api::weaponparts::v1_7;
    struct Record {WeaponMagazineKey key{};contract::ItemState state{};};
    static_assert(offsetof(Record,state)==12&&sizeof(contract::ItemPart)==312);
    inline std::size_t recordBytes(const Record& r) {
        return sizeof(r.key)+offsetof(contract::ItemState,parts)+r.state.count*sizeof(contract::ItemPart);
    }
    inline bool validRecord(const Record& r,std::size_t bytes) {
        if(!r.key.valid()||r.state.size!=sizeof(r.state)||!r.state.count||r.state.count>contract::kMaxItemParts||bytes!=recordBytes(r))return false;
        for(std::uint32_t i=0;i<r.state.count;++i) {
            const auto& p=r.state.parts[i];
            if(!p.path[0]||!std::memchr(p.path,0,sizeof(p.path))||p.hidden>1||!std::isfinite(p.local.scale)||p.local.scale<0)return false;
            for(float f:p.local.rotate)if(!std::isfinite(f))return false;
            for(float f:p.local.translate)if(!std::isfinite(f))return false;
            for(std::uint32_t j=0;j<i;++j)if(!std::strcmp(p.path,r.state.parts[j].path))return false;
        }
        return true;
    }
}
