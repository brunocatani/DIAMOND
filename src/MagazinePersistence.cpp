#include "PCH.h"
#include "MagazinePersistence.h"
#include "MagazineArchive.h"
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
struct MagazinePersistence::IdentityEvents : RE::BSTEventSink<IdentityEvent> {
    std::mutex mutex;
    std::array<IdentityEvent,4096> events{};
    std::size_t count{};bool overflow{};std::atomic_bool registered{};
    RE::BSEventNotifyControl ProcessEvent(const IdentityEvent& value,RE::BSTEventSource<IdentityEvent>*) noexcept override {
        // Native notifications may run on a transfer/VM thread. Never touch
        // engine objects or the ledger while the event source is dispatching.
        std::scoped_lock lock(mutex);
        if(count==events.size())overflow=true;else events[count++]=value;
        return RE::BSEventNotifyControl::kContinue;
    }
    bool apply(MagazineAmmo& ammo,bool wait) {
        std::unique_lock lock(mutex,std::defer_lock);
        if(wait)lock.lock();else if(!lock.try_lock())return false;
        bool changed=overflow;
        if(overflow)ammo.available=false;
        for(std::size_t i=0;i<count;++i){const auto& e=events[i];
            const auto moved=ammo.changeIdentity({e.weapon,e.oldOwner,e.oldId},{e.weapon,e.newOwner,e.newId});changed=moved||changed;
            if(moved)if(const auto* state=ammo.find(WeaponMagazineKey{e.weapon,e.newOwner,e.newId}))
                spdlog::info("Weapon state transferred: weapon={:08X} from={:08X}/{} to={:08X}/{} magazine={} operating={:.4f} bolt={:.4f} mechanismFlags={:02X}",
                    e.weapon,e.oldOwner,e.oldId,e.newOwner,e.newId,bool(state->flags&Installed),state->mechanism.operating,state->mechanism.bolt,state->mechanism.flags);
        }
        count=0;overflow=false;return changed;
    }
    void clear() {std::scoped_lock lock(mutex);count=0;overflow=false;}
};
MagazinePersistence::MagazinePersistence():identities_(std::make_unique<IdentityEvents>()){}
MagazinePersistence::~MagazinePersistence()=default; // resident; native callbacks end with the game
bool MagazinePersistence::ready() const noexcept {return identities_->registered.load(std::memory_order_acquire)&&ammo_.available;}
bool MagazinePersistence::installIdentityEvents() noexcept {
    if(identities_->registered)return true;
    const auto base=REL::Module::get().base();
    constexpr std::uint8_t packet[]{0x48,0x83,0xec,0x38,0x8b,0x44,0x24,0x60,0x89,0x54,0x24,0x20,0x44,0x89,0x4c,0x24,0x24};
    constexpr std::uint8_t getter[]{0x48,0x83,0xec,0x28,0x8b,0x05,0x8e,0xda,0x60,0x05};
    if(std::memcmp(reinterpret_cast<void*>(base+0x420360),packet,sizeof(packet))||
       std::memcmp(reinterpret_cast<void*>(base+0x42CA50),getter,sizeof(getter))) {
        std::scoped_lock lock(mutex_);ammo_.available=false;return false;
    }
    using Get=RE::BSTEventSource<IdentityEvent>*(*)();
    auto* source=reinterpret_cast<Get>(base+0x42CA50)();
    if(!source){std::scoped_lock lock(mutex_);ammo_.available=false;return false;}
    source->RegisterSink(identities_.get());identities_->registered=true;
    spdlog::info("Native inventory identity notifications qualified and registered");return true;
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
