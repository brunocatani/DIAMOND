#include "PCH.h"
#include "LoosePresentation.h"
#include "LoosePresentationArchive.h"
#include <RE/Bethesda/TESDataHandler.h>
#include <RE/Bethesda/TESFile.h>
#include <RE/Bethesda/TESForms.h>
#include <mutex>
#include <spdlog/spdlog.h>
namespace diamond::loose_presentation {
namespace {
    using SavedFormDirectory=saved_forms::EngineFormDirectory<RE::TESDataHandler,RE::TESForm>;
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
    auto* handler=RE::TESDataHandler::GetSingleton();
    if(!handler){spdlog::error("Loose weapon presentation save failed: no data handler");return;}
    const SavedFormDirectory directory{*handler};
    const auto write=[&](const void* data,std::uint32_t bytes){return serializer.WriteRecordData(data,bytes);};
    const auto saveForm=[&](std::uint32_t form){
        auto saved=saved_forms::save(form,directory);
        if(!saved)spdlog::warn("Loose weapon presentation: form {:08X} names no loaded plugin; its record is not saved",form);
        return saved;
    };
    for(const auto& r:records)if(r.key.valid()) {
        if(!serializer.OpenRecord(recordType,kRecordVersion)||!writeRecord(r,write,saveForm))spdlog::error("Loose weapon presentation save failed");
    }
}
bool loadRecord(const F4SE::SerializationInterface& serializer,std::uint32_t type,std::uint32_t version,std::uint32_t bytes) {
    if(type!=recordType)return false;
    Record r;
    auto* handler=RE::TESDataHandler::GetSingleton();
    if(!handler){spdlog::error("Loose weapon presentation record not read: no data handler");return true;}
    const SavedFormDirectory directory{*handler};
    const auto read=[&](void* data,std::uint32_t length){return serializer.ReadRecordData(data,length)==length;};
    const auto resolve=[&](const saved_forms::SavedForm& form,std::uint32_t& id){
        const auto resolved=saved_forms::resolve(form,directory);
        if(!resolved&&resolved.status!=saved_forms::Status::None) {
            spdlog::info("Loose weapon presentation dropped: {} {:06X} {}",form.file,form.id,saved_forms::statusName(resolved.status));
            return false;
        }
        id=resolved.formID;return true;
    };
    bool unresolved{};
    if(!readRecord(version,bytes,r,read,resolve,unresolved)) {
        spdlog::error("Loose weapon presentation record is invalid; ammunition records remain independent");return true;
    }
    if(unresolved)return true;
    if(version!=kRecordVersion) {
        const auto weapon=serializer.ResolveFormID(r.key.weapon),itemOwner=serializer.ResolveFormID(r.key.owner);
        if(!weapon||!itemOwner)return true;r.key.weapon=*weapon;r.key.owner=*itemOwner;
    }
    publish(r.key,r.state);return true;
}
}
