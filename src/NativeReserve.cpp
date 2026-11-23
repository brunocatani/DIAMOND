#include "PCH.h"
#include "NativeReserve.h"
#include <RPS/Runtime/HookChain.h>
#include <Windows.h>
#include <atomic>
#include <cstring>
#include <spdlog/spdlog.h>
namespace diamond::reserve {
namespace {
struct Instance {RE::TESForm* form;RE::TBO_InstanceData* data;};
using Consume=bool(*)(RE::Actor*,const Instance*);
Consume original{};
using RemovedMessage=void(*)(void*,RE::ExtraDataList*,std::int32_t);
RemovedMessage originalRemovedMessage{};
thread_local const RE::TESBoundObject* quietDebit{};
struct QuietDebit {
    const RE::TESBoundObject* previous{quietDebit};
    explicit QuietDebit(const RE::TESBoundObject* ammo){quietDebit=ammo;}
    ~QuietDebit(){quietDebit=previous;}
};
void removedMessage(void* collector,RE::ExtraDataList* extra,std::int32_t amount) noexcept {
    // AFB1F0 writes the base form at collector+0; AFB320 reads that exact
    // field and only aggregates HUDInventoryChangeMessageEvent records.
    // Keep the inventory mutation, native events and collection cleanup intact.
    if(quietDebit&&collector&&*static_cast<RE::TESBoundObject**>(collector)==quietDebit)return;
    originalRemovedMessage(collector,extra,amount);
}
// Frame owner publishes after the installed ledger is prepaid; clear runs on
// unbind/reset. Native consumption compares borrowed call-local identity only.
std::atomic<std::uint32_t> weaponForm{};
std::atomic<std::uintptr_t> instanceData{};
std::atomic_bool active{};
std::atomic<std::uint64_t> prepaidShots{};
bool consumeInventory(RE::Actor* actor,const Instance* item) noexcept {
    if(active.load(std::memory_order_acquire)&&actor==RE::PlayerCharacter::GetSingleton()&&item&&item->form&&
        item->form->formID==weaponForm.load(std::memory_order_relaxed)&&
        reinterpret_cast<std::uintptr_t>(item->data)==instanceData.load(std::memory_order_relaxed)) {
        const auto shots=prepaidShots.fetch_add(1,std::memory_order_relaxed)+1;
        if(shots<=3||(shots%64)==0)try{spdlog::info("Prepaid magazine shot: native reserve debit suppressed weapon={:08X} count={}",item->form->formID,shots);}catch(...){}
        return false;
    }
    return original(actor,item);
}
RE::TESAmmo* form(std::uint32_t id) noexcept {return id?RE::TESForm::GetFormByID<RE::TESAmmo>(id):nullptr;}
}
void clear() noexcept {active.store(false,std::memory_order_release);}
void renew(std::uint32_t weapon) noexcept {
    auto* player=RE::PlayerCharacter::GetSingleton();auto* process=player?player->currentProcess:nullptr;
    auto* data=process?process->middleHigh:nullptr;
    if(!original||!data||data->equippedItems.empty()||!data->equippedItems[0].item.object||data->equippedItems[0].item.object->formID!=weapon){clear();return;}
    clear();weaponForm.store(weapon,std::memory_order_relaxed);
    instanceData.store(reinterpret_cast<std::uintptr_t>(data->equippedItems[0].item.instanceData.get()),std::memory_order_relaxed);
    active.store(true,std::memory_order_release);
}
std::uint32_t currentAmmo() noexcept {
    if(!original)return 0;auto* player=RE::PlayerCharacter::GetSingleton();if(!player)return 0;
    auto* ammo=reinterpret_cast<RE::TESAmmo*(*)(RE::TESObjectREFR*,std::uint32_t)>(REL::Module::get().base()+0xE05BA0)(player,0);
    return ammo&&ammo->formType==RE::ENUM_FORM_ID::kAMMO?ammo->formID:0;
}
std::uint32_t count(std::uint32_t id) noexcept {
    auto* player=RE::PlayerCharacter::GetSingleton();auto* ammo=form(id);if(!original||!player||!ammo)return 0;
    return reinterpret_cast<std::uint32_t(*)(RE::TESObjectREFR*,RE::TESBoundObject*)>(REL::Module::get().base()+0x3E3750)(player,ammo);
}
bool take(std::uint32_t id,std::uint32_t amount) noexcept {
    if(!amount)return true;auto* player=RE::PlayerCharacter::GetSingleton();auto* ammo=form(id);
    const auto before=count(id);if(!player||!ammo||amount>before||amount>65535)return false;
    RE::TESObjectREFR::RemoveItemData remove(ammo,static_cast<std::int32_t>(amount));
    {QuietDebit quiet(ammo);player->RemoveItem(remove);}
    const auto after=count(id);const bool ok=before-after==amount&&after<=before;
    if(!ok)spdlog::error("Magazine reserve debit mismatch ammo={:08X} requested={} before={} after={}",id,amount,before,after);
    return ok;
}
bool give(std::uint32_t id,std::uint32_t amount) noexcept {
    if(!amount)return true;auto* player=RE::PlayerCharacter::GetSingleton();auto* ammo=form(id);
    const auto before=count(id);if(!original||!player||!ammo||amount>65535||before>0x7fffffff-amount)return false;
    player->AddObjectToContainer(ammo,{},static_cast<std::int32_t>(amount),nullptr,RE::ITEM_REMOVE_REASON::kNone);
    const auto after=count(id);const bool ok=after-before==amount&&after>=before;
    if(!ok)spdlog::error("Magazine reserve credit mismatch ammo={:08X} requested={} before={} after={}",id,amount,before,after);
    return ok;
}
bool install() {
    if(original)return true;
    const auto base=REL::Module::get().base(),site=base+0xE4EA2F;
    // E4E930 independently uses the result at EA9F and EBDD; E4EF20 returns
    // this predicate in AL. Only its inventory debit is omitted for prepaid
    // magazine rounds; capacity-driven loaded-count decrement remains native.
    constexpr std::uint8_t signature[]{0x48,0x8b,0xd3,0x48,0x8b,0xcf,0xe8,0xec,0x04,0,0};
    constexpr std::uint8_t counter[]{0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xda};
    constexpr std::uint8_t getter[]{0x48,0x83,0xec,0x28,0x48,0x8b,0x89,0,3,0,0};
    if(std::memcmp(reinterpret_cast<void*>(site-6),signature,sizeof(signature))||
        std::memcmp(reinterpret_cast<void*>(base+0x3E3750),counter,sizeof(counter))||
        std::memcmp(reinterpret_cast<void*>(base+0xE05BA0),getter,sizeof(getter)))return false;
    // Native RemoveItem's HUD aggregation call, not the global message queue.
    // PAPER hooks the same call for its live rounds; chain through it.
    const auto messageSite=base+0x3E1D74;
    constexpr std::uint8_t messageSetup[]{0x44,0x8b,0x44,0x24,0x64,0x49,0x8b,0x14,0x24,0x48,0x8d,0x4d,0xf0};
    const auto messageTarget=RPS::Runtime::HookChain::resolveCall(messageSite,base+0xAFB320);
    if(!messageTarget||std::memcmp(reinterpret_cast<void*>(messageSite-13),messageSetup,sizeof(messageSetup))){spdlog::error("Magazine debit notification hook qualification failed");return false;}
    std::array<std::uint8_t,5> messageBytes{};std::memcpy(messageBytes.data(),reinterpret_cast<void*>(messageSite),5);
    original=reinterpret_cast<Consume>(base+0xE4EF20);
    auto& trampoline=F4SE::GetTrampoline();if(trampoline.free_size()<28){original=nullptr;return false;}
    try {trampoline.write_call<5>(site,&consumeInventory);originalRemovedMessage=reinterpret_cast<RemovedMessage>(trampoline.write_call<5>(messageSite,&removedMessage));}
    catch(...) {REL::safe_write(site,signature+6,5);REL::safe_write(messageSite,messageBytes.data(),5);original=nullptr;originalRemovedMessage=nullptr;spdlog::error("Magazine reserve hook installation failed");return false;}
    spdlog::info("Magazine debit notification call {} {}",RPS::Runtime::HookChain::originName(messageTarget.origin),messageTarget.owner);
    spdlog::info("Magazine debit notifications suppressed for scoped inventory withdrawals; stash notifications retained");
    spdlog::info("Magazine reserve accounting installed: native loaded-count retained, prepaid inventory consumption excluded");return true;
}
}
