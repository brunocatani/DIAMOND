#include "PCH.h"
#include "LoosePresentation.h"
#include "LoosePresentationArchive.h"
#include <mutex>
#include <spdlog/spdlog.h>
namespace diamond::loose_presentation {
namespace {
    constexpr std::uint32_t recordType=0x4c575053;
    std::array<Record,MagazineAmmo::kWeaponLimit> records;
    std::mutex mutex;
    const contract::Api* api{};rock::api::OwnerToken owner{};
    contract::ItemKey key(WeaponMagazineKey k){return {k.weapon,k.owner,k.unique};}
    void send(const Record& r) {
        if(!api||!owner)return;const auto k=key(r.key);
        const auto status=api->setItemState(owner,&k,&r.state);
        if(status!=rock::api::Status::Ok)spdlog::warn("Loose weapon state publication failed weapon={:08X} owner={:08X} unique={} status={}",k.weapon,k.owner,k.unique,static_cast<unsigned>(status));
    }
}
void connect(const contract::Api* value,rock::api::OwnerToken token) {
    std::scoped_lock lock(mutex);api=value;owner=token;
    if(api)for(const auto& r:records)if(r.key.valid())send(r);
}
void publish(WeaponMagazineKey k,const contract::ItemState& state) {
    if(!k.valid()||!state.count||state.count>contract::kMaxItemParts)return;
    std::scoped_lock lock(mutex);
    auto at=std::find_if(records.begin(),records.end(),[&](const auto& r){return r.key==k;});
    if(at==records.end())at=std::find_if(records.begin(),records.end(),[](const auto& r){return !r.key.valid();});
    if(at==records.end())return;
    if(at->key==k&&!std::memcmp(&at->state,&state,sizeof(state)))return;
    at->key=k;at->state=state;send(*at);
}
void move(WeaponMagazineKey before,WeaponMagazineKey after) {
    std::scoped_lock lock(mutex);
    auto at=std::find_if(records.begin(),records.end(),[&](const auto& r){return r.key==before;});
    if(at==records.end()||before==after)return;
    if(after.valid()&&std::any_of(records.begin(),records.end(),[&](const auto& r){return r.key==after;}))return;
    if(api&&owner){const auto a=key(before),b=key(after);(void)api->moveItemState(owner,&a,&b);}
    at->key=after.valid()?after:WeaponMagazineKey{};
}
void clear() {
    std::scoped_lock lock(mutex);if(api&&owner)(void)api->clearItemStates(owner);
    for(auto& r:records)r.key={};
}
void save(const F4SE::SerializationInterface& serializer) {
    std::scoped_lock lock(mutex);
    for(const auto& r:records)if(r.key.valid()) {
        const auto bytes=recordBytes(r);
        if(!serializer.WriteRecord(recordType,1,&r,static_cast<std::uint32_t>(bytes)))spdlog::error("Loose weapon presentation save failed");
    }
}
bool loadRecord(const F4SE::SerializationInterface& serializer,std::uint32_t type,std::uint32_t version,std::uint32_t bytes) {
    if(type!=recordType)return false;
    Record r;
    constexpr auto prefix=sizeof(r.key)+offsetof(contract::ItemState,parts);
    if(version!=1||bytes<prefix||bytes>sizeof(r)||(bytes-prefix)%sizeof(contract::ItemPart)||serializer.ReadRecordData(&r,bytes)!=bytes||
       !validRecord(r,bytes)) {
        spdlog::error("Loose weapon presentation record is invalid; ammunition records remain independent");return true;
    }
    const auto weapon=serializer.ResolveFormID(r.key.weapon),itemOwner=serializer.ResolveFormID(r.key.owner);
    if(!weapon||!itemOwner)return true;r.key.weapon=*weapon;r.key.owner=*itemOwner;
    publish(r.key,r.state);return true;
}
}
