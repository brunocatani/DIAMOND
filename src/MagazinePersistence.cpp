#include "PCH.h"
#include "MagazinePersistence.h"
#include "MagazineArchive.h"
#include "LoosePresentation.h"
#include <RE/Bethesda/Events.h>
#include <RE/Bethesda/TESDataHandler.h>
#include <RE/Bethesda/TESFile.h>
#include <RE/Bethesda/TESForms.h>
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
namespace saved_forms=RPS::Runtime::SavedForms;
using SavedFormDirectory=saved_forms::EngineFormDirectory<RE::TESDataHandler,RE::TESForm>;
// Entries dropped on a load are named one by one up to this many.
constexpr unsigned kDroppedLogLines=8;
}
struct MagazinePersistence::IdentityEvents : RE::BSTEventSink<IdentityEvent>, RE::BSTEventSink<RE::TESContainerChangedEvent> {
    using AddInventory=void(*)(RE::TESObjectREFR*,RE::TESBoundObject*,RE::BSTSmartPointer<RE::ExtraDataList>*,std::uint32_t,RE::TESObjectREFR*,const void*,RE::TESObjectREFR*);
    static inline AddInventory addInventory{};
    static inline IdentityEvents* pickupSink{}; // resident; published before installing the call
    static void pickup(RE::TESObjectREFR* container,RE::TESBoundObject* object,
        RE::BSTSmartPointer<RE::ExtraDataList>* extra,std::uint32_t amount,
        RE::TESObjectREFR* oldContainer,const void* filter,RE::TESObjectREFR* reference) noexcept {
        // 3E18EB passes the exact world reference as argument 7. 3E3DD0
        // consumes its smart-pointer argument; retain our own scoped reference.
        // Ordinary pickup can omit BOTH IDs from ContainerChanged (18:58 run).
        const bool weapon=container&&object&&object->IsWeapon()&&reference&&amount==1&&extra&&*extra;
        RE::BSTSmartPointer<RE::ExtraDataList> retained=weapon?*extra:RE::BSTSmartPointer<RE::ExtraDataList>{};
        const auto source=weapon?reference->GetFormID():0;
        addInventory(container,object,extra,amount,oldContainer,filter,reference);
        if(!retained||!container->inventoryList)return;
        // Observe actual insertion, not activation intent. Never match another
        // same-base weapon or retain an engine pointer in the event queue.
        unsigned matches{};
        {const RE::BSAutoReadLock lock{container->inventoryList->rwLock};
            if(container->inventoryList->data.size()>65535)return;
            for(const auto& item:container->inventoryList->data)if(item.object==object) {
                unsigned visited{};
                for(auto* stack=item.stackData.get();stack&&visited++<65535;stack=stack->nextStack.get())
                    if(stack->extra.get()==retained.get()&&stack->count==1)++matches;
            }
        }
        if(matches!=1)return;
        const auto base=REL::Module::get().base();
        using Read=void(*)(RE::ExtraDataList*,std::uint16_t*,std::uint32_t*);
        const auto read=reinterpret_cast<Read>(base+0x98830);
        std::uint16_t unique{};std::uint32_t owner{};read(retained.get(),&unique,&owner);
        if(!unique) {
            // Same native allocator used by equippedMagazineKey, now while
            // the exact source reference is still available.
            unique=reinterpret_cast<std::uint16_t(*)(RE::TESObjectREFR*)>(base+0x3E3A10)(container);
            if(!unique)return;
            reinterpret_cast<void(*)(RE::ExtraDataList*,std::uint16_t,std::uint32_t)>(base+0x98880)(retained.get(),unique,container->GetFormID());
            container->AddChange(0x20);read(retained.get(),&unique,&owner);
        }
        if(unique&&owner==container->GetFormID())
            pickupSink->ProcessEvent(IdentityEvent{source,owner,object->GetFormID(),0,unique},static_cast<RE::BSTEventSource<IdentityEvent>*>(nullptr));
    }
    std::mutex mutex;
    std::array<IdentityEvent,4096> events{};
    std::size_t count{};bool overflow{};std::atomic_bool registered{};
    // Diagnostic-only samples never consume authority-event capacity or disable
    // ammunition when full. Incomplete native identity fields are recorded without changing admission.
    std::array<RE::TESContainerChangedEvent,64> pickupSamples{};
    std::size_t pickupSampleCount{};
    RE::BSEventNotifyControl ProcessEvent(const IdentityEvent& value,RE::BSTEventSource<IdentityEvent>*) noexcept override {
        loose_presentation::move({value.weapon,value.oldOwner,value.oldId},{value.weapon,value.newOwner,value.newId});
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
    // FO4VR 1.2.72, 3E15E0 pickup: source reference in stack argument 7;
    // this call adds the item, while 3E1933 separately adds its native ammo.
    constexpr std::uint8_t pickupCall[]{0xE8,0xE0,0x24,0,0};
    constexpr std::uint8_t readId[]{0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xfa};
    constexpr std::uint8_t writeId[]{0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x56,0x41,0x56,0x41,0x57};
    constexpr std::uint8_t allocateId[]{0x4c,0x8b,0xdc,0x53,0x56,0x57,0x48,0x83,0xec,0x60,0x33,0xf6};
    if(std::memcmp(reinterpret_cast<void*>(base+0x3E18EB),pickupCall,sizeof(pickupCall))||
        std::memcmp(reinterpret_cast<void*>(base+0x98830),readId,sizeof(readId))||
        std::memcmp(reinterpret_cast<void*>(base+0x98880),writeId,sizeof(writeId))||
        std::memcmp(reinterpret_cast<void*>(base+0x3E3A10),allocateId,sizeof(allocateId)))return false;
    auto& trampoline=F4SE::GetTrampoline();if(trampoline.free_size()<14)return false;
    IdentityEvents::addInventory=reinterpret_cast<IdentityEvents::AddInventory>(base+0x3E3DD0);
    IdentityEvents::pickupSink=identities_.get();
    try {trampoline.write_call<5>(base+0x3E18EB,&IdentityEvents::pickup);}
    catch(...) {REL::safe_write(base+0x3E18EB,pickupCall,sizeof(pickupCall));return false;}
    source->RegisterSink(static_cast<RE::BSTEventSink<IdentityEvent>*>(identities_.get()));
    containerSource->RegisterSink(static_cast<RE::BSTEventSink<RE::TESContainerChangedEvent>*>(identities_.get()));
    identities_->registered=true;
    spdlog::info("Native inventory identity and exact-reference pickup notifications qualified and registered; committed pickup bridge installed");return true;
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
        auto* handler=RE::TESDataHandler::GetSingleton();
        if(!handler){spdlog::error("Magazine ammunition save failed: no data handler");return;}
        const SavedFormDirectory directory{*handler};
        const auto saveForm=[&](std::uint32_t form){
            auto saved=saved_forms::save(form,directory);
            if(!saved)spdlog::warn("Magazine ammunition: form {:08X} names no loaded plugin; its entry is not saved",form);
            return saved;
        };
        const bool ok=magazine_archive::save(*copy,[&](auto type,auto version,const void* data,std::uint32_t bytes){return api->WriteRecord(type,version,data,bytes);},saveForm);
        loose_presentation::save(*api);
        if(!ok)spdlog::error("Magazine ammunition serialization write failed");
        else spdlog::info("Saved magazine ammunition: loose={} weapons={}",world.size(),weapons.size());
    }catch(...){try{spdlog::error("Magazine ammunition save failed");}catch(...) {}}
}
void MagazinePersistence::load(const F4SE::SerializationInterface* api) noexcept {
    try {
        if(!api||!instance)return;
        auto loaded=std::make_unique<MagazineAmmo>();
        loose_presentation::clear();
        auto* handler=RE::TESDataHandler::GetSingleton();
        if(!handler){spdlog::error("Magazine ammunition load failed: no data handler");return;}
        const SavedFormDirectory directory{*handler};
        unsigned dropped{};
        const auto resolveSaved=[&](const saved_forms::SavedForm& form,std::uint32_t& formId){
            const auto resolved=saved_forms::resolve(form,directory);
            if(resolved||resolved.status==saved_forms::Status::None){formId=resolved.formID;return true;}
            if(dropped++<kDroppedLogLines)spdlog::info("Magazine ammunition entry dropped: {} {:06X} {}",form.file,form.id,saved_forms::statusName(resolved.status));
            return false;
        };
        magazine_archive::load(*loaded,[&](auto& type,auto& revision,auto& length){
            for(unsigned n=0;n<MagazineAmmo::kWeaponLimit+64;++n) {
                if(!api->GetNextRecordInfo(type,revision,length))return false;
                if(!loose_presentation::loadRecord(*api,type,revision,length))return true;
            }
            return false;
        },
            [&](void* data,std::size_t bytes){return api->ReadRecordData(data,static_cast<std::uint32_t>(bytes));},
            [&](std::uint32_t& form){return resolve(*api,form);},resolveSaved);
        if(!loaded->available)spdlog::error("Magazine ammunition save data invalid; physical reload/supply disabled to avoid refilling unknown magazines");
        else spdlog::info("Loaded magazine ammunition: loose={} weapons={} dropped={}",loaded->world().size(),loaded->weapons().size(),dropped);
        {std::scoped_lock lock(instance->mutex_);instance->identities_->clear();instance->ammo_=*loaded;++instance->epoch_;}
    }catch(...){if(instance){std::scoped_lock lock(instance->mutex_);instance->ammo_.available=false;++instance->epoch_;}try{spdlog::error("Magazine ammunition load failed");}catch(...) {}}
}
void MagazinePersistence::revert(const F4SE::SerializationInterface*) noexcept {
    loose_presentation::clear();
    if(!instance)return;std::scoped_lock lock(instance->mutex_);instance->identities_->clear();instance->ammo_.clear();++instance->epoch_;
}
}
