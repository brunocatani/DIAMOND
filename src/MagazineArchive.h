#pragma once
#include "MagazineAmmo.h"
#include <RPS/Runtime/SavedForm.h>
#include <cstddef>
#include <cstring>
#include <optional>
#include <tuple>
#include <type_traits>
#include <vector>

namespace diamond::magazine_archive {
namespace saved_forms=RPS::Runtime::SavedForms;
// Version 5: a u32 count, then per entry the struct as stored before and each
// of its forms as a saved form (plugin and local ID; formsOf gives the order).
// The struct's own form fields still hold the saving session's IDs; a load
// replaces them with the resolved ones. Versions 1-4 hold the struct alone,
// its raw form IDs resolved through F4SE.
inline constexpr std::uint32_t worldType=0x4d414753,weaponType=0x574d4147,version=5,rawIdVersion=4;
static_assert(sizeof(MagazineRounds)==24&&sizeof(WeaponMagazineKey)==12&&sizeof(InstalledMagazine)==112);
static_assert(std::is_trivially_copyable_v<InstalledMagazine>);
inline auto formsOf(MagazineRounds& v) noexcept {return std::array{&v.reference,&v.fullForm,&v.emptyForm,&v.ammoForm};}
inline auto formsOf(InstalledMagazine& v) noexcept {return std::array{&v.key.weapon,&v.key.owner,&v.fullForm,&v.emptyForm,&v.dropCell,&v.ammoForm};}

namespace detail {
// saveForm(std::uint32_t) -> std::optional<SavedForm>. An entry with a form
// that cannot be saved is left out.
template<class Entry,class SaveForm> std::vector<std::byte> encode(std::span<const Entry> entries,SaveForm& saveForm) {
    std::vector<std::byte> out(sizeof(std::uint32_t));std::uint32_t count{};
    const auto put=[&](const void* data,std::uint32_t bytes){const auto* p=static_cast<const std::byte*>(data);out.insert(out.end(),p,p+bytes);return true;};
    for(Entry entry:entries) {
        const auto forms=formsOf(entry);
        std::array<saved_forms::SavedForm,std::tuple_size_v<decltype(forms)>> saved;
        bool complete=true;
        for(std::size_t i=0;i<forms.size()&&complete;++i) {
            auto form=saveForm(*forms[i]);
            if(form)saved[i]=std::move(*form);else complete=false;
        }
        if(!complete)continue;
        put(&entry,sizeof(entry));
        for(const auto& form:saved)(void)saved_forms::write(form,put);
        ++count;
    }
    std::memcpy(out.data(),&count,sizeof(count));
    return out;
}
enum class Outcome {Kept,Skipped,Invalid};
}

template<class Write,class SaveForm> bool save(const MagazineAmmo& ammo,Write&& write,SaveForm&& saveForm) {
    if(!ammo.available){(void)write(worldType,0u,nullptr,0u);return false;}
    const auto world=detail::encode(ammo.world(),saveForm),weapons=detail::encode(ammo.weapons(),saveForm);
    return write(worldType,version,world.data(),static_cast<std::uint32_t>(world.size()))&&
        write(weaponType,version,weapons.data(),static_cast<std::uint32_t>(weapons.size()));
}
// resolve(std::uint32_t&) -> bool remaps a raw ID (versions 1-4);
// resolveSaved(const SavedForm&,std::uint32_t&) -> bool resolves a saved form
// (version 5). False drops that entry; a malformed record disables the ledger.
template<class Next,class Read,class Resolve,class ResolveSaved> void load(MagazineAmmo& ammo,Next&& next,Read&& read,Resolve&& resolve,ResolveSaved&& resolveSaved) {
    ammo.clear();std::uint32_t type{},revision{},length{};unsigned seen{};
    for(unsigned n=0;n<64&&next(type,revision,length);++n) {
        if(type!=worldType&&type!=weaponType)continue;
        const auto bit=type==worldType?1u:2u;
        const auto limit=type==worldType?MagazineAmmo::kWorldLimit:MagazineAmmo::kWeaponLimit;
        if((seen&bit)||revision<1||revision>version){ammo.available=false;break;}seen|=bit;
        if(revision==version) {
            std::uint32_t remaining=length,count{};
            if(remaining<sizeof(count)||read(&count,sizeof(count))!=sizeof(count)||count>limit){ammo.available=false;break;}
            remaining-=sizeof(count);
            const auto readBytes=[&](void* data,std::uint32_t bytes){return static_cast<std::uint32_t>(read(data,bytes));};
            const auto one=[&](auto value)->detail::Outcome {
                constexpr auto stride=static_cast<std::uint32_t>(sizeof(value));
                if(remaining<stride||read(&value,stride)!=stride||!value.valid())return detail::Outcome::Invalid;
                remaining-=stride;
                bool resolved=true;
                for(auto* form:formsOf(value)) {
                    const auto saved=saved_forms::read(readBytes,remaining);
                    if(!saved)return detail::Outcome::Invalid;
                    if(resolved&&!resolveSaved(*saved,*form))resolved=false;
                }
                if(!resolved)return detail::Outcome::Skipped;
                return ammo.add(value)?detail::Outcome::Kept:detail::Outcome::Invalid;
            };
            for(std::uint32_t i=0;i<count&&ammo.available;++i) {
                const auto outcome=type==worldType?one(MagazineRounds{}):one(InstalledMagazine{});
                if(outcome==detail::Outcome::Invalid)ammo.available=false;
            }
            if(ammo.available&&remaining)ammo.available=false;
            if(!ammo.available)break;
            continue;
        }
        const auto stride=type==worldType?(revision==1?20u:sizeof(MagazineRounds)):(revision==1?92u:revision==2?96u:sizeof(InstalledMagazine));
        if(length%stride||length/stride>limit){ammo.available=false;break;}
        for(std::uint32_t i=0;i<length/stride;++i) {
            if(type==worldType) {
                MagazineRounds value{};
                if(read(&value,stride)!=stride||!value.valid()){ammo.available=false;break;}
                if(!resolve(value.reference)||!resolve(value.fullForm)||!resolve(value.emptyForm)||!resolve(value.ammoForm))continue;
                if(!ammo.add(value)){ammo.available=false;break;}
            }else {
                InstalledMagazine value{};
                if(read(&value,stride)!=stride||!value.valid()){ammo.available=false;break;}
                if(!resolve(value.key.weapon)||!resolve(value.key.owner)||!resolve(value.fullForm)||!resolve(value.emptyForm)||!resolve(value.dropCell)||!resolve(value.ammoForm))continue;
                if(!ammo.add(value)){ammo.available=false;break;}
            }
        }
        if(!ammo.available)break;
    }
    if(seen&&seen!=3)ammo.available=false;
}
}
