#pragma once
#include "MagazineAmmo.h"
#include <ROCK/WeaponParts.h>
#include <RPS/Runtime/SavedForm.h>
#include <cmath>
#include <cstring>
namespace diamond::loose_presentation {
    namespace contract=rock::api::weaponparts;
    namespace saved_forms=RPS::Runtime::SavedForms;
    struct Record {WeaponMagazineKey key{};contract::ItemState state{};};
    static_assert(sizeof(WeaponMagazineKey)==12&&sizeof(contract::ItemPart)==312);
    // The co-save layout is DIAMOND's own, never a provider record. Version 3:
    // the weapon and owner as saved forms (plugin and local ID), the unique ID,
    // the part count and the parts. Version 2 held the raw key (weapon, owner,
    // unique), the count and the parts; version 1 saves wrote ROCK 0.9's item
    // state raw, which put a size field between the key and the count. Both
    // older versions are read with their raw form IDs left for F4SE to resolve.
    inline constexpr std::uint32_t kRecordVersion=3,kRecordVersionRawKey=2;
    // Bytes of a version 1 or 2 record.
    inline std::size_t recordBytes(std::uint32_t count,std::uint32_t version=kRecordVersionRawKey) noexcept {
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
    // write(const void*,size) and read(void*,size) return true when every byte
    // moved. saveForm(std::uint32_t) -> std::optional<SavedForm>.
    template<class Write,class SaveForm> bool writeRecord(const Record& r,Write&& write,SaveForm&& saveForm) {
        const auto weapon=saveForm(r.key.weapon),itemOwner=saveForm(r.key.owner);
        if(!weapon||!itemOwner)return false;
        return saved_forms::write(*weapon,write)&&saved_forms::write(*itemOwner,write)&&write(&r.key.unique,sizeof(r.key.unique))&&
            write(&r.state.count,sizeof(r.state.count))&&write(r.state.parts,static_cast<std::uint32_t>(r.state.count*sizeof(contract::ItemPart)));
    }
    // Version 3 resolves the key through resolve(const SavedForm&,std::uint32_t&)
    // -> bool and sets `unresolved` when a form did not resolve; versions 1 and 2
    // leave the raw key. False: the record is malformed.
    template<class Read,class Resolve> bool readRecord(std::uint32_t version,std::size_t bytes,Record& r,Read&& read,Resolve&& resolve,bool& unresolved) {
        r={};unresolved=false;std::uint32_t legacySize{};
        if(version==kRecordVersion) {
            if(bytes>UINT32_MAX)return false;
            auto remaining=static_cast<std::uint32_t>(bytes);
            const auto readBytes=[&](void* data,std::uint32_t length)->std::uint32_t{return read(data,length)?length:0u;};
            const auto weapon=saved_forms::read(readBytes,remaining);
            const auto itemOwner=weapon?saved_forms::read(readBytes,remaining):std::nullopt;
            if(!itemOwner||remaining<8||!read(&r.key.unique,sizeof(r.key.unique))||!read(&r.state.count,sizeof(r.state.count)))return false;
            remaining-=8;
            if(!r.state.count||r.state.count>contract::kMaxItemParts||remaining!=r.state.count*sizeof(contract::ItemPart))return false;
            if(!read(r.state.parts,static_cast<std::uint32_t>(r.state.count*sizeof(contract::ItemPart))))return false;
            unresolved=!resolve(*weapon,r.key.weapon)||!resolve(*itemOwner,r.key.owner);
            // An unresolved key is never validated: it holds no usable IDs.
            if(unresolved){r.key={};return true;}
            return validRecord(r);
        }
        if((version!=1&&version!=kRecordVersionRawKey)||bytes<recordBytes(0,version))return false;
        if(!read(&r.key,sizeof(r.key))||(version==1&&!read(&legacySize,sizeof(legacySize)))||!read(&r.state.count,sizeof(r.state.count)))return false;
        if(!r.state.count||r.state.count>contract::kMaxItemParts||bytes!=recordBytes(r.state.count,version))return false;
        return read(r.state.parts,static_cast<std::uint32_t>(r.state.count*sizeof(contract::ItemPart)))&&validRecord(r);
    }
}
