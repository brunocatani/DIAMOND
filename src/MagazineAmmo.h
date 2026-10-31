#pragma once
#include "SlideMotion.h"
#include "ChamberFeed.h"
#include <algorithm>
#include <array>
#include <compare>
#include <span>

namespace diamond {
struct WeaponMagazineKey {
    std::uint32_t weapon{},owner{},unique{};
    auto operator<=>(const WeaponMagazineKey&) const = default;
    // Native drops move the identity to {weapon, worldReference, 0}; pickup
    // moves that exact reference back to an inventory owner/unique ID. Only
    // a zero owner is deletion. A zero inventory ID alone is not deletion.
    bool valid() const noexcept {return weapon&&owner&&unique<=65535;}
};
struct MagazineRounds {
    std::uint32_t reference{},fullForm{},emptyForm{},capacity{},rounds{},ammoForm{};
    bool valid() const noexcept {return reference&&fullForm&&emptyForm&&capacity&&capacity<=65535&&rounds<=capacity;}
};
enum MagazineAmmoFlag : std::uint32_t { Chamber=1, Installed=2, SpentCase=4, ManualCatch=8, NeedsCycle=16, CatchOpen=32, ReserveSeparated=64 };
struct InstalledMagazine {
    WeaponMagazineKey key;
    std::uint32_t fullForm{},emptyForm{},capacity{},rounds{},flags{};
    // A save/unbind during the short extraction clip must not lose its rounds.
    // Pending extraction becomes a world reference once, before its entry clears.
    std::uint32_t pendingRoundsPlusOne{},dropCell{};
    rock::api::Transform dropWorld;
    std::uint32_t ammoForm{};
    MechanismState mechanism;
    bool valid() const noexcept {
        return key.valid()&&mechanism.valid()&&fullForm&&emptyForm&&capacity&&capacity<=65535&&rounds<=capacity&&!(flags&~(127u|ChamberFeed::storageMask))&&ChamberFeed::validStoredFlags(flags,rounds)&&
            !((flags&Chamber)&&((flags&SpentCase)||(flags&ChamberFeed::knownFlag)))&&((flags&Installed)||!rounds)&&
            pendingRoundsPlusOne<=capacity+1&&(!pendingRoundsPlusOne||(dropCell&&validTransform(dropWorld)));
    }
    std::uint32_t loaded() const noexcept {return rounds+((flags&Chamber)?1u:0u);}
};
// Fixed storage, no evictions and no allocation in the frame path. All access
// belongs to the frame owner under MagazinePersistence's nonblocking frame lock.
class MagazineAmmo {
public:
    static constexpr std::size_t kWorldLimit=4096,kWeaponLimit=256;
    bool available{true};
    std::span<const MagazineRounds> world() const noexcept {return {world_.data(),worldCount_};}
    std::span<const InstalledMagazine> weapons() const noexcept {return {weapons_.data(),weaponCount_};}
    MagazineRounds* find(std::uint32_t reference) noexcept {
        auto end=world_.begin()+worldCount_,i=std::lower_bound(world_.begin(),end,reference,[](const auto& a,auto b){return a.reference<b;});
        return i!=end&&i->reference==reference?&*i:nullptr;
    }
    InstalledMagazine* find(const WeaponMagazineKey& key) noexcept {
        auto end=weapons_.begin()+weaponCount_,i=std::lower_bound(weapons_.begin(),end,key,[](const auto& a,const auto& b){return a.key<b;});
        return i!=end&&i->key==key?&*i:nullptr;
    }
    bool add(const MagazineRounds& value) noexcept {
        if(!available||!value.valid()||worldCount_==kWorldLimit||find(value.reference))return false;
        const auto i=std::lower_bound(world_.begin(),world_.begin()+worldCount_,value.reference,[](const auto& a,auto b){return a.reference<b;});
        std::move_backward(i,world_.begin()+worldCount_,world_.begin()+worldCount_+1);*i=value;++worldCount_;return true;
    }
    bool add(const InstalledMagazine& value) noexcept {
        if(!available||!value.valid()||weaponCount_==kWeaponLimit||find(value.key))return false;
        const auto i=std::lower_bound(weapons_.begin(),weapons_.begin()+weaponCount_,value.key,[](const auto& a,const auto& b){return a.key<b;});
        std::move_backward(i,weapons_.begin()+weaponCount_,weapons_.begin()+weaponCount_+1);*i=value;++weaponCount_;return true;
    }
    bool remove(std::uint32_t reference) noexcept {
        auto* value=find(reference);if(!value)return false;
        std::move(value+1,world_.data()+worldCount_,value);world_[--worldCount_]={};return true;
    }
    bool remove(const WeaponMagazineKey& key) noexcept {
        auto* value=find(key);if(!value)return false;
        std::move(value+1,weapons_.data()+weaponCount_,value);weapons_[--weaponCount_]={};return true;
    }
    bool changeIdentity(const WeaponMagazineKey& before,const WeaponMagazineKey& after) noexcept {
        if(!available||before==after)return false;
        auto* previous=find(before);
        // Creation can be queued before the frame first admits that item.
        // It must not erase an already admitted state for the new identity.
        if(!previous)return false;
        auto saved=*previous;
        if(after.valid()&&find(after)){available=false;return true;}
        remove(before);
        if(after.valid()){saved.key=after;if(!add(saved))available=false;}
        return true;
    }
    bool recoverPickup(std::uint32_t weapon,std::uint32_t reference,std::uint32_t container,std::uint32_t unique,std::int32_t count) noexcept {
        // ContainerChanged carries the exact consumed world reference even
        // when pickup preserves ExtraUniqueID and emits no identity change.
        if(!reference||!container||!unique||count!=1)return false;
        return changeIdentity({weapon,reference,0},{weapon,container,unique});
    }
    void clear() noexcept {worldCount_=weaponCount_=0;available=true;}
private:
    std::array<MagazineRounds,kWorldLimit> world_{};
    std::array<InstalledMagazine,kWeaponLimit> weapons_{};
    std::size_t worldCount_{},weaponCount_{};
};
}
