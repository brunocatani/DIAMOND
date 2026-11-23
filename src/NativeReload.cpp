#include "PCH.h"
#include "RockAccess.h"
#include "LoadedFormID.h"
#include "NativeReload.h"
#include "LoosePresentation.h"
#include "NativeCasing.h"
#include "NativeReserve.h"
#include "Admission.h"
#include "SourcePath.h"
#include "MagazinePartLookup.h"
#include <RE/NetImmerse/NiCloningProcess.h>
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cctype>
#include <spdlog/spdlog.h>

namespace diamond {
namespace parts=rock::api::weaponparts;
struct NativeReload::Scene {
    RE::NiPointer<RE::NiNode> weaponRoot,worldRoot,clone;
    RE::NiPointer<RE::NiNode> emptyClone;
    RE::NiPointer<RE::NiAVObject> full,empty;
    std::array<RE::NiPointer<RE::NiAVObject>,14> parked;
    std::array<bool,14> parkedCulled{};
    std::array<RE::NiPointer<RE::NiAVObject>,8> chamberNodes;
    std::array<bool,8> chamberCulled{};
    std::size_t chamberCount{};
    std::size_t parkedCount{};
    std::vector<RE::NiAVObject*> cloneNodes; // borrowed from retained clones, populated only during binding
    std::array<RE::NiAVObject*,128> payloadNodes{};
    std::array<bool,128> payloadCulled{};
    std::size_t payloadCount{};
    std::array<RE::NiAVObject*,256> excludedNodes{}; // borrowed from retained full/empty roots
    std::array<bool,256> excludedCulled{};
    std::size_t excludedCount{};
    bool fullCulled{},emptyCulled{},hidden{},sharedBody{};
    const MagazineProfile* profile{};
    std::uint32_t capacity{}; // the live weapon's capacity at bind, else the pack's
    std::uint32_t fullForm{},emptyForm{};
    std::uint32_t weaponForm{},dropRounds{};
    std::uint64_t weaponGeneration{};
    const rock::api::weaponparts::Api* parts{};
    rock::api::OwnerToken partOwner{};
    std::uint64_t rootKey{};
    WeaponMagazineKey ammoKey;
    std::uint32_t dropReference{};
    bool dropping{},dropFull{};
    float dropElapsed{},dropLoadWait{};
    bool retainedDrop{};
    bool presentationWarning{},presentationCaptured{};
    float dropDistance{},dropStartDistance{};
};
NativeReload::NativeReload()=default;
NativeReload::~NativeReload()=default;
namespace {
using namespace rock::api;
bool magazineDataReady{};
bool modelPathMatches(std::string_view expected,std::string_view actual) noexcept {
    if(expected.size()!=actual.size())return false;
    const auto normalize=[](unsigned char c){return c=='\\'?'/':static_cast<char>(std::tolower(c));};
    for(std::size_t i=0;i<expected.size();++i)if(normalize(expected[i])!=normalize(actual[i]))return false;
    return true;
}
template<std::size_t N>bool verified(std::uintptr_t rva,const std::array<std::uint8_t,N>& bytes) noexcept {
    std::array<std::uint8_t,N> actual{};SIZE_T read{};
    const bool valid=ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(REL::Module::get().base()+rva),actual.data(),N,&read)&&read==N&&actual==bytes;
    if(!valid)spdlog::error("Physical reload native signature mismatch RVA={:X}",rva);
    return valid;
}
RE::EquippedItem* equipped(std::uint32_t form) noexcept {
    auto* player=RE::PlayerCharacter::GetSingleton();
    auto* process=player?player->currentProcess:nullptr;
    auto* data=process?process->middleHigh:nullptr;
    if(!data||data->equippedItems.empty()||data->equippedItems.size()>8)return nullptr;
    auto& item=data->equippedItems[0];
    if(!item.item.object||item.item.object->formID!=form||item.item.object->formType!=RE::ENUM_FORM_ID::kWEAP||!item.data)return nullptr;
    return &item;
}
Transform copy(const RE::NiTransform& n) noexcept {
    Transform t;for(int r=0;r<3;++r)for(int c=0;c<3;++c)t.rotate[r*3+c]=n.rotate.entry[r][c];
    t.translate[0]=n.translate.x;t.translate[1]=n.translate.y;t.translate[2]=n.translate.z;t.scale=n.scale;return t;
}
RE::NiTransform copy(const Transform& t) noexcept {
    RE::NiTransform n;for(int r=0;r<3;++r)for(int c=0;c<3;++c)n.rotate.entry[r][c]=t.rotate[r*3+c];
    n.translate={t.translate[0],t.translate[1],t.translate[2]};n.scale=t.scale;return n;
}
RE::NiPoint3 referenceAngles(const Transform& t) noexcept {
    // Same native reference-Euler conversion as regular ROCK's
    // TransformMath::matrixToReferenceEulerRadians (including the pole case).
    const auto* r=t.rotate;const double horizontal=std::hypot(double(r[0]),double(r[3]));
    const float pitch=static_cast<float>(std::atan2(-double(r[6]),horizontal));
    if(horizontal>1e-6)return {static_cast<float>(std::atan2(double(r[7]),double(r[8]))),pitch,static_cast<float>(std::atan2(double(r[3]),double(r[0])))};
    return {0,pitch,static_cast<float>(std::atan2(-double(r[1]),double(r[4])))};
}
RE::TESObjectREFR* magazineRef(std::uint32_t id,std::uint32_t full,std::uint32_t empty) noexcept {
    auto* form=RE::TESForm::GetFormByID(id);auto* ref=form?form->As<RE::TESObjectREFR>():nullptr;
    auto* base=ref?ref->GetObjectReference():nullptr;
    return ref&&base&&!ref->IsDeleted()&&!ref->IsDisabled()&&(base->formID==full||base->formID==empty)?ref:nullptr;
}
std::uint32_t spawn(std::uint32_t form,const Transform& world,std::uint32_t cellId=0) noexcept {
    if(!validTransform(world)||std::abs(world.scale-1.f)>.001f)return 0;
    auto* handler=RE::TESDataHandler::GetSingleton();auto* player=RE::PlayerCharacter::GetSingleton();
    auto* cell=cellId?RE::TESForm::GetFormByID<RE::TESObjectCELL>(cellId):player?player->GetParentCell():nullptr;auto* base=RE::TESForm::GetFormByID(form);
    auto* object=base?base->As<RE::TESBoundObject>():nullptr;
    if(!handler||!cell||!object)return 0;
    RE::NEW_REFR_DATA data{};data.location={world.translate[0],world.translate[1],world.translate[2]};data.direction=referenceAngles(world);
    data.object=object;data.interior=cell->IsInterior()?cell:nullptr;data.world=cell->IsExterior()?cell->worldSpace:nullptr;
    data.clearStillLoadingFlag=true;data.initializeScripts=false;data.forcePersist=true;
    const auto handle=handler->CreateReferenceAtLocation(data);const auto ref=handle.get();
    return ref?ref->GetFormID():0;
}
void setCull(RE::NiAVObject* object,bool culled) noexcept {
    // CommonLib's SetAppCulled declaration calls slot 2D. In FO4VR that
    // slot is a property setter: bool(true) becomes an invalid pointer.
    // Match regular ROCK's EquippedWeaponVisualState: the verified VR entry
    // sets the cull bit AND invalidates ancestor geometry caches (slot 30).
    using SetCull=void(*)(RE::NiAVObject*,bool);
    reinterpret_cast<SetCull>(REL::Module::get().base()+0x1C23380)(object,culled);
}
// Search only during admission. Reject duplicates and truncated traversal.
RE::NiNode* findWeapon(RE::NiNode* root) noexcept {
    std::array<RE::NiAVObject*,8192> nodes{};std::size_t count=1,slots=0;nodes[0]=root;RE::NiNode* found{};
    for(std::size_t i=0;i<count;++i) {
        auto* node=nodes[i];if(!node)continue;
        if(node->name.c_str()&&std::strcmp(node->name.c_str(),"Weapon")==0){if(found)return nullptr;found=node->IsNode();}
        if(auto* parent=node->IsNode())for(const auto& child:parent->children){if(++slots>nodes.size())return nullptr;if(child){if(count==nodes.size()||child->parent!=parent)return nullptr;nodes[count++]=child.get();}}
    }
    return found;
}
RE::NiAVObject* sourceNode(RE::NiNode* root,OwnerToken owner,const weaponparts::Api& api,std::uint64_t generation,std::uint64_t key,std::uint64_t rootKey) noexcept {
    std::array<std::uint32_t,64> indices{};std::size_t count=0;
    while(key!=rootKey) {
        std::uint64_t parent{};std::uint32_t child{};
        if(!key||count==indices.size()||api.querySourcePath(owner,kReloadWeaponSlot,generation,key,&parent,&child)!=Status::Ok||!parent)return nullptr;
        indices[count++]=child;key=parent;
    }
    RE::NiAVObject* object=root;
    while(count) {
        auto* node=object?object->IsNode():nullptr;const auto index=indices[--count];
        // NiTArray's size is the number of live children, not the last slot.
        // Provider paths preserve actual slots, including holes left by parts.
        if(!node||index>=node->children.capacity())return nullptr;
        const auto slot=static_cast<decltype(node->children.capacity())>(index);
        if(!node->children[slot]||node->children[slot]->parent!=node)return nullptr;
        object=node->children[slot].get();
    }
    return object;
}
std::uint32_t spawnCounted(MagazineAmmo* ammo,std::uint32_t full,std::uint32_t empty,std::uint32_t capacity,std::uint32_t rounds,const Transform& world,std::uint32_t cell=0,std::uint32_t ammoForm=0) noexcept {
    if(!ammo||!ammo->available||rounds>capacity||ammo->world().size()==MagazineAmmo::kWorldLimit)return 0;
    const auto id=spawn(rounds?full:empty,world,cell);if(!id)return 0;
    if(!ammo->add(MagazineRounds{id,full,empty,capacity,rounds,ammoForm})) {
        if(auto* ref=RE::TESForm::GetFormByID<RE::TESObjectREFR>(id)){ref->Disable();ref->SetWantsDelete(true);}
        spdlog::error("Magazine ammunition registration failed ref={:08X}",id);return 0;
    }
    spdlog::info("Magazine created ref={:08X} rounds={}/{}",id,rounds,capacity);return id;
}
WeaponMagazineKey equippedMagazineKey(std::uint32_t weapon,bool assign=true) noexcept {
    auto* item=equipped(weapon);auto* player=RE::PlayerCharacter::GetSingleton();
    if(!item||!player||!player->inventoryList||player->inventoryList->data.size()>65535)return {};
    RE::BSTSmartPointer<RE::ExtraDataList> extra,fallback;unsigned matches{},exactMatches{};std::uint32_t fallbackCount{};
    {const RE::BSAutoReadLock lock{player->inventoryList->rwLock};
        for(const auto& inventory:player->inventoryList->data)if(inventory.object==item->item.object) {
            unsigned visited{};
            for(auto* stack=inventory.stackData.get();stack&&visited++<65535;stack=stack->nextStack.get())if(stack->IsEquipped()) {
                ++matches;fallback=stack->extra;fallbackCount=stack->count;
                if(stack->extra&&item->item.instanceData)if(const auto* instance=stack->extra->GetByType<RE::ExtraInstanceData>();instance&&instance->data.get()==item->item.instanceData.get()) {
                    if(stack->count!=1)return {};extra=stack->extra;++exactMatches;
                }
            }
        }
    }
    // Equipped data can be a native runtime copy. Like regular ROCK's equip
    // transfer, one uniquely equipped stack is still authoritative in that case.
    if(!extra&&matches==1&&fallbackCount==1)extra=fallback;
    if(exactMatches>1||!extra){spdlog::warn("Magazine state cannot identify one equipped inventory instance weapon={:08X} matches={} exact={} count={}",weapon,matches,exactMatches,fallbackCount);return {};}
    using Read=void(*)(RE::ExtraDataList*,std::uint16_t*,std::uint32_t*);
    const auto read=reinterpret_cast<Read>(REL::Module::get().base()+0x98830);
    std::uint16_t unique{};std::uint32_t owner{};read(extra.get(),&unique,&owner);
    if(!unique) {
        if(!assign)return {};
        // Use the engine's unused inventory-ID allocator, not a pointer, stack
        // index, base weapon ID, or a private counter competing with native IDs.
        using Allocate=std::uint16_t(*)(RE::TESObjectREFR*);
        using Write=void(*)(RE::ExtraDataList*,std::uint16_t,std::uint32_t);
        unique=reinterpret_cast<Allocate>(REL::Module::get().base()+0x3E3A10)(player);if(!unique)return {};
        reinterpret_cast<Write>(REL::Module::get().base()+0x98880)(extra.get(),unique,player->GetFormID());
        player->AddChange(0x20);read(extra.get(),&unique,&owner);
    }
    return {weapon,owner,unique};
}
RE::NiAVObject* magazinePiece(RE::NiAVObject* root,std::string_view path,bool* absent=nullptr) noexcept {
    if(absent)*absent=false;
    // The profile parser validates the root name. Cloning can rename that root;
    // every descendant component must still match uniquely in either tree.
    path.remove_prefix(path.find('/')+1);auto* object=root;unsigned depth=0;
    while(!path.empty()&&++depth<64) {
        const auto slash=path.find('/');const auto part=path.substr(0,slash);auto* parent=object?object->IsNode():nullptr;
        if(!parent||parent->children.size()>8192)return nullptr;object=nullptr;
        for(const auto& child:parent->children)if(child&&child->name.c_str()&&part==child->name.c_str()) {
            if(object||child->parent!=parent)return nullptr;object=child.get();
        }
        if(!object){if(absent)*absent=true;return nullptr;}
        if(slash==std::string_view::npos)return object->IsTriShape()?object:nullptr;
        path.remove_prefix(slash+1);
    }
    return nullptr;
}
}
bool NativeReload::initialize() noexcept {
    (void)sound_.initialize();
    // FO4VR 1.2.72: EC48C0 and EC4B90 both acquire weapon data via EE3310
    // and read/write +18. E4E3B0 calls both around its capacity/reserve clamp.
    // E50DA0 constructs the raw instance via E5F8B0. Toolkit's shell helper
    // and native FF41C1/FF41D9 use that same instance/equip-index contract.
    // ROCK patches 22 bytes at 330C80 and 14 at EC4B90 (its shared-reserve
    // clamp for two weapons on one ammunition); check each intact body past
    // the patch, then call the ENTRY so ROCK's hooks still run.
    ready_=verified(0xEC48C0,std::to_array<std::uint8_t>({0x40,0x53,0x48,0x83,0xEC,0x20,0x4C,0x8D,0x44,0x24,0x48,0x33,0xDB}))&&
        verified(0xEC4B9E,std::to_array<std::uint8_t>({0x48,0xC7,0x44,0x24,0x20,0,0,0,0,0xE8,0x64,0xE7,0x01,0,0x48,0x8B,0x4C,0x24,0x20,0x84,0xC0,0x74,0x03,0x89,0x59,0x18}))&&
        verified(0xE50DA0,std::to_array<std::uint8_t>({0x40,0x53,0x48,0x83,0xEC,0x20,0x48,0x8B,0xDA,0xE8,0x02,0xEB,0,0}))&&
        verified(0x330C96,std::to_array<std::uint8_t>({0x48,0x8B,0x02,0x4C,0x8B,0xF1,0x48,0x85,0xC0,0x0F,0x84,0xB0,0x04,0,0}))&&
        verified(0x1C13FF0,std::to_array<std::uint8_t>({0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xEC,0x20,0x48,0x8B,0x01}))&&
        verified(0x1C23380,std::to_array<std::uint8_t>({0x0F,0xB6,0x81,0x08,0x01,0,0,0x24,0x01,0x3A,0xC2,0x74,0x5B,0x84,0xD2,0x74,0x0A}));
    magazineDataReady=verified(0x98830,std::to_array<std::uint8_t>({0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xfa}))&&
        verified(0x98880,std::to_array<std::uint8_t>({0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x56,0x41,0x56,0x41,0x57}))&&
        verified(0x3E3A10,std::to_array<std::uint8_t>({0x4c,0x8b,0xdc,0x53,0x56,0x57,0x48,0x83,0xec,0x60,0x33,0xf6}))&&
        verified(0x3DD0A0,std::to_array<std::uint8_t>({0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20}))&&
        verified(0x11C1F5,std::to_array<std::uint8_t>({0x45,0x38,0x7e,0x6a}));
    capacityLayout_=verified(0xE4E5DD,std::to_array<std::uint8_t>({0x0F,0xB7,0x81,0x30,0x01,0,0}))&&
        verified(0xE4E5E9,std::to_array<std::uint8_t>({0x0F,0xB7,0x80,0xC8,0x02,0,0}))&&
        verified(0xE4E9EA,std::to_array<std::uint8_t>({0x0F,0xB7,0x80,0x30,0x01,0,0}))&&
        verified(0xE4E9F6,std::to_array<std::uint8_t>({0x0F,0xB7,0x80,0xC8,0x02,0,0}));
    if(!capacityLayout_)spdlog::warn("Live weapon capacity layout not verified; published magazine capacities are used");
    ready_=ready_&&magazineDataReady&&reserve::install();
    spdlog::info("Physical reload native calls qualified={}; magazine persistence qualified={}",ready_,magazineDataReady);return ready_;
}
bool NativeReload::bindAmmunition(std::uint32_t loaded,InstalledMagazine& restored) noexcept {
    if(!scene_||!ammo_||!ammo_->available)return false;
    auto& s=*scene_;s.ammoKey=equippedMagazineKey(s.weaponForm);
    if(!s.ammoKey.valid()){spdlog::warn("Magazine identity rejected weapon={:08X} owner={:08X} unique={}",s.weaponForm,s.ammoKey.owner,s.ammoKey.unique);return false;}
    auto* state=ammo_->find(s.ammoKey);
    const bool existing=state!=nullptr;
    const auto currentAmmo=reserve::currentAmmo();if(!currentAmmo)return false;
    bool nativeLoad=!existing;
    if(state&&s.profile->unitLoading&&state->ammoForm==currentAmmo){
        const auto excess=state->rounds> s.capacity?state->rounds-s.capacity:0u;
        if(excess&&!reserve::give(currentAmmo,excess))return false;
        state->rounds=std::min(state->rounds,s.capacity);state->capacity=s.capacity;
        state->fullForm=s.fullForm;state->emptyForm=s.emptyForm;
    }
    if(state&&(state->fullForm!=s.fullForm||state->emptyForm!=s.emptyForm||state->capacity!=s.capacity||(state->ammoForm&&state->ammoForm!=currentAmmo))) {
        if(state->pendingRoundsPlusOne)return false;
        if((state->flags&ReserveSeparated)&&!reserve::give(state->ammoForm,state->loaded())){ammo_->available=false;return false;}
        nativeLoad=true;state->ammoForm=currentAmmo;state->mechanism={};
        // An actual workbench magazine-OMOD change admits the new native load;
        // it never changes any previously dropped reference's ammunition.
        state->fullForm=s.fullForm;state->emptyForm=s.emptyForm;state->capacity=s.capacity;
        state->rounds=std::min(state->capacity,loaded?loaded-1:0u);state->flags=Installed|(loaded?Chamber:0u);
    }
    if(!state) {
        InstalledMagazine initial;initial.key=s.ammoKey;initial.fullForm=s.fullForm;initial.emptyForm=s.emptyForm;
        initial.capacity=s.capacity;initial.rounds=loaded?loaded-1:0;initial.flags=Installed|(loaded?Chamber:0u);
        if(!ammo_->add(initial))return false;state=ammo_->find(s.ammoKey);
    }
    if(!state||!state->valid()||(loaded!=state->loaded()&&!fill(s.weaponForm,state->loaded())))return false;
    if(!state->ammoForm)state->ammoForm=currentAmmo;
    if(nativeLoad) {
        const auto available=std::min(state->loaded(),reserve::count(state->ammoForm));
        state->rounds=available?available-1:0;state->flags=Installed|(available?Chamber:0u);
    }
    if(!state->ammoForm)return false;
    if(!(state->flags&ReserveSeparated)) {
        const auto debit=std::min(state->loaded(),reserve::count(state->ammoForm));
        if(!reserve::take(state->ammoForm,debit)){ammo_->available=false;return false;}
        state->flags|=ReserveSeparated;
        spdlog::info("Magazine reserve separated weapon={:08X} ammo={:08X} loaded={} debited={}",s.weaponForm,state->ammoForm,state->loaded(),debit);
    }
    if(!fill(s.weaponForm,state->loaded()))return false;
    reserve::renew(s.weaponForm);
    restored=*state;
    spdlog::info("Magazine state bound: weapon={:08X} owner={:08X} unique={} restored={} magazine={}/{} chamber={} installed={} nativeBefore={} operating={:.4f} bolt={:.4f} mechanismFlags={:02X}",
        s.weaponForm,s.ammoKey.owner,s.ammoKey.unique,existing,state->rounds,state->capacity,bool(state->flags&Chamber),bool(state->flags&Installed),loaded,state->mechanism.operating,state->mechanism.bolt,state->mechanism.flags);
    return true;
}
bool NativeReload::saveAmmunition(std::uint32_t rounds,std::uint32_t flags,const MechanismState& mechanism) noexcept {
    auto* state=scene_&&ammo_?ammo_->find(scene_->ammoKey):nullptr;if(!state)return false;
    auto next=*state;next.mechanism=mechanism;next.rounds=rounds;next.flags=flags|(state->flags&ReserveSeparated);if(!next.valid())return false;*state=next;reserve::renew(scene_->weaponForm);return true;
}
bool NativeReload::ammunitionBound() const noexcept {return scene_&&ammo_&&ammo_->find(scene_->ammoKey);}
WeaponMagazineKey NativeReload::equippedKey(std::uint32_t weapon) noexcept {return equippedMagazineKey(weapon,false);}
void NativeReload::capturePresentation(const Profile& profile,std::span<const std::uint64_t> trackKeys,std::span<const parts::DriveTarget> drives) noexcept {
    if(!scene_||!ammunitionBound())return;
    auto& s=*scene_;auto* root=s.weaponRoot.get();if(!root)return;
    loose_presentation::contract::ItemState state;
    char instanceName[32]{};std::snprintf(instanceName,sizeof(instanceName),"Weapon  (%08X)",s.weaponForm);
    std::array<RE::NiAVObject*,loose_presentation::contract::kMaxItemParts> nodes{};
    bool complete=true;const char* failure="none";const char* failedNode="";std::uint64_t failedSource{};
    std::array<RE::NiAVObject*,parts::kMaxDrives> drivenNodes{};
    const auto reject=[&](const char* reason,RE::NiAVObject* node=nullptr) {
        if(complete){failure=reason;failedNode=node&&node->name.c_str()?node->name.c_str():"";}
        complete=false;
    };
    const auto append=[&](RE::NiAVObject* node) {
        if(!node||node==root||std::find(nodes.begin(),nodes.begin()+state.count,node)!=nodes.begin()+state.count)return;
        // This wrapper registers the whole model in the actor's Weapon frame.
        // A dropped reference owns its own placement; only its parts persist.
        if(node->name.c_str()&&!std::strcmp(node->name.c_str(),instanceName))return;
        if(state.count==nodes.size()){reject("part-count",node);return;}
        std::array<RE::NiAVObject*,64> reverse{};std::size_t depth{};
        for(auto* at=node;at&&at!=root;at=at->parent) {
            if(depth==reverse.size()){reject("parent-depth",node);return;}reverse[depth++]=at;
        }
        if(!depth||reverse[depth-1]->parent!=root){reject("foreign-parent",node);return;}
        auto& part=state.parts[state.count];std::size_t used{};
        for(std::size_t i=depth;i>0;--i) {
            const auto* name=reverse[i-1]->name.c_str();if(!name||!*name){reject("unnamed-parent",node);return;}
            const auto bytes=std::strlen(name);if(used+bytes+1>=sizeof(part.path)){reject("path-length",node);return;}
            if(used)part.path[used++]='/';std::memcpy(part.path+used,name,bytes);used+=bytes;part.path[used]=0;
        }
        part.local=copy(node->local);part.hidden=node->GetAppCulled()?1u:0u;
        nodes[state.count++]=node;
    };
    const auto appendChain=[&](RE::NiAVObject* node) {
        for(unsigned depth=0;node&&node!=root&&depth<64;++depth,node=node->parent)append(node);
    };
    appendChain(s.full.get());if(!s.sharedBody)appendChain(s.empty.get());
    for(std::size_t i=0;i<s.payloadCount;++i)appendChain(s.payloadNodes[i]);
    for(std::size_t i=0;i<s.excludedCount;++i)appendChain(s.excludedNodes[i]);
    for(std::size_t i=0;i<s.parkedCount;++i)appendChain(s.parked[i].get());
    for(auto index:profile.slideTracks) {
        // Use the same current-generation identity that drives this part.
        // Authored animation paths can omit native NIF wrapper parents.
        const auto key=index<trackKeys.size()?trackKeys[index]:0;
        auto* at=s.parts&&key?sourceNode(root,s.partOwner,*s.parts,s.weaponGeneration,key,s.rootKey):nullptr;
        if(!at){failedSource=key;reject("bound-source-unavailable");break;}
        appendChain(at);
    }
    // Part drives apply after this callback. Reading node locals here can
    // capture the animation's resting bolt rather than our submitted pose.
    for(std::size_t i=0;complete&&i<drives.size();++i) {
        if(i>=drivenNodes.size()||drives[i].weaponGenerationKey!=s.weaponGeneration) {reject("drive-generation");break;}
        drivenNodes[i]=sourceNode(root,s.partOwner,*s.parts,s.weaponGeneration,drives[i].sourceKey,s.rootKey);
        if(!drivenNodes[i])reject("drive-source-unavailable");
    }
    for(std::size_t i=0;complete&&i<drives.size();++i) {
        auto* node=drivenNodes[i];
        std::array<RE::NiAVObject*,64> parents{};std::size_t depth{};
        for(auto* p=node->parent;p&&p!=root;p=p->parent) {
            if(depth==parents.size()){reject("drive-parent-depth");break;}
            parents[depth++]=p;
        }
        // api::Transform{} has a zero matrix, not an identity rotation.
        auto parentRoot=identityTransform();
        for(std::size_t j=depth;complete&&j>0;--j) {
            auto* parent=parents[j-1];
            const auto driven=std::find(drivenNodes.begin(),drivenNodes.begin()+drives.size(),parent);
            if(driven!=drivenNodes.begin()+drives.size())parentRoot=drives[driven-drivenNodes.begin()].targetTransform;
            else parentRoot=compose(parentRoot,copy(parent->local));
        }
        const auto part=std::find(nodes.begin(),nodes.begin()+state.count,node);
        if(part==nodes.begin()+state.count){reject("drive-not-captured");break;}
        state.parts[part-nodes.begin()].local=compose(inverse(parentRoot),drives[i].targetTransform);
    }
    if(complete) {
        loose_presentation::publish(s.ammoKey,state);
        if(!s.presentationCaptured) {
            s.presentationCaptured=true;
            spdlog::info("Loose weapon presentation captured weapon={:08X} owner={:08X} unique={} parts={} generation={}",s.weaponForm,s.ammoKey.owner,s.ammoKey.unique,state.count,s.weaponGeneration);
        }
    }
    else {
        loose_presentation::move(s.ammoKey,{s.ammoKey.weapon,0,0});
        if(!s.presentationWarning) {
            s.presentationWarning=true;
            spdlog::warn("Loose weapon presentation capture incomplete weapon={:08X} parts={} stage={} node='{}' source={} rootSource={} generation={}",s.weaponForm,state.count,failure,failedNode,failedSource,s.rootKey,s.weaponGeneration);
        }
    }
}
bool NativeReload::countForSave(std::uint32_t& output) const noexcept {
    return scene_&&ammunitionBound()&&equippedMagazineKey(scene_->weaponForm,false)==scene_->ammoKey&&count(scene_->weaponForm,output);
}
bool NativeReload::worldRounds(MagazineAmmo& ammo,std::uint32_t id,std::uint32_t full,std::uint32_t empty,std::uint32_t capacity,std::uint32_t& rounds) noexcept {
    if(!magazineDataReady||!ammo.available)return false;
    auto* ref=magazineRef(id,full,empty);if(!ref)return false;
    auto* saved=ammo.find(id);
    if(!saved) {
        using Persist=void(*)(RE::TESObjectREFR*,bool);
        reinterpret_cast<Persist>(REL::Module::get().base()+0x3DD0A0)(ref,true);ref->AddChange(0x800);
        if(!ammo.add(MagazineRounds{id,full,empty,capacity,ref->GetObjectReference()->formID==full?capacity:0u}))return false;
        saved=ammo.find(id);
        spdlog::info("Previously untracked magazine initialized from its full/empty object state: ref={:08X} rounds={}/{}",id,saved->rounds,capacity);
    }
    // A recorded magazine keeps the capacity it was filled under (the live
    // weapon's); `capacity` only seeds an untracked one.
    if(!saved||saved->fullForm!=full||saved->emptyForm!=empty)return false;
    rounds=saved->rounds;return true;
}
bool NativeReload::peekRounds(const MagazineAmmo& ammo,std::uint32_t id,std::uint32_t full,std::uint32_t empty,std::uint32_t capacity,
    std::uint32_t& rounds,std::uint32_t& ammoForm) noexcept {
    if(!magazineDataReady||!ammo.available)return false;
    auto* ref=magazineRef(id,full,empty);if(!ref)return false;
    const auto world=ammo.world();
    const auto saved=std::lower_bound(world.begin(),world.end(),id,[](const auto& value,std::uint32_t reference){return value.reference<reference;});
    if(saved!=world.end()&&saved->reference==id) {
        if(saved->fullForm!=full||saved->emptyForm!=empty)return false;
        rounds=saved->rounds;ammoForm=saved->ammoForm;return true;
    }
    // Untracked: its full or empty object says the rounds, as worldRounds would record them.
    rounds=ref->GetObjectReference()->formID==full?capacity:0u;ammoForm=0;return true;
}
bool NativeReload::reserveRounds(std::uint32_t& rounds,std::uint32_t& perMagazine) const noexcept {
    const auto* state=scene_&&ammo_?ammo_->find(scene_->ammoKey):nullptr;
    if(!state||!state->ammoForm)return false;
    rounds=reserve::count(state->ammoForm);perMagazine=scene_->profile->unitLoading?1u:scene_->capacity;
    return perMagazine!=0;
}
bool NativeReload::compatibleObjectForms(std::uint32_t id,std::uint32_t& full,std::uint32_t& empty) const noexcept {
    if(!scene_)return false;full=scene_->fullForm;empty=scene_->emptyForm;
    if(!scene_->profile->unitLoading)return true;
    const auto* loose=ammo_?ammo_->find(id):nullptr;const auto* installed=ammo_?ammo_->find(scene_->ammoKey):nullptr;
    if(!loose||!installed||!installed->ammoForm||loose->capacity!=1||loose->rounds!=1||loose->ammoForm!=installed->ammoForm)return false;
    full=loose->fullForm;empty=loose->emptyForm;return true;
}
bool NativeReload::magazineRounds(std::uint32_t id,std::uint32_t& rounds) noexcept {
    std::uint32_t full{},empty{};
    if(!compatibleObjectForms(id,full,empty)||!ammo_||!worldRounds(*ammo_,id,full,empty,scene_->profile->unitLoading?1u:scene_->capacity,rounds))return false;
    auto* saved=ammo_->find(id);const auto* installed=ammo_->find(scene_->ammoKey);
    if(!saved||!installed||!installed->ammoForm)return false;
    if(!saved->ammoForm)saved->ammoForm=installed->ammoForm;
    return saved->ammoForm==installed->ammoForm;
}
bool NativeReload::worldMagazine(std::uint32_t id,std::uint32_t& base,Transform& world,Point& center,float& radius) noexcept {
    auto* ref=RE::TESForm::GetFormByID<RE::TESObjectREFR>(id);auto* form=ref?ref->GetObjectReference():nullptr;
    if(!ref||!form||ref->IsDeleted()||ref->IsDisabled())return false;
    auto* node=ref->Get3D();if(!node)return false;
    base=form->formID;world=copy(node->world);center={node->worldBound.center.x,node->worldBound.center.y,node->worldBound.center.z};radius=node->worldBound.fRadius;
    return validTransform(world)&&std::isfinite(radius)&&radius>=0&&radius<1000;
}
void NativeReload::recoverPendingDrops() noexcept {
    if(!ammo_||!ammo_->available||!magazineDataReady)return;
    for(const auto& pending:ammo_->weapons())if(pending.pendingRoundsPlusOne&&!(scene_&&scene_->dropping&&scene_->ammoKey==pending.key)) {
        const auto id=spawnCounted(ammo_,pending.fullForm,pending.emptyForm,pending.capacity,pending.pendingRoundsPlusOne-1,pending.dropWorld,pending.dropCell,pending.ammoForm);
        if(id){auto* state=ammo_->find(pending.key);state->pendingRoundsPlusOne=0;state->dropCell=0;spdlog::info("Recovered interrupted magazine extraction ref={:08X}",id);}
        break; // at most one native spawn per frame
    }
}
bool NativeReload::count(std::uint32_t weapon,std::uint32_t& out) const noexcept {
    if(!ready_||!equipped(weapon))return false;
    using Read=std::uint32_t(*)(RE::AIProcess*,std::uint32_t);
    out=reinterpret_cast<Read>(REL::Module::get().base()+0xEC48C0)(RE::PlayerCharacter::GetSingleton()->currentProcess,0);
    return out<=65535;
}
bool NativeReload::fill(std::uint32_t weapon,std::uint32_t amount) const noexcept {
    if(!ready_||amount>65535||!equipped(weapon))return false;
    using Set=void(*)(RE::AIProcess*,std::uint32_t,std::uint32_t);
    reinterpret_cast<Set>(REL::Module::get().base()+0xEC4B90)(RE::PlayerCharacter::GetSingleton()->currentProcess,0,amount);
    std::uint32_t actual{};return count(weapon,actual)&&actual==amount;
}
bool NativeReload::ejectChamber(std::uint32_t weapon,ChamberEjection kind,const ChamberEjectionPlacement* origin) const noexcept {
    if(!ready_||!equipped(weapon))return false;
    struct Instance {
        RE::TESForm* object{};RE::TBO_InstanceData* data{};
        ~Instance(){if(data&&data->DecRef()==0)delete data;}
    } raw;
    static_assert(sizeof(Instance)==0x10);
    using Get=Instance*(*)(RE::Actor*,Instance*,std::uint32_t);
    auto* player=RE::PlayerCharacter::GetSingleton();
    reinterpret_cast<Get>(REL::Module::get().base()+0xE50DA0)(player,&raw,0);
    if(!raw.object||raw.object->formID!=weapon)return false;
    return native_casing::eject(player,&raw,kind,origin);
}
// The equipped weapon instance's magazine capacity, or 0 when unreadable.
// FO4VR 1.2.72 raw disassembly (2026-10-08, two agreeing sources): E4E3B0 at
// E4E5DD/E4E5E9 and E4E930 at E4E9EA/E4E9F6 read the uint16 at instance
// +0x130, else at the weapon form +0x2C8 (its embedded instance at +0x198;
// ammo +0x68/+0x200 and flags +0x110/+0x2A8 share that delta). Both reads are
// byte-checked in initialize() before use.
std::uint32_t NativeReload::liveCapacity(std::uint32_t weapon) const noexcept {
    if(!ready_||!capacityLayout_||!equipped(weapon))return 0;
    struct Instance {
        RE::TESForm* object{};RE::TBO_InstanceData* data{};
        ~Instance(){if(data&&data->DecRef()==0)delete data;}
    } raw;
    using Get=Instance*(*)(RE::Actor*,Instance*,std::uint32_t);
    reinterpret_cast<Get>(REL::Module::get().base()+0xE50DA0)(RE::PlayerCharacter::GetSingleton(),&raw,0);
    if(!raw.object||raw.object->formID!=weapon||raw.object->formType!=RE::ENUM_FORM_ID::kWEAP)return 0;
    const auto* bytes=raw.data?reinterpret_cast<const std::uint8_t*>(raw.data)+0x130:reinterpret_cast<const std::uint8_t*>(raw.object)+0x2C8;
    std::uint16_t value{};std::memcpy(&value,bytes,sizeof(value));
    return value;
}
std::uint32_t NativeReload::capacity() const noexcept {return scene_?scene_->capacity:0;}
bool NativeReload::bindMagazine(const MagazineProfile& p,Mechanism mechanism,OwnerToken owner,const weaponparts::Api& api,
    std::uint32_t weapon,std::uint64_t generation,std::span<const weaponparts::Source> sources) {
    clear();if(!ready_||!equipped(weapon))return false;
    scene_=std::make_unique<Scene>();
    auto& s=*scene_;
    const auto reject=[&](const char* stage){spdlog::warn("Magazine scene binding failed: {}",stage);clear();return false;};
    auto* handler=RE::TESDataHandler::GetSingleton();
    if(!handler)return reject("native form lookup unavailable");
    s.weaponForm=weapon;s.weaponGeneration=generation;
    // The game's own weapon decides the capacity (owner, 2026-10-08); the
    // published value only covers an unreadable instance.
    if(const auto live=liveCapacity(weapon);live>0&&live<=65535){
        // A manual bolt loads its whole fixed magazine with the chamber open.
        // Only a tube reserves the chamber slot and allows a later top-up.
        s.capacity=p.unitLoading&&!chamberlessFeed(mechanism)&&(mechanism!=Mechanism::ManualBolt||p.tubeFeed)?std::max(1u,live-1):live;
        if(s.capacity!=p.capacity)spdlog::info("Feed capacity from the live weapon: {} (pack {})",s.capacity,p.capacity);
    }else s.capacity=p.capacity;s.fullForm=loadedFormID<RE::TESForm>(*handler,p.fullForm);
    s.emptyForm=loadedFormID<RE::TESForm>(*handler,p.emptyForm);s.profile=&p;s.sharedBody=p.sharedBody;
    const auto matches=[](RE::TESObjectMISC* object,const std::string& model){
        return object&&(model.empty()||modelPathMatches(model,object->model.c_str()));
    };
    for(const auto formId:{s.fullForm,s.emptyForm}) {
        auto* form=RE::TESForm::GetFormByID(formId);
        const bool full=formId==s.fullForm;
        if(!form||!matches(form->As<RE::TESObjectMISC>(),full?p.expectedFullModel:p.expectedEmptyModel))return reject("physical magazine record is missing or differs from its generated binding");
    }
    auto* player=RE::PlayerCharacter::GetSingleton();
    auto* root=findWeapon(player->firstPerson3D.get());
    auto* world=player->loadedData&&player->loadedData->data3D?player->loadedData->data3D->IsNode():nullptr;
    const auto rootKey=resolveSource("Weapon",weapon,generation,sources);
    const auto fullKey=resolveSource(p.fullPath,weapon,generation,sources);
    const auto emptyKey=p.sharedBody?fullKey:resolveSource(p.emptyPath,weapon,generation,sources);
    if(!root||!world)return reject("native first-person/world root unavailable or ambiguous");
    if(!rootKey||!fullKey||!emptyKey)return reject("native magazine source keys unavailable or ambiguous");
    s.parts=&api;s.partOwner=owner;s.rootKey=rootKey;
    auto* full=sourceNode(root,owner,api,generation,fullKey,rootKey);
    auto* empty=sourceNode(root,owner,api,generation,emptyKey,rootKey);
    if(!full||!empty||!full->IsNode()||!empty->IsNode()||!full->name.c_str()||!empty->name.c_str()||sourceLeaf(p.fullPath)!=full->name.c_str()||sourceLeaf(p.emptyPath)!=empty->name.c_str())return reject("catalog child path does not match native magazine scene");
    if(p.hasPayloadSelector()) {
        std::array<RE::NiAVObject*,256> nodes{};nodes[0]=full;std::size_t count=1;
        for(std::size_t i=0;i<count;++i) {
            auto* current=nodes[i];
            if(current->name.c_str()&&p.isPayload(current->name.c_str())) {
                if(s.payloadCount==s.payloadNodes.size())return reject("too many magazine cartridge nodes");
                s.payloadNodes[s.payloadCount]=current;s.payloadCulled[s.payloadCount++]=current->GetAppCulled();
            }
            if(auto* parent=current->IsNode())for(const auto& child:parent->children)if(child) {
                if(count==nodes.size())return reject("magazine hierarchy exceeds cartridge bound");nodes[count++]=child.get();
            }
        }
    }
    // Exact catalog ancestry, not a guessed name-based sibling search.
    s.weaponRoot.reset(root);s.worldRoot.reset(world);s.full.reset(full);s.empty.reset(empty);
    s.fullCulled=full->GetAppCulled();s.emptyCulled=empty->GetAppCulled();
    for(const auto& chamber:p.chambers) {
        const auto key=resolveSource(chamber.path,weapon,generation,sources);
        auto* node=key?sourceNode(root,owner,api,generation,key,rootKey):nullptr;
        if(!node||s.chamberCount==s.chamberNodes.size())return reject("physical chamber source is missing or ambiguous");
        s.chamberNodes[s.chamberCount].reset(node);s.chamberCulled[s.chamberCount++]=node->GetAppCulled();
    }
    for(bool fullBody:{true,false})for(const auto& path:fullBody?p.excludedFullPieces:p.excludedEmptyPieces) {
        bool absent{};auto* node=magazinePiece(fullBody?full:empty,path,&absent);
        if(absent)continue;
        if(!node)return reject("excluded magazine piece is ambiguous or not a rigid surface");
        if(std::find(s.excludedNodes.begin(),s.excludedNodes.begin()+s.excludedCount,node)!=s.excludedNodes.begin()+s.excludedCount)continue;
        if(s.excludedCount==s.excludedNodes.size())return reject("too many excluded magazine pieces");
        s.excludedNodes[s.excludedCount]=node;s.excludedCulled[s.excludedCount++]=node->GetAppCulled();
    }
    for(const auto& path:p.parkedMagazinePaths) {
        if(std::any_of(p.chambers.begin(),p.chambers.end(),[&](const auto& chamber){return chamber.path==path;}))continue;
        bool absent{};const auto key=resolveSource(path,weapon,generation,sources,&absent);
        auto* parked=key?sourceNode(root,owner,api,generation,key,rootKey):nullptr;
        if(!absent) {
            if(!parked||parked==full||parked==empty)return reject("native spare magazine is unresolved or aliases the physical body");
            if(s.parkedCount==s.parked.size())return reject("spare branches exceed the collision source capacity");
            s.parked[s.parkedCount].reset(parked);s.parkedCulled[s.parkedCount++]=parked->GetAppCulled();
        }
    }
    spdlog::info("Magazine native admission: source={} emptySource={} cloning",fullKey,emptyKey);
    RE::NiCloningProcess process{};process.copyType=RE::NiCloningProcess::CopyType::kCopyExact;process.scale={1,1,1};
    using Clone=RE::NiObject*(*)(RE::NiObject*,RE::NiCloningProcess*);
    RE::NiPointer<RE::NiObject> cloned{reinterpret_cast<Clone>(REL::Module::get().base()+0x1C13FF0)(full,&process)};
    auto* node=cloned?cloned->IsNode():nullptr;
    if(!node||node==full||node->parent)return reject("engine did not produce an independent detached magazine clone");
    s.clone.reset(node);s.cloneNodes.push_back(node);
    for(std::size_t i=0;i<s.cloneNodes.size();++i) {
        auto* current=s.cloneNodes[i];
        if(auto* geometry=current->IsTriShape();geometry&&geometry->skinInstance)return reject("magazine contains unsupported skinned geometry");
        if(auto* parent=current->IsNode())for(const auto& child:parent->children) {
            if(!child)continue;
            if(child->parent!=parent||std::find(s.cloneNodes.begin(),s.cloneNodes.end(),child.get())!=s.cloneNodes.end())return reject("magazine clone hierarchy has repeated nodes or incorrect parents");
            s.cloneNodes.push_back(child.get());
        }
    }
    // This clone is the short, socket-constrained extraction presentation.
    // At the exported clearance point an engine reference owns all subsequent
    // motion and collision. Held magazines never use this visual clone.
    for(std::size_t i=0;i<s.cloneNodes.size();++i){s.cloneNodes[i]->collisionObject.reset();s.cloneNodes[i]->controllers.reset();}
    for(const auto& part:p.parts) {
        bool absent{};auto* match=magazinePart<RE::NiAVObject>(s.clone.get(),part,&absent);
        if(absent)continue; // Replacement meshes and alternate carriers keep their native local pose.
        if(!match){spdlog::warn("Invalid magazine clone part '{}' path '{}' for magazine {:06X}",part.name,part.path,p.record.localId);return reject("authored magazine part is ambiguous or has invalid parents in clone");}
        match->world=copy(part.weaponLocal); // temporary authored coordinate frame
        if(p.sharedBody&&!p.hasPayloadSelector())setCull(match,false); // Restore the exported loaded presentation, not a post-shot cull.
    }
    // Topological traversal: animation tracks supply absolute weapon poses;
    // unanimated helpers retain the cloned local transform.
    for(std::size_t i=0;i<s.cloneNodes.size();++i) {
        auto* current=s.cloneNodes[i];
        const auto found=std::find_if(p.parts.begin(),p.parts.end(),[&](const auto& part){return magazinePart<RE::NiAVObject>(s.clone.get(),part)==current;});
        if(current==s.clone.get()){current->world=copy(p.seat);current->local=copy(transform(Pose{}));}
        else if(found!=p.parts.end())current->local=copy(compose(inverse(copy(current->parent->world)),found->weaponLocal));
        else current->world=copy(compose(copy(current->parent->world),copy(current->local)));
    }
    s.clone->name=RE::BSFixedString("DIAMOND_LeftMagazine");
    RE::NiCloningProcess emptyProcess{};emptyProcess.copyType=RE::NiCloningProcess::CopyType::kCopyExact;emptyProcess.scale={1,1,1};
    // The drum has no separate empty mesh branch. Clone the normalized full
    // presentation and hide its feed children, matching the maker's shared-body
    // rule. Its unanimated body helper remains visible and keeps its origin.
    RE::NiObject* emptySource=p.sharedBody?s.clone.get():empty;
    RE::NiPointer<RE::NiObject> emptyCopy{reinterpret_cast<Clone>(REL::Module::get().base()+0x1C13FF0)(emptySource,&emptyProcess)};
    auto* emptyNode=emptyCopy?emptyCopy->IsNode():nullptr;
    if(!emptyNode||emptyNode==emptySource||emptyNode->parent)return reject("empty extraction clone failed");
    s.emptyClone.reset(emptyNode);const auto emptyStart=s.cloneNodes.size();s.cloneNodes.push_back(emptyNode);
    for(std::size_t i=emptyStart;i<s.cloneNodes.size();++i) {
        auto* current=s.cloneNodes[i];current->collisionObject.reset();current->controllers.reset();
        if(p.sharedBody&&current!=emptyNode&&current->name.c_str()) {
            const std::string_view name=current->name.c_str();
            const bool cartridge=p.hasPayloadSelector()?p.isPayload(name):std::any_of(p.parts.begin(),p.parts.end(),[&](const auto& part){return part.name!=sourceLeaf(p.fullPath)&&part.name==name;});
            if(cartridge)setCull(current,true);
        }
        if(auto* shape=current->IsTriShape();shape&&shape->skinInstance)return reject("empty extraction clone is skinned");
        if(auto* parent=current->IsNode())for(const auto& child:parent->children)if(child) {
            if(child->parent!=parent||std::find(s.cloneNodes.begin(),s.cloneNodes.end(),child.get())!=s.cloneNodes.end())return reject("empty extraction hierarchy has repeated nodes or incorrect parents");
            s.cloneNodes.push_back(child.get());
        }
    }
    // M1A's empty follower is a distinct sampled pose, not a hidden body.
    s.emptyClone->world=copy(p.seat);
    for(std::size_t i=emptyStart+1;i<s.cloneNodes.size();++i) {
        auto* current=s.cloneNodes[i];
        const auto found=std::find_if(p.emptyParts.begin(),p.emptyParts.end(),[&](const auto& part){return magazinePart<RE::NiAVObject>(s.emptyClone.get(),part)==current;});
        if(found!=p.emptyParts.end()) {current->world=copy(found->weaponLocal);current->local=copy(compose(inverse(copy(current->parent->world)),found->weaponLocal));}
        else current->world=copy(compose(copy(current->parent->world),copy(current->local)));
    }
    spdlog::info("Magazine native clone prepared: nodes={} parts={}; initializing VR visibility",s.cloneNodes.size(),p.parts.size());
    for(bool fullBody:{true,false})for(const auto& path:fullBody?p.excludedFullPieces:p.excludedEmptyPieces) {
        bool absent{};auto* piece=magazinePiece(fullBody?s.clone.get():s.emptyClone.get(),path,&absent);
        if(absent)continue;
        if(!piece)return reject("excluded magazine piece is ambiguous or invalid in extraction clone");
        setCull(piece,true);
    }
    setCull(s.clone.get(),true);
    setCull(s.emptyClone.get(),true);
    spdlog::info("Magazine native admission complete: VR visibility initialized");
    return true;
}
bool NativeReload::startDrop(std::uint32_t rounds) noexcept {
    auto* pending=scene_&&ammo_?ammo_->find(scene_->ammoKey):nullptr;
    auto* player=RE::PlayerCharacter::GetSingleton();auto* cell=player?player->GetParentCell():nullptr;
    if(!pending||!cell||scene_->dropping||pending->pendingRoundsPlusOne||rounds>scene_->capacity)return false;
    pending->dropWorld=compose(copy(scene_->weaponRoot->world),magazineRailPose(*scene_->profile,scene_->profile->travel));
    if(!validTransform(pending->dropWorld))return false;
    pending->dropCell=cell->GetFormID();pending->pendingRoundsPlusOne=rounds+1;
    scene_->dropping=true;scene_->dropFull=rounds>0;scene_->dropRounds=rounds;scene_->dropElapsed=0;scene_->dropReference=0;scene_->dropLoadWait=0;
    scene_->retainedDrop=false;scene_->dropDistance=scene_->dropStartDistance=0;return true;
}
bool NativeReload::retainDrop(float distance,bool held) noexcept {
    if(!scene_||!std::isfinite(distance)||distance<0)return false;
    auto& s=*scene_;
    if(!s.dropping)return s.dropReference!=0;
    if(held){s.retainedDrop=true;s.dropDistance=distance;}
    else if(s.retainedDrop){s.retainedDrop=false;s.dropStartDistance=s.dropDistance;s.dropElapsed=0;}
    return true;
}
std::uint32_t NativeReload::extractedReference() const noexcept {return scene_?scene_->dropReference:0;}
bool NativeReload::dropping() const noexcept {return scene_&&scene_->dropping;}
bool NativeReload::returnChamberSurplus(std::uint32_t count) const noexcept {
    const auto* state=scene_&&ammo_?ammo_->find(scene_->ammoKey):nullptr;
    return state&&state->ammoForm&&reserve::give(state->ammoForm,count);
}
bool NativeReload::hasReserve() const noexcept {
    const auto* state=scene_&&ammo_?ammo_->find(scene_->ammoKey):nullptr;
    return state&&state->ammoForm&&reserve::count(state->ammoForm)>0;
}
std::uint32_t NativeReload::spawnMagazine(const Transform& world) noexcept {
    auto* state=scene_&&ammo_?ammo_->find(scene_->ammoKey):nullptr;
    if(!state||!state->ammoForm)return 0;
    const auto capacity=scene_->profile->unitLoading?1u:scene_->capacity;
    const auto amount=std::min(capacity,reserve::count(state->ammoForm));
    if(!amount)return 0;
    if(!reserve::take(state->ammoForm,amount)){ammo_->available=false;return 0;}
    const auto id=spawnCounted(ammo_,scene_->fullForm,scene_->emptyForm,capacity,amount,world,0,state->ammoForm);
    if(!id&&!reserve::give(state->ammoForm,amount))ammo_->available=false;
    if(id)spdlog::info("Pouch reserve drawn ref={:08X} ammo={:08X} rounds={} remaining={}",id,state->ammoForm,amount,reserve::count(state->ammoForm));
    return id;
}
bool NativeReload::magazinePose(std::uint32_t id,Transform& world) const noexcept {
    std::uint32_t full{},empty{};if(!compatibleObjectForms(id,full,empty))return false;auto* ref=magazineRef(id,full,empty);
    auto* node=ref?ref->Get3D():nullptr;if(!node)return false;
    world=copy(node->world);return validTransform(world);
}
bool NativeReload::consumeMagazine(std::uint32_t id) noexcept {
    std::uint32_t full{},empty{};if(!compatibleObjectForms(id,full,empty))return false;auto* ref=magazineRef(id,full,empty);if(!ref)return false;
    // Caller has received ROCK's exact-reference force-release completion.
    // Match regular ROCK LooseGrenadeRuntime's established retirement path.
    if(!ammo_||!ammo_->remove(id))return false;
    RE::NiPointer<RE::TESObjectREFR> retained{ref};ref->Disable();ref->SetWantsDelete(true);return true;
}
bool NativeReload::expireEmptyMagazine(MagazineAmmo& ammo,std::uint32_t id) noexcept {
    const auto* value=ammo.find(id);if(!ammo.available||!value||value->rounds)return false;
    auto* ref=magazineRef(id,value->fullForm,value->emptyForm);
    // Never delete stored/unloaded references. Retry when their loose world
    // representation is available; no transient engine pointer is retained.
    if(!ref||!ref->GetParentCell()||!ref->Get3D())return false;
    RE::NiPointer<RE::TESObjectREFR> retained{ref};
    ref->Disable();ref->SetWantsDelete(true);ammo.remove(id);return true;
}
void NativeReload::showChambers(const ChamberFeed& chambers) noexcept {
    if(!scene_||chambers.count()!=scene_->chamberCount)return;
    for(unsigned i=0;i<chambers.count();++i){auto* node=scene_->chamberNodes[i].get();const bool hidden=chambers.at(i)==ChamberFeed::Content::Empty;if(node->GetAppCulled()!=hidden)setCull(node,hidden);}
}
void NativeReload::payload(bool loaded) noexcept {
    if(!scene_)return;auto& s=*scene_;
    for(std::size_t i=0;i<s.payloadCount;++i)setCull(s.payloadNodes[i],!loaded||s.payloadCulled[i]);
}
bool NativeReload::present(const Transform& world,bool absent,float delta) noexcept {
    if(!scene_)return false;
    auto& s=*scene_;
    const auto reject=[&](const char* reason){
        spdlog::warn("Magazine native presentation rejected: {} weapon={:08X} retained={} distance={:.3f} dropping={} ref={:08X} weaponScale={:.6f}",reason,s.weaponForm,s.retainedDrop,s.dropDistance,s.dropping,s.dropReference,world.scale);
        return false;
    };
    auto* player=RE::PlayerCharacter::GetSingleton();
    if(!s.clone||!s.full||!s.empty||!player||!player->loadedData||player->loadedData->data3D.get()!=s.worldRoot.get())return reject("player/retained scene roots changed");
    if(!s.chamberCount&&absent){setCull(s.full.get(),true);if(!s.sharedBody)setCull(s.empty.get(),true);s.hidden=true;}
    else if(s.hidden){setCull(s.full.get(),s.fullCulled);if(!s.sharedBody)setCull(s.empty.get(),s.emptyCulled);s.hidden=false;}
    for(std::size_t i=0;i<s.parkedCount;++i)setCull(s.parked[i].get(),true);
    for(std::size_t i=0;i<s.excludedCount;++i)setCull(s.excludedNodes[i],true);
    if(!s.dropping){setCull(s.clone.get(),true);setCull(s.emptyClone.get(),true);return true;}
    const auto parent=copy(s.worldRoot->world);
    if(!validTransform(world)||!validTransform(parent)||!std::isfinite(delta)||delta<0)return reject("invalid weapon/root transform or frame delta");
    // Constrain only the first tenth of extraction, at the existing drop speed.
    // Insertion retains its complete rail; gravity or the held object takes over.
    constexpr float extractionSpeed=2.f;
    const auto& p=*s.profile;
    if(!s.retainedDrop){
        s.dropElapsed=std::min(p.dropSeconds*.1f,s.dropElapsed+delta*extractionSpeed);
        const float t=s.dropElapsed/(p.dropSeconds*.1f);
        s.dropDistance=s.dropStartDistance+(std::max(p.travel*.1f,s.dropStartDistance)-s.dropStartDistance)*t*t*(3-2*t);
    }
    const float distance=s.dropDistance;
    const auto local=magazineRailPose(p,distance);
    const auto dropWorld=compose(world,local);
    auto* pending=ammo_?ammo_->find(s.ammoKey):nullptr;if(!pending)return reject("installed ammunition record unavailable");
    if(pending->pendingRoundsPlusOne)pending->dropWorld=compose(world,magazineRailPose(p,p.travel*.1f));
    auto* visual=s.dropFull?s.clone.get():s.emptyClone.get();
    if(!visual->parent)s.worldRoot->AttachChild(visual,true);
    if(visual->parent!=s.worldRoot.get())return reject("extraction clone parent changed");
    visual->local=copy(compose(inverse(parent),dropWorld));setCull(visual,false);
    for(std::size_t i=0;i<s.cloneNodes.size();++i)s.cloneNodes[i]->UpdateWorldData(nullptr);
    if(s.retainedDrop?distance>=p.travel*.1f:s.dropElapsed>=p.dropSeconds*.1f) {
        if(!s.dropReference) {
            s.dropReference=spawnCounted(ammo_,s.fullForm,s.emptyForm,s.capacity,s.dropRounds,dropWorld,0,pending->ammoForm);
            if(!s.dropReference){
                spdlog::warn("Magazine spawn rejected: full={:08X} empty={:08X} rounds={}/{} ledgerReady={} entries={} poseValid={} scale={:.6f} position=({:.3f},{:.3f},{:.3f})",s.fullForm,s.emptyForm,s.dropRounds,p.capacity,ammo_&&ammo_->available,ammo_?ammo_->world().size():0,validTransform(dropWorld),dropWorld.scale,dropWorld.translate[0],dropWorld.translate[1],dropWorld.translate[2]);
                return reject("counted loose-reference creation failed");
            }
            if(ejectionApi_) {
                collision::EjectionClearanceRequest request;request.reference=ejectionKey_;
                request.reference.referenceFormId=s.dropReference;
                if(auto* ref=RE::TESForm::GetFormByID<RE::TESObjectREFR>(s.dropReference))request.reference.referenceNativeHandle=ref->GetHandle().native_handle();
                request.weaponGenerationKey=s.weaponGeneration;request.weaponSlot=0;request.weaponFormId=s.weaponForm;request.expectedBase=s.dropRounds?s.fullForm:s.emptyForm;
                request.flags=static_cast<std::uint32_t>(collision::EjectionClearanceFlag::IncludeHands);
                const auto status=ejectionApi_->requestEjectionClearance(ejectionOwner_,&request);
                if(status!=Status::Ok&&status!=Status::RequestQueued)spdlog::warn("Magazine ejection contact lease rejected ref={:08X} status={}",s.dropReference,static_cast<unsigned>(status));
            }
            if(!s.retainedDrop) {
                // The guide is weapon-local; rotate its launch direction into
                // the current world frame, with no translation component.
                // Ordinary drops need the same delayed dynamic-body handoff:
                // a newly spawned overlapping body can receive a contact kick
                // before the ejection-contact lease becomes active. Initialize
                // its motion once after creation, even with no authored impulse.
                // Never overwrite a retained hand's release/throw velocity.
                Point velocity{};
                for(int c=0;c<3;++c)for(int r=0;r<3;++r)velocity[c]+=world.rotate[r*3+c]*p.outward[r]*p.ejectionSpeed;
                if(!native_casing::launchReference(s.dropReference,velocity,{0,0,p.ejectionSpeed>0?6.f:0.f}))
                    spdlog::warn("Magazine release motion unavailable: ref={:08X}; recoverable magazine retained",s.dropReference);
                else spdlog::info("Magazine release motion queued: ref={:08X} speed={} direction=({:.3f},{:.3f},{:.3f})",s.dropReference,p.ejectionSpeed,p.outward[0],p.outward[1],p.outward[2]);
            }
            pending->pendingRoundsPlusOne=0;pending->dropCell=0;
            spdlog::info("Reload: magazine cleared socket; dynamic reference={:08X} rounds={}/{}",s.dropReference,s.dropRounds,s.capacity);
        }
        Transform actual;
        if(magazinePose(s.dropReference,actual)){setCull(visual,true);s.dropping=false;}
        else {
            s.dropLoadWait+=delta;
            if(s.dropLoadWait>1.5f){spdlog::warn("Dropped magazine 3D unavailable ref={:08X}",s.dropReference);return false;}
        }
    }
    return true;
}
void NativeReload::clear() noexcept {
    reserve::clear();
    sound_.clear();
    if(!scene_)return;
    auto& s=*scene_;
    // A dropped item's outgoing model can still be ROCK's transition visual.
    // Its ledger key has moved already; restoring defaults here would refill
    // that retained model before the loose replacement takes over.
    const bool retainItemPose=ammo_&&s.ammoKey.valid()&&!ammo_->find(s.ammoKey);
    if(!retainItemPose) {
    for(std::size_t i=0;i<s.payloadCount;++i)setCull(s.payloadNodes[i],s.payloadCulled[i]);
    for(std::size_t i=0;i<s.excludedCount;++i)setCull(s.excludedNodes[i],s.excludedCulled[i]);
    for(std::size_t i=0;i<s.parkedCount;++i)setCull(s.parked[i].get(),s.parkedCulled[i]);
    for(std::size_t i=0;i<s.chamberCount;++i)setCull(s.chamberNodes[i].get(),s.chamberCulled[i]);
    if(s.hidden){if(s.full)setCull(s.full.get(),s.fullCulled);if(s.empty&&!s.sharedBody)setCull(s.empty.get(),s.emptyCulled);}
    }
    if(s.clone&&s.worldRoot&&s.clone->parent==s.worldRoot.get()){RE::NiPointer<RE::NiAVObject> detached;s.worldRoot->DetachChild(s.clone.get(),detached);}
    if(s.emptyClone&&s.worldRoot&&s.emptyClone->parent==s.worldRoot.get()){RE::NiPointer<RE::NiAVObject> detached;s.worldRoot->DetachChild(s.emptyClone.get(),detached);}
    scene_.reset();
}
float NativeReload::extractionProgress() const noexcept {
    if(!scene_||!scene_->profile||scene_->profile->dropSeconds<=0)return 0;
    return std::clamp(scene_->dropDistance/(scene_->profile->travel*.1f),0.f,1.f);
}
std::uint32_t NativeReload::soundForm(const FormKey& key) const noexcept {
    auto* data=RE::TESDataHandler::GetSingleton();
    const auto id=data?loadedFormID<RE::TESForm>(*data,key):0;
    auto* form=id?RE::TESForm::GetFormByID(id):nullptr;
    return form&&form->formType==RE::ENUM_FORM_ID::kSNDR?form->formID:0;
}
bool NativeReload::playSound(std::uint32_t descriptor,float gain) noexcept {
    auto* player=RE::PlayerCharacter::GetSingleton();
    if(!scene_||!player||!player->loadedData||player->loadedData->data3D.get()!=scene_->worldRoot.get())return false;
    return sound_.play(descriptor,scene_->weaponRoot.get(),gain);
}
}
