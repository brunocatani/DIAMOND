#include "PCH.h"
#include "NativeCasing.h"
#include <Windows.h>
#include <atomic>
#include <array>
#include <cstring>
#include <memory>
#include <utility>
#include <spdlog/spdlog.h>

namespace diamond::native_casing {
namespace {
    using Eject=void(*)(RE::TESObjectREFR*,const void*,std::uint32_t);
    Eject original{};
    using Debris=void*(*)(void*,RE::TESObjectCELL*,float,const char*,RE::TESObjectREFR*,
        const RE::NiPoint3*,const RE::NiMatrix3*,const RE::NiPoint3*,const RE::NiPoint3*,float,bool,bool,bool);
    using Clone=RE::NiAVObject*(*)(RE::NiAVObject*,void*);
    Debris debris{};
    Clone clone{};
    struct LiveEjection {
        RE::TESObjectREFR* actor{};
        const char* model{}; // borrowed from the current ammo form for this synchronous call only
        bool clonePending{},selected{};
    };
    // Only the explicit manual-ejection call owns this scope. Native shots,
    // NPCs, other threads and nested unrelated debris retain their originals.
    thread_local LiveEjection* live{};
    template<class T>class Scope {
    public:
        Scope(T& slot,T value):slot_(slot),previous_(std::exchange(slot,value)){}
        ~Scope(){slot_=previous_;}
        Scope(const Scope&)=delete;Scope& operator=(const Scope&)=delete;
    private:T& slot_;T previous_;
    };
    bool singleCartridge(RE::NiAVObject* root) noexcept {
        if(!root)return false;
        std::array<RE::NiAVObject*,128> nodes{};nodes[0]=root;std::size_t count=1,slots=0;
        RE::NiAVObject* single{};RE::NiAVObject* multiple{};
        for(std::size_t i=0;i<count;++i) {
            auto* node=nodes[i];const auto* name=node->name.c_str();
            if(name&&std::strcmp(name,"AmmoSingle")==0){if(single)return false;single=node;}
            if(name&&std::strcmp(name,"AmmoMultiple")==0){if(multiple)return false;multiple=node;}
            if(auto* parent=node->IsNode())for(const auto& child:parent->children) {
                if(++slots>nodes.size())return false;
                if(child){if(count==nodes.size()||child->parent!=parent)return false;nodes[count++]=child.get();}
            }
        }
        // Require the actual single-round branch and its collision. Never
        // substitute a projectile trail, an ammunition box or a spent case.
        if(!single||!single->collisionObject||single==root||!single->parent)return false;
        if(multiple) {
            if(multiple==root||!multiple->parent||multiple->parent!=single->parent)return false;
            multiple->parent->DetachChild(multiple);
            // TESAmmo::Load3D at 2F2F67-2F2F8F does these same three operations:
            // detach AmmoMultiple, rebuild the shared physics system without
            // its bodies, then move the remaining collision to the root.
            using Prune=bool(*)(RE::NiAVObject**);
            reinterpret_cast<Prune>(REL::Module::get().base()+0x2F3AD0)(&root);
        }
        using Promote=void(*)(RE::NiAVObject*,RE::NiAVObject*);
        reinterpret_cast<Promote>(REL::Module::get().base()+0x1E17050)(root,nullptr);
        return root->collisionObject!=nullptr;
    }
    RE::NiAVObject* cloneDebris(RE::NiAVObject* source,void* process) noexcept {
        if(!live||!std::exchange(live->clonePending,false))return clone(source,process);
        // CreateClone returns an unowned object. The debris constructor takes
        // its reference after this call; dispose only a rejected new clone.
        const auto destroy=[](RE::NiAVObject* value){if(value)value->DeleteThis();};
        std::unique_ptr<RE::NiAVObject,decltype(destroy)> result(source?clone(source,process):nullptr,destroy);
        if(!singleCartridge(result.get()))return nullptr;
        live->selected=true;return result.release();
    }
    void* constructDebris(void* storage,RE::TESObjectCELL* cell,float lifetime,const char* model,
        RE::TESObjectREFR* actor,const RE::NiPoint3* position,const RE::NiMatrix3* rotation,
        const RE::NiPoint3* velocity,const RE::NiPoint3* spin,float scale,bool reserved,bool shell,bool firstPerson) noexcept {
        if(!live||live->actor!=actor)return debris(storage,cell,lifetime,model,actor,position,rotation,velocity,spin,scale,reserved,shell,firstPerson);
        Scope pending(live->clonePending,true);
        return debris(storage,cell,lifetime,live->model,actor,position,rotation,velocity,spin,scale,false,shell,firstPerson);
    }
    // Frame owner publishes a short lease; an engine event can read it on
    // another thread without borrowing frame, actor or equipped-item pointers.
    std::atomic<std::uint64_t> lease{};
    void event(RE::TESObjectREFR* actor,const void* instance,std::uint32_t index) noexcept {
        const auto value=lease.load(std::memory_order_acquire);
        const auto form=static_cast<std::uint32_t>(value),deadline=static_cast<std::uint32_t>(value>>32);
        const auto remaining=static_cast<std::int32_t>(deadline-GetTickCount());
        const auto* weapon=instance?*static_cast<RE::TESForm* const*>(instance):nullptr;
        if(form&&remaining>0&&remaining<=250&&actor==RE::PlayerCharacter::GetSingleton()&&index==0&&weapon&&weapon->formID==form)return;
        original(actor,instance,index);
    }
}
bool install() noexcept {
    if(original)return true;
    // FO4VR EjectShellCasingHandler::executeHandler, verified in the VR
    // disassembly. Patch its one call, not ROCK's hooked eject-function entry.
    const auto base=REL::Module::get().base(),site=base+0xFF41D9;
    const auto* bytes=reinterpret_cast<const std::uint8_t*>(site);
    std::int32_t displacement{};std::memcpy(&displacement,bytes+1,4);
    constexpr std::uint8_t setup[]{0x48,0x8d,0x54,0x24,0x28,0x44,0x8b,0xc3,0x48,0x8b,0xcd};
    if(bytes[0]!=0xe8||site+5+displacement!=base+0x330C80||std::memcmp(bytes-sizeof(setup),setup,sizeof(setup))) {
        spdlog::error("Manual bolt casing hook rejected: native event call does not match FO4VR");return false;
    }
    const auto callMatches=[base](std::uintptr_t call,std::uintptr_t target) {
        const auto* code=reinterpret_cast<const std::uint8_t*>(base+call);std::int32_t relative{};std::memcpy(&relative,code+1,4);
        return code[0]==0xe8&&base+call+5+relative==base+target;
    };
    constexpr std::uint8_t ammoGetter[]{0x48,0x83,0xec,0x28,0x48,0x8b,0x89,0x00,0x03,0x00,0x00};
    constexpr std::uint8_t prune[]{0x48,0x89,0x5c,0x24,0x18,0x48,0x89,0x74,0x24,0x20,0x55,0x57,0x41,0x56};
    constexpr std::uint8_t promote[]{0x40,0x53,0x56,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0x01};
    if(!callMatches(0x331110,0x71D520)||!callMatches(0x71D63B,0x1C13FF0)||
       std::memcmp(reinterpret_cast<const void*>(base+0xE05BA0),ammoGetter,sizeof(ammoGetter))||
       std::memcmp(reinterpret_cast<const void*>(base+0x2F3AD0),prune,sizeof(prune))||
       std::memcmp(reinterpret_cast<const void*>(base+0x1E17050),promote,sizeof(promote))) {
        spdlog::error("Chamber ejection rejected: native cartridge/debris functions differ from FO4VR");return false;
    }
    std::array<std::uint8_t,5> eventBytes{},debrisBytes{},cloneBytes{};
    std::memcpy(eventBytes.data(),bytes,5);std::memcpy(debrisBytes.data(),reinterpret_cast<void*>(base+0x331110),5);
    std::memcpy(cloneBytes.data(),reinterpret_cast<void*>(base+0x71D63B),5);
    debris=reinterpret_cast<Debris>(base+0x71D520);clone=reinterpret_cast<Clone>(base+0x1C13FF0);
    try {
        F4SE::AllocTrampoline(96);
        auto& trampoline=F4SE::GetTrampoline();
        trampoline.write_call<5>(base+0x71D63B,&cloneDebris);
        trampoline.write_call<5>(base+0x331110,&constructDebris);
        original=reinterpret_cast<Eject>(base+0x330C80);
        trampoline.write_call<5>(site,&event);
    }catch(...) {
        REL::safe_write(site,eventBytes.data(),5);REL::safe_write(base+0x331110,debrisBytes.data(),5);
        REL::safe_write(base+0x71D63B,cloneBytes.data(),5);original=nullptr;
        spdlog::error("Chamber ejection hook installation failed; native behavior preserved");return false;
    }
    spdlog::info("Chamber ejection qualified: live AmmoSingle cartridge or native spent casing; ROCK collision grace retained");return true;
}
void manual(std::uint32_t form) noexcept {
    lease.store(form&&original?(std::uint64_t(GetTickCount()+250)<<32)|form:0,std::memory_order_release);
}
bool eject(RE::TESObjectREFR* actor,const void* instance,ChamberEjection kind) noexcept {
    if(!original||!actor||!instance)return false;
    if(kind==ChamberEjection::SpentCase){Scope scope(live,static_cast<LiveEjection*>(nullptr));original(actor,instance,0);return true;}
    if(kind!=ChamberEjection::LiveRound)return false;
    using Ammo=RE::TESAmmo*(*)(RE::TESObjectREFR*,std::uint32_t);
    const auto* ammo=reinterpret_cast<Ammo>(REL::Module::get().base()+0xE05BA0)(actor,0);
    if(!ammo||ammo->formType!=RE::ENUM_FORM_ID::kAMMO||ammo->model.empty())return false;
    LiveEjection context{actor,ammo->model.c_str()};Scope scope(live,&context);
    original(actor,instance,0);
    if(!context.selected)spdlog::warn("Live cartridge ejection failed: ammo={:08X} model={} has no usable single-round scene or ejection point",ammo->formID,context.model);
    return context.selected;
}
}
