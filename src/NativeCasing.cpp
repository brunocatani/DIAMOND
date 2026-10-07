#include "PCH.h"
#include "NativeCasing.h"
#include "LiveRoundMotion.h"
#include <ROCK/Core.h>
#include <ROCK/GrabV1_3.h>
#include <Windows.h>
#include <intrin.h>
#include <atomic>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>
#include <spdlog/spdlog.h>

namespace diamond::native_casing {
namespace {
    using Eject=void(*)(RE::TESObjectREFR*,const void*,std::uint32_t);
    Eject original{};
    using Debris=void*(*)(void*,RE::TESObjectCELL*,float,const char*,RE::TESObjectREFR*,
        const RE::NiPoint3*,const RE::NiMatrix3*,const RE::NiPoint3*,const RE::NiPoint3*,float,bool,bool,bool);
    Debris debris{};
    // Accessed only by the ROCK frame owner, including its synchronous eject
    // call. prepareLoad clears tickets while the existing frame lock is held.
    LiveRoundMotion motion;
    struct LiveEjection {
        RE::TESObjectREFR* actor{};
        RE::TESAmmo* ammo{}; // borrowed only for this synchronous call
        std::uint32_t reference{};
        bool intercepted{};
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
    RE::NiPoint3 referenceAngles(const RE::NiMatrix3& rotation) noexcept {
        // Same reference-Euler convention as NativeReload's magazine spawns.
        const auto& r=rotation.entry;const double horizontal=std::hypot(double(r[0][0]),double(r[1][0]));
        const float pitch=static_cast<float>(std::atan2(-double(r[2][0]),horizontal));
        if(horizontal>1e-6)return {static_cast<float>(std::atan2(double(r[2][1]),double(r[2][2]))),pitch,static_cast<float>(std::atan2(double(r[1][0]),double(r[0][0])))};
        return {0,pitch,static_cast<float>(std::atan2(-double(r[0][1]),double(r[1][1])))};
    }
    bool finite(const RE::NiPoint3& v) noexcept {return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
    std::uint32_t spawnRound(RE::TESObjectCELL* cell,const RE::NiPoint3& position,const RE::NiMatrix3& rotation,
        const RE::NiPoint3& velocity,const RE::NiPoint3& spin) {
        auto* handler=RE::TESDataHandler::GetSingleton();
        if(!handler||!cell||!motion.available()||!finite(position)||!finite(velocity)||!finite(spin))return 0;
        RE::NEW_REFR_DATA data{};data.location=position;data.direction=referenceAngles(rotation);
        if(!finite(data.direction))return 0;
        data.object=live->ammo;data.interior=cell->IsInterior()?cell:nullptr;data.world=cell->IsExterior()?cell->worldSpace:nullptr;
        if(!data.interior&&!data.world)return 0;
        // No ExtraCount means exactly ONE (native 08BF60). TESAmmo::Load3D
        // selects AmmoSingle and rebuilds its collision for that count. This
        // real AMMO reference uses ordinary ROCK grabbing and native pickup.
        data.forcePersist=true;data.clearStillLoadingFlag=true;data.initializeScripts=false;
        const auto handle=handler->CreateReferenceAtLocation(data);const auto ref=handle.get();
        if(!ref)return 0;
        const auto id=ref->GetFormID();auto* actualCell=ref->GetParentCell();
        // An exterior ejection can cross the shooter's current cell boundary.
        if(!actualCell||!motion.add({id,live->ammo->formID,actualCell->formID,{velocity.x,velocity.y,velocity.z},{spin.x,spin.y,spin.z}})) {
            ref->Disable();ref->SetWantsDelete(true);return 0;
        }
        live->reference=id; // commit before logging can throw across the hook
        spdlog::info("Live round created: ref={:08X} ammo={:08X} count=1 persistent=true",id,live->ammo->formID);
        return id;
    }
    void* constructDebris(void* storage,RE::TESObjectCELL* cell,float lifetime,const char* model,
        RE::TESObjectREFR* actor,const RE::NiPoint3* position,const RE::NiMatrix3* rotation,
        const RE::NiPoint3* velocity,const RE::NiPoint3* spin,float scale,bool reserved,bool shell,bool firstPerson) noexcept {
        if(!live||live->actor!=actor)return debris(storage,cell,lifetime,model,actor,position,rotation,velocity,spin,scale,reserved,shell,firstPerson);
        // 331057 allocated raw storage through the game heap, but no ctor has
        // run. 331115 explicitly accepts nullptr; free this unused allocation
        // and replace the temporary effect with exactly one persistent item.
        RE::free(storage);
        if(std::exchange(live->intercepted,true)||!position||!rotation||!velocity||!spin)return nullptr;
        try {live->reference=spawnRound(cell,*position,*rotation,*velocity,*spin);}
        catch(...){spdlog::error("Live-round creation interrupted: committed reference={:08X}",live->reference);}
        return nullptr;
    }
    class WorldWriteLock {
    public:
        explicit WorldWriteLock(void* world) noexcept {
            const auto base=REL::Module::get().base();
            const auto* tls=reinterpret_cast<const std::uintptr_t*>(__readgsqword(0x58));
            const auto slot=tls?tls[*reinterpret_cast<const std::uint32_t*>(base+0x689CACC)]:0;
            if(slot&&*reinterpret_cast<const std::uint8_t*>(slot+0x1529))return;
            reinterpret_cast<void(*)(void*)>(base+0x1DF5FB0)(world);world_=world;
        }
        ~WorldWriteLock(){if(world_)reinterpret_cast<void(*)(void*)>(REL::Module::get().base()+0x1DF5FD0)(world_);}
        WorldWriteLock(const WorldWriteLock&)=delete;WorldWriteLock& operator=(const WorldWriteLock&)=delete;
    private:void* world_{};
    };
    bool updateRoundPhysics(RE::TESObjectREFR* ref,LiveRoundLaunch& entry) noexcept {
        auto* root=ref->Get3D();auto* cell=ref->GetParentCell();
        if(!root||!root->collisionObject||!cell)return false;
        const auto base=REL::Module::get().base();
        const auto* bhk=reinterpret_cast<void*(*)(RE::TESObjectCELL*)>(base+0x39B070)(cell);
        auto* world=bhk?*reinterpret_cast<void* const*>(static_cast<const std::byte*>(bhk)+0x60):nullptr;
        if(!world)return false;
        WorldWriteLock lock(world);
        // Use the VR slot verified at 1E1B474; CommonLib's flat NiObject slot
        // number differs. Never write an uninstantiated or another-world body.
        auto* collision=root->collisionObject.get();
        const auto table=*reinterpret_cast<std::uintptr_t* const*>(collision);
        auto* object=reinterpret_cast<void*(*)(void*)>(table[0xD8/8])(collision);
        if(!object)return false;
        auto* system=*reinterpret_cast<void**>(static_cast<std::byte*>(object)+0x20);
        if(!system||reinterpret_cast<void*(*)(void*)>(base+0x1E0C530)(system)!=world)return false;
        std::uint32_t id=0x7fffffff;
        reinterpret_cast<std::uint32_t*(*)(void*,std::uint32_t*)>(base+0x1E07EE0)(object,&id);
        if(id==0x7fffffff)return false;
        const auto* body=reinterpret_cast<void*(*)(void*)>(base+0x1E07D80)(object);
        if(!body)return false;
        if(!entry.prepared) {
            // A placed AMMO reference is not a debris effect. Prepare the
            // complete native collision subtree for free simulation only
            // after validating its instance in the world locked above.
            // Velocity alone does not change keyframed collision children.
            using Motion=std::uint8_t(*)(RE::NiAVObject*,std::uint32_t,bool,bool,bool);
            if(!reinterpret_cast<Motion>(base+0x1DF95B0)(root,1,true,true,true))return false;
            ref->AddChange(4);entry.prepared=true;
            return false; // native scene commands may finish on the next step
        }
        const auto* raw=static_cast<const std::byte*>(body);
        const auto flags=*reinterpret_cast<const std::uint32_t*>(raw+0x40);
        const auto trace=[&](const char* stage) {
            spdlog::info("Live round physics {}: ref={:08X} body={} flags={:08X} motion={} island={} node=({:.3f},{:.3f},{:.3f}) bodyHavok=({:.3f},{:.3f},{:.3f})",
                stage,entry.reference,id,flags,*reinterpret_cast<const std::uint32_t*>(raw+0x68),*reinterpret_cast<const std::int32_t*>(raw+0x6C),
                root->world.translate.x,root->world.translate.y,root->world.translate.z,
                *reinterpret_cast<const float*>(raw+0x30),*reinterpret_cast<const float*>(raw+0x34),*reinterpret_cast<const float*>(raw+0x38));
        };
        if(entry.launched){trace("after-step");return true;}
        if(!liveRoundDynamic(flags,*reinterpret_cast<const std::uint32_t*>(raw+0x68)))return false;
        const RE::NiPoint3 velocity{entry.velocity[0],entry.velocity[1],entry.velocity[2]},spin{entry.spin[0],entry.spin[1],entry.spin[2]};
        using Set=void(*)(RE::NiAVObject*,const RE::NiPoint3*,bool);
        // Native debris uses these same scene setters, including its exact
        // game/Havok unit conversion and linear/angular velocity semantics.
        reinterpret_cast<Set>(base+0x1E15630)(root,&velocity,true);
        reinterpret_cast<Set>(base+0x1E156D0)(root,&spin,true);
        trace("initialized");
        return true;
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
    const auto matches=[base]<std::size_t N>(std::uintptr_t rva,const std::array<std::uint8_t,N>& expected) {
        const bool valid=std::memcmp(reinterpret_cast<const void*>(base+rva),expected.data(),N)==0;
        if(!valid)spdlog::error("Chamber ejection native signature mismatch RVA={:X}",rva);
        return valid;
    };
    if(!callMatches(0x331110,0x71D520)||!callMatches(0x331057,0x30D0)||
       std::memcmp(reinterpret_cast<const void*>(base+0xE05BA0),ammoGetter,sizeof(ammoGetter))||
       !matches(0x331115,std::to_array<std::uint8_t>({0x48,0x85,0xc0,0x74,0x13}))||
       !matches(0x48E0,std::to_array<std::uint8_t>({0x40,0x53,0x48,0x83,0xec,0x20,0x83,0x3d,0x93,0x9f,0x92,0x03,0x02}))||
       !matches(0x1B91C60,std::to_array<std::uint8_t>({0x48,0x85,0xd2,0x0f,0x84,0x0a,0x01,0,0}))||
       !matches(0x11BD80,std::to_array<std::uint8_t>({0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x54,0x24,0x10,0x55,0x56,0x57,0x41,0x54,0x41}))||
       !matches(0x11C1F5,std::to_array<std::uint8_t>({0x45,0x38,0x7e,0x6a}))||
       !matches(0x39B070,std::to_array<std::uint8_t>({0xf6,0x41,0x40,0x01,0x74,0x09,0x48,0x8b,0x49,0x48}))||
       !matches(0x1E15630,std::to_array<std::uint8_t>({0x48,0x83,0xec,0x48,0xf3,0x0f,0x10,0x15,0xdc,0xf8,0x78,0x04}))||
       !matches(0x1E156D0,std::to_array<std::uint8_t>({0x48,0x83,0xec,0x48,0xf3,0x0f,0x10,0x15,0x3c,0xf8,0x78,0x04}))||
       !matches(0x1DF5FB0,std::to_array<std::uint8_t>({0x48,0x81,0xc1,0xd8,0x06,0,0,0xe9,0x74,0xd3,0xd9,0xff}))||
       !matches(0x1DF5FD0,std::to_array<std::uint8_t>({0x48,0x81,0xc1,0xd8,0x06,0,0,0xe9,0xa4,0xd5,0xd9,0xff}))||
       !matches(0x1E0C530,std::to_array<std::uint8_t>({0x48,0x8b,0x41,0x18,0x48,0x85,0xc0,0x74,0x05,0x48,0x8b,0x40,0x18,0xc3}))||
       !matches(0x1E07EE0,std::to_array<std::uint8_t>({0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0x41,0x20}))||
       !matches(0x1E07D80,std::to_array<std::uint8_t>({0x48,0x89,0x5c,0x24,0x18,0x57,0x48,0x83,0xec,0x20}))||
       !matches(0x1DF95B0,std::to_array<std::uint8_t>({0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x60}))||
       !matches(0x1E1B474,std::to_array<std::uint8_t>({0x41,0xff,0x90,0xd8,0,0,0}))) {
        spdlog::error("Chamber ejection rejected: native persistent ammo/motion functions differ from FO4VR");return false;
    }
    std::array<std::uint8_t,5> eventBytes{},debrisBytes{};
    std::memcpy(eventBytes.data(),bytes,5);std::memcpy(debrisBytes.data(),reinterpret_cast<void*>(base+0x331110),5);
    debris=reinterpret_cast<Debris>(base+0x71D520);
    try {
        F4SE::AllocTrampoline(96);
        auto& trampoline=F4SE::GetTrampoline();
        trampoline.write_call<5>(base+0x331110,&constructDebris);
        original=reinterpret_cast<Eject>(base+0x330C80);
        trampoline.write_call<5>(site,&event);
    }catch(...) {
        REL::safe_write(site,eventBytes.data(),5);REL::safe_write(base+0x331110,debrisBytes.data(),5);
        original=nullptr;
        spdlog::error("Chamber ejection hook installation failed; native behavior preserved");return false;
    }
    spdlog::info("Chamber ejection qualified: persistent recoverable AMMO rounds; native spent casings and ROCK casing hook retained");return true;
}
void manual(std::uint32_t form) noexcept {
    lease.store(form&&original?(std::uint64_t(GetTickCount()+250)<<32)|form:0,std::memory_order_release);
}
bool eject(RE::TESObjectREFR* actor,const void* instance,ChamberEjection kind) noexcept {
    if(!original||!actor||!instance)return false;
    if(kind==ChamberEjection::SpentCase){Scope scope(live,static_cast<LiveEjection*>(nullptr));original(actor,instance,0);return true;}
    if(kind!=ChamberEjection::LiveRound)return false;
    using Ammo=RE::TESAmmo*(*)(RE::TESObjectREFR*,std::uint32_t);
    auto* ammo=reinterpret_cast<Ammo>(REL::Module::get().base()+0xE05BA0)(actor,0);
    if(!ammo||ammo->formType!=RE::ENUM_FORM_ID::kAMMO||ammo->model.empty())return false;
    LiveEjection context{actor,ammo};Scope scope(live,&context);
    original(actor,instance,0);
    if(!context.reference)spdlog::warn("Live cartridge ejection failed: ammo={:08X} model={} reference not created; chamber round retained",ammo->formID,ammo->model.c_str());
    return context.reference!=0;
}
void resetMotion() noexcept {motion.clear();}
void update(const rock::api::core::SnapshotV1& frame,const rock::api::grab::v1_3::Api* grab,std::uint64_t owner) noexcept {
    using namespace rock::api;
    motion.world(frame.worldGeneration);
    constexpr auto writes=static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed)|static_cast<std::uint32_t>(core::LifecycleFlag::VisualWriteAllowed);
    if(motion.empty()||!grab||!frame.providerReady||!frame.frikSkeletonReady||frame.menuBlocking||frame.configBlocking||(frame.lifecycleFlags&writes)!=writes)return;
    std::array<std::uint32_t,2> targeted{};bool handsReady=true;
    for(unsigned i=0;i<2;++i) {
        grab::HandInteractionStateV1 state;
        if(grab->v1_2.v1_1.v1.getHandInteractionStateV1(owner,i?Hand::Left:Hand::Right,&state)!=Status::Ok||
           state.worldGeneration!=frame.worldGeneration||state.skeletonGeneration!=frame.skeletonGeneration||state.providerGeneration!=frame.providerGeneration||
           state.frameIndex>frame.frameIndex||frame.frameIndex-state.frameIndex>1){handsReady=false;break;}
        // Even an approaching grab wins over delayed ejection motion.
        targeted[i]=state.targetFormId;
    }
    motion.update(frame.deltaSeconds,[&](LiveRoundLaunch& entry,bool expired) {
        auto* ref=RE::TESForm::GetFormByID<RE::TESObjectREFR>(entry.reference);
        auto* ammo=ref?ref->GetObjectReference():nullptr;auto* cell=ref?ref->GetParentCell():nullptr;
        if(!ref||!ammo||ammo->formID!=entry.ammo||ref->IsDeleted()||ref->IsDisabled()||!cell||cell->formID!=entry.cell||
           targeted[0]==entry.reference||targeted[1]==entry.reference)return true;
        if(entry.launched) {
            if(entry.age-entry.launchAge<.5f&&!expired)return false;
            if(!updateRoundPhysics(ref,entry))spdlog::warn("Live round post-launch physics unavailable: ref={:08X} ammo={:08X}",entry.reference,entry.ammo);
            return true;
        }
        if(handsReady&&updateRoundPhysics(ref,entry)){entry.launched=true;entry.launchAge=entry.age;spdlog::info("Live round launched: ref={:08X} ammo={:08X} wait={:.3f}s",entry.reference,entry.ammo,entry.age);return false;}
        if(expired)spdlog::warn("Live round launch timed out: ref={:08X} ammo={:08X} handsReady={}; recoverable reference retained",entry.reference,entry.ammo,handsReady);
        return false;
    });
}
}
