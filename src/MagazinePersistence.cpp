#include "PCH.h"
#include "MagazinePersistence.h"
#include "MagazineArchive.h"
#include <RE/Bethesda/Events.h>
#include <spdlog/spdlog.h>
#include <Windows.h>
#include <cstring>
#include <atomic>

namespace diamond {
namespace {
MagazinePersistence* instance{}; // resident plugin; installed before callbacks
constexpr std::uint32_t id=0x4449414d;
// 420360 constructs this packet; 3E417A supplies the old ID read by 98830,
// and the new ID/owner just written by 98880. Only values cross threads.
struct IdentityEvent {std::uint32_t oldOwner{},newOwner{},weapon{};std::uint16_t oldId{},newId{};};
static_assert(sizeof(IdentityEvent)==16&&offsetof(IdentityEvent,oldId)==12);
bool resolve(const F4SE::SerializationInterface& api,std::uint32_t& form) {
    if(!form)return true;const auto mapped=api.ResolveFormID(form);if(!mapped||!*mapped)return false;form=*mapped;return true;
}
}
struct MagazinePersistence::IdentityEvents : RE::BSTEventSink<IdentityEvent>, RE::BSTEventSink<RE::TESContainerChangedEvent> {
    std::mutex mutex;
    std::array<IdentityEvent,4096> events{};
    std::size_t count{};bool overflow{};std::atomic_bool registered{};
    // Diagnostic-only samples never consume authority-event capacity or disable
    // ammunition when full. Incomplete native identity fields are recorded without changing admission.
    std::array<RE::TESContainerChangedEvent,64> pickupSamples{};
    std::size_t pickupSampleCount{};
    RE::BSEventNotifyControl ProcessEvent(const IdentityEvent& value,RE::BSTEventSource<IdentityEvent>*) noexcept override {
        // Native notifications may run on a transfer/VM thread. Never touch
        // engine objects or the ledger while the event source is dispatching.
        std::scoped_lock lock(mutex);
        if(count==events.size())overflow=true;else events[count++]=value;
        return RE::BSEventNotifyControl::kContinue;
    }
    RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent& value,RE::BSTEventSource<RE::TESContainerChangedEvent>*) noexcept override {
        if(value.newContainerFormID&&value.itemCount==1) {
            std::scoped_lock lock(mutex);
            if(pickupSampleCount<pickupSamples.size())pickupSamples[pickupSampleCount++]=value;
        }
        if(value.referenceFormID&&value.newContainerFormID&&value.uniqueID&&value.itemCount==1) {
            // Same ordered queue as identity changes; duplicates are harmless
            // because only the still-existing exact world key can be moved.
            const IdentityEvent pickup{value.referenceFormID,value.newContainerFormID,value.baseObjectFormID,0,value.uniqueID};
            return ProcessEvent(pickup,static_cast<RE::BSTEventSource<IdentityEvent>*>(nullptr));
        }
        return RE::BSEventNotifyControl::kContinue;
    }
    bool apply(MagazineAmmo& ammo,bool wait) {
        std::unique_lock lock(mutex,std::defer_lock);
        if(wait)lock.lock();else if(!lock.try_lock())return false;
        bool changed=overflow;
        if(overflow){spdlog::error("Magazine identity event queue overflow: queued={} capacity={}",count,events.size());ammo.available=false;}
        for(std::size_t i=0;i<count;++i){const auto& e=events[i];
            const WeaponMagazineKey before{e.weapon,e.oldOwner,e.oldId},after{e.weapon,e.newOwner,e.newId};
            const auto* previous=ammo.find(before);const auto* destination=ammo.find(after);
            const bool conflict=ammo.available&&before!=after&&previous&&after.valid()&&destination;
            const bool tracked=std::any_of(ammo.weapons().begin(),ammo.weapons().end(),[&](const auto& item){return item.key.weapon==e.weapon;});
            if(tracked)spdlog::info("Weapon identity notification: weapon={:08X} from={:08X}/{} to={:08X}/{} sourcePresent={} destinationPresent={}",
                e.weapon,e.oldOwner,e.oldId,e.newOwner,e.newId,previous!=nullptr,destination!=nullptr);
            if(conflict)spdlog::error("Weapon ammunition identity conflict: weapon={:08X} from={:08X}/{} to={:08X}/{} sourceLoaded={} destinationLoaded={}; both records retained",
                e.weapon,e.oldOwner,e.oldId,e.newOwner,e.newId,previous->loaded(),destination->loaded());
            const auto moved=!e.oldId&&e.newId?ammo.recoverPickup(e.weapon,e.oldOwner,e.newOwner,e.newId,1):
                ammo.changeIdentity(before,after);changed=moved||changed;
            if(moved&&ammo.available)if(const auto* state=ammo.find(after))
                spdlog::info("Weapon state transferred: weapon={:08X} from={:08X}/{} to={:08X}/{} magazine={} operating={:.4f} bolt={:.4f} mechanismFlags={:02X}",
                    e.weapon,e.oldOwner,e.oldId,e.newOwner,e.newId,bool(state->flags&Installed),state->mechanism.operating,state->mechanism.bolt,state->mechanism.flags);
        }
        for(std::size_t i=0;i<pickupSampleCount;++i){const auto& e=pickupSamples[i];
            const bool tracked=std::any_of(ammo.weapons().begin(),ammo.weapons().end(),[&](const auto& item){return item.key.weapon==e.baseObjectFormID;});
            if(tracked)spdlog::info("Weapon pickup notification: weapon={:08X} reference={:08X} fromContainer={:08X} toContainer={:08X} unique={} count={} exactMapping={}",
                e.baseObjectFormID,e.referenceFormID,e.oldContainerFormID,e.newContainerFormID,e.uniqueID,e.itemCount,bool(e.referenceFormID&&e.uniqueID));
        }
        pickupSampleCount=0;
        count=0;overflow=false;return changed;
    }
    void clear() {std::scoped_lock lock(mutex);count=0;pickupSampleCount=0;overflow=false;}
};
MagazinePersistence::MagazinePersistence():identities_(std::make_unique<IdentityEvents>()){}
MagazinePersistence::~MagazinePersistence()=default; // resident; native callbacks end with the game
bool MagazinePersistence::ready() const noexcept {return identities_->registered.load(std::memory_order_acquire)&&ammo_.available;}
bool MagazinePersistence::installIdentityEvents() noexcept {
    if(identities_->registered)return true;
    const auto base=REL::Module::get().base();
    constexpr std::uint8_t packet[]{0x48,0x83,0xec,0x38,0x8b,0x44,0x24,0x60,0x89,0x54,0x24,0x20,0x44,0x89,0x4c,0x24,0x24};
    constexpr std::uint8_t getter[]{0x48,0x83,0xec,0x28,0x8b,0x05,0x8e,0xda,0x60,0x05};
    // 41D940 copies old/new containers, base, count, world reference and
    // unique ID into the 24-byte ContainerChanged packet, then dispatches it.
    constexpr std::uint8_t containerPacket[]{0x48,0x83,0xec,0x48,0x8b,0x44,0x24,0x70,0x89,0x4c,0x24,0x20,0x89,0x54,0x24,0x24};
    constexpr std::uint8_t containerGetter[]{0x48,0x83,0xec,0x28,0x8b,0x05,0x4e,0xe5,0x60,0x05};
    if(std::memcmp(reinterpret_cast<void*>(base+0x420360),packet,sizeof(packet))||
       std::memcmp(reinterpret_cast<void*>(base+0x42CA50),getter,sizeof(getter))||
       std::memcmp(reinterpret_cast<void*>(base+0x41d940),containerPacket,sizeof(containerPacket))||
       std::memcmp(reinterpret_cast<void*>(base+0x42abb0),containerGetter,sizeof(containerGetter))) {
        std::scoped_lock lock(mutex_);ammo_.available=false;return false;
    }
    using Get=RE::BSTEventSource<IdentityEvent>*(*)();
    auto* source=reinterpret_cast<Get>(base+0x42CA50)();
    if(!source){std::scoped_lock lock(mutex_);ammo_.available=false;return false;}
    using ContainerGet=RE::BSTEventSource<RE::TESContainerChangedEvent>*(*)();
    auto* containerSource=reinterpret_cast<ContainerGet>(base+0x42abb0)();
    if(!containerSource)return false;
    source->RegisterSink(static_cast<RE::BSTEventSink<IdentityEvent>*>(identities_.get()));
    containerSource->RegisterSink(static_cast<RE::BSTEventSink<RE::TESContainerChangedEvent>*>(identities_.get()));
    identities_->registered=true;
    spdlog::info("Native inventory identity and exact-reference pickup notifications qualified and registered");return true;
}
bool MagazinePersistence::applyIdentityEvents() noexcept {
    const bool changed=identities_->apply(ammo_,false);
    if(changed&&!ammo_.available)spdlog::error("Magazine identity changes conflicted or overflowed; ammunition authority disabled");
    return changed;
}
bool MagazinePersistence::install() noexcept {
    const auto* api=F4SE::GetSerializationInterface();if(!api||instance)return false;
    instance=this;api->SetUniqueID(id);api->SetSaveCallback(&save);api->SetLoadCallback(&load);api->SetRevertCallback(&revert);
    spdlog::info("Magazine ammunition save/load callbacks installed");return true;
}
void MagazinePersistence::save(const F4SE::SerializationInterface* api) noexcept {
    try {
        if(!api||!instance)return;
        auto copy=std::make_unique<MagazineAmmo>();
        {std::scoped_lock lock(instance->mutex_);instance->identities_->apply(instance->ammo_,true);*copy=instance->ammo_;}
        const auto world=copy->world();const auto weapons=copy->weapons();
        const bool ok=magazine_archive::save(*copy,[&](auto type,auto version,const void* data,std::uint32_t bytes){return api->WriteRecord(type,version,data,bytes);});
        if(!ok)spdlog::error("Magazine ammunition serialization write failed");
        else spdlog::info("Saved magazine ammunition: loose={} weapons={}",world.size(),weapons.size());
    }catch(...){try{spdlog::error("Magazine ammunition save failed");}catch(...) {}}
}
void MagazinePersistence::load(const F4SE::SerializationInterface* api) noexcept {
    try {
        if(!api||!instance)return;
        auto loaded=std::make_unique<MagazineAmmo>();
        magazine_archive::load(*loaded,[&](auto& type,auto& revision,auto& length){return api->GetNextRecordInfo(type,revision,length);},
            [&](void* data,std::size_t bytes){return api->ReadRecordData(data,static_cast<std::uint32_t>(bytes));},
            [&](std::uint32_t& form){return resolve(*api,form);});
        if(!loaded->available)spdlog::error("Magazine ammunition save data invalid; physical reload/supply disabled to avoid refilling unknown magazines");
        else spdlog::info("Loaded magazine ammunition: loose={} weapons={}",loaded->world().size(),loaded->weapons().size());
        {std::scoped_lock lock(instance->mutex_);instance->identities_->clear();instance->ammo_=*loaded;++instance->epoch_;}
    }catch(...){if(instance){std::scoped_lock lock(instance->mutex_);instance->ammo_.available=false;++instance->epoch_;}try{spdlog::error("Magazine ammunition load failed");}catch(...) {}}
}
void MagazinePersistence::revert(const F4SE::SerializationInterface*) noexcept {
    if(!instance)return;std::scoped_lock lock(instance->mutex_);instance->identities_->clear();instance->ammo_.clear();++instance->epoch_;
}
}
