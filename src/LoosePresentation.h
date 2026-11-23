#pragma once
#include "MagazineAmmo.h"
#include <ROCK/WeaponParts.h>
namespace F4SE {class SerializationInterface;}
namespace diamond::loose_presentation {
    namespace contract=rock::api::weaponparts;
    void connect(const contract::Api*,rock::api::OwnerToken);
    void publish(WeaponMagazineKey,const contract::ItemState&);
    void move(WeaponMagazineKey,WeaponMagazineKey);
    void clear();
    void save(const F4SE::SerializationInterface&);
    bool loadRecord(const F4SE::SerializationInterface&,std::uint32_t,std::uint32_t,std::uint32_t);
}
