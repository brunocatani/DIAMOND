#pragma once
#include "MagazineAmmo.h"
#include <type_traits>

namespace diamond::magazine_archive {
inline constexpr std::uint32_t worldType=0x4d414753,weaponType=0x574d4147,version=1;
static_assert(sizeof(MagazineRounds)==20&&sizeof(WeaponMagazineKey)==12&&sizeof(InstalledMagazine)==92);
static_assert(std::is_trivially_copyable_v<InstalledMagazine>);
template<class Write> bool save(const MagazineAmmo& ammo,Write&& write) {
    if(!ammo.available){(void)write(worldType,0u,nullptr,0u);return false;}
    const auto world=ammo.world();const auto weapons=ammo.weapons();
    return write(worldType,version,world.data(),static_cast<std::uint32_t>(world.size_bytes()))&&
        write(weaponType,version,weapons.data(),static_cast<std::uint32_t>(weapons.size_bytes()));
}
template<class Next,class Read,class Resolve> void load(MagazineAmmo& ammo,Next&& next,Read&& read,Resolve&& resolve) {
    ammo.clear();std::uint32_t type{},revision{},length{};unsigned seen{};
    for(unsigned n=0;n<64&&next(type,revision,length);++n) {
        if(type!=worldType&&type!=weaponType)continue;
        const auto bit=type==worldType?1u:2u;
        const auto stride=type==worldType?sizeof(MagazineRounds):sizeof(InstalledMagazine);
        const auto limit=type==worldType?MagazineAmmo::kWorldLimit:MagazineAmmo::kWeaponLimit;
        if((seen&bit)||revision!=version||length%stride||length/stride>limit){ammo.available=false;break;}seen|=bit;
        for(std::uint32_t i=0;i<length/stride;++i) {
            if(type==worldType) {
                MagazineRounds value;
                if(read(&value,sizeof(value))!=sizeof(value)||!value.valid()){ammo.available=false;break;}
                if(!resolve(value.reference)||!resolve(value.fullForm)||!resolve(value.emptyForm))continue;
                if(!ammo.add(value)){ammo.available=false;break;}
            }else {
                InstalledMagazine value;
                if(read(&value,sizeof(value))!=sizeof(value)||!value.valid()){ammo.available=false;break;}
                if(!resolve(value.key.weapon)||!resolve(value.key.owner)||!resolve(value.fullForm)||!resolve(value.emptyForm)||!resolve(value.dropCell))continue;
                if(!ammo.add(value)){ammo.available=false;break;}
            }
        }
        if(!ammo.available)break;
    }
    if(seen&&seen!=3)ammo.available=false;
}
}
