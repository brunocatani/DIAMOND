#pragma once
#include "MagazineAmmo.h"
#include <ROCK/WeaponParts.h>
#include <cmath>
#include <cstring>
namespace diamond::loose_presentation {
    namespace contract=rock::api::weaponparts;
    struct Record {WeaponMagazineKey key{};contract::ItemState state{};};
    static_assert(sizeof(WeaponMagazineKey)==12&&sizeof(contract::ItemPart)==312);
    // The co-save layout is DIAMOND's own, never a provider record: the key,
    // the part count and the parts. Version 1 saves wrote ROCK 0.9's item
    // state raw, which put a size field between the key and the count.
    inline constexpr std::uint32_t kRecordVersion=2;
    inline std::size_t recordBytes(std::uint32_t count,std::uint32_t version=kRecordVersion) noexcept {
        return sizeof(WeaponMagazineKey)+(version==1?8u:4u)+std::size_t(count)*sizeof(contract::ItemPart);
    }
    inline bool validRecord(const Record& r) noexcept {
        if(!r.key.valid()||!r.state.count||r.state.count>contract::kMaxItemParts)return false;
        for(std::uint32_t i=0;i<r.state.count;++i) {
            const auto& p=r.state.parts[i];
            if(!p.path[0]||!std::memchr(p.path,0,sizeof(p.path))||p.hidden>1||!std::isfinite(p.local.scale)||p.local.scale<0)return false;
            for(float f:p.local.rotate)if(!std::isfinite(f))return false;
            for(float f:p.local.translate)if(!std::isfinite(f))return false;
            for(std::uint32_t j=0;j<i;++j)if(!std::strcmp(p.path,r.state.parts[j].path))return false;
        }
        return true;
    }
    // write(const void*,size) and read(void*,size) return true when every byte moved.
    template<class Write> bool writeRecord(const Record& r,Write&& write) {
        return write(&r.key,sizeof(r.key))&&write(&r.state.count,sizeof(r.state.count))&&
            write(r.state.parts,static_cast<std::uint32_t>(r.state.count*sizeof(contract::ItemPart)));
    }
    template<class Read> bool readRecord(std::uint32_t version,std::size_t bytes,Record& r,Read&& read) {
        r={};std::uint32_t legacySize{};
        if((version!=1&&version!=kRecordVersion)||bytes<recordBytes(0,version))return false;
        if(!read(&r.key,sizeof(r.key))||(version==1&&!read(&legacySize,sizeof(legacySize)))||!read(&r.state.count,sizeof(r.state.count)))return false;
        if(!r.state.count||r.state.count>contract::kMaxItemParts||bytes!=recordBytes(r.state.count,version))return false;
        return read(r.state.parts,static_cast<std::uint32_t>(r.state.count*sizeof(contract::ItemPart)))&&validRecord(r);
    }
}
