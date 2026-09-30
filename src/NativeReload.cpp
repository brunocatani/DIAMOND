#include "PCH.h"
#include "NativeReload.h"
#include "Admission.h"
#include <RE/NetImmerse/NiCloningProcess.h>
#include <Windows.h>
#include <algorithm>
#include <cstring>
#include <spdlog/spdlog.h>

namespace diamond {
struct NativeReload::Scene {
    RE::NiPointer<RE::NiNode> weaponRoot,worldRoot,clone;
    RE::NiPointer<RE::NiAVObject> full,empty;
    std::array<RE::NiAVObject*,128> cloneNodes{}; // borrowed from owned clone
    std::size_t cloneCount{};
    bool fullCulled{},emptyCulled{},hidden{};
};
NativeReload::NativeReload()=default;
NativeReload::~NativeReload()=default;
namespace {
using namespace rock::api;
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
RE::NiAVObject* sourceNode(RE::NiNode* root,OwnerToken owner,const weaponparts::ApiV1& api,std::uint64_t generation,std::uint64_t key,std::uint64_t rootKey) noexcept {
    std::array<std::uint32_t,64> indices{};std::size_t count=0;
    while(key!=rootKey) {
        std::uint64_t parent{};std::uint32_t child{};
        if(!key||count==indices.size()||api.querySourcePath(owner,generation,key,&parent,&child)!=Status::Ok||!parent)return nullptr;
        indices[count++]=child;key=parent;
    }
    RE::NiAVObject* object=root;
    while(count) {
        auto* node=object?object->IsNode():nullptr;const auto index=indices[--count];
        if(!node||index>=node->children.size())return nullptr;
        const auto slot=static_cast<decltype(node->children.size())>(index);
        if(!node->children[slot]||node->children[slot]->parent!=node)return nullptr;
        object=node->children[slot].get();
    }
    return object;
}
}
bool NativeReload::initialize() noexcept {
    // FO4VR 1.2.72: EC48C0 and EC4B90 both acquire weapon data via EE3310
    // and read/write +18. E4E3B0 calls both around its capacity/reserve clamp.
    // E50DA0 constructs the raw instance via E5F8B0. Toolkit's shell helper
    // and native FF41C1/FF41D9 use that same instance/equip-index contract.
    // ROCK patches 22 bytes at 330C80; check the intact body at +16, then
    // call the ENTRY so its casing-grace hook still runs.
    ready_=verified(0xEC48C0,std::to_array<std::uint8_t>({0x40,0x53,0x48,0x83,0xEC,0x20,0x4C,0x8D,0x44,0x24,0x48,0x33,0xDB}))&&
        verified(0xEC4B90,std::to_array<std::uint8_t>({0x40,0x53,0x48,0x83,0xEC,0x30,0x41,0x8B,0xD8,0x4C,0x8D,0x44,0x24,0x20}))&&
        verified(0xE50DA0,std::to_array<std::uint8_t>({0x40,0x53,0x48,0x83,0xEC,0x20,0x48,0x8B,0xDA,0xE8,0x02,0xEB,0,0}))&&
        verified(0x330C96,std::to_array<std::uint8_t>({0x48,0x8B,0x02,0x4C,0x8B,0xF1,0x48,0x85,0xC0,0x0F,0x84,0xB0,0x04,0,0}))&&
        verified(0x1C13FF0,std::to_array<std::uint8_t>({0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xEC,0x20,0x48,0x8B,0x01}))&&
        verified(0x1C23380,std::to_array<std::uint8_t>({0x0F,0xB6,0x81,0x08,0x01,0,0,0x24,0x01,0x3A,0xC2,0x74,0x5B,0x84,0xD2,0x74,0x0A}));
    spdlog::info("Physical reload native calls qualified={}",ready_);return ready_;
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
bool NativeReload::ejectShell(std::uint32_t weapon) const noexcept {
    if(!ready_||!equipped(weapon))return false;
    struct Instance {
        RE::TESForm* object{};RE::TBO_InstanceData* data{};
        ~Instance(){if(data&&data->DecRef()==0)delete data;}
    } raw;
    static_assert(sizeof(Instance)==0x10);
    using Get=Instance*(*)(RE::Actor*,Instance*,std::uint32_t);
    using Eject=void(*)(RE::TESObjectREFR*,const void*,std::uint32_t);
    auto* player=RE::PlayerCharacter::GetSingleton();
    reinterpret_cast<Get>(REL::Module::get().base()+0xE50DA0)(player,&raw,0);
    if(!raw.object||raw.object->formID!=weapon)return false;
    reinterpret_cast<Eject>(REL::Module::get().base()+0x330C80)(player,&raw,0);return true;
}
bool NativeReload::bindMagazine(const MagazineProfile& p,OwnerToken owner,const weaponparts::ApiV1& api,
    std::uint32_t weapon,std::uint64_t generation,std::span<const weaponparts::SourceV1> sources) {
    clear();if(!ready_||!equipped(weapon))return false;
    scene_=std::make_unique<Scene>();
    auto& [weaponRoot_,worldRoot_,clone_,full_,empty_,cloneNodes_,cloneCount_,fullCulled_,emptyCulled_,hidden_]=*scene_;
    const auto reject=[&](const char* stage){spdlog::warn("Magazine scene binding failed: {}",stage);clear();return false;};
    auto* player=RE::PlayerCharacter::GetSingleton();
    auto* root=findWeapon(player->firstPerson3D.get());
    auto* world=player->loadedData&&player->loadedData->data3D?player->loadedData->data3D->IsNode():nullptr;
    const auto rootKey=resolveSource("Weapon",weapon,generation,sources);
    const auto fullKey=resolveSource("Weapon/WeaponMagazine",weapon,generation,sources);
    const auto emptyKey=resolveSource("Weapon/WeaponExtra3",weapon,generation,sources);
    if(!root||!world)return reject("native first-person/world root unavailable or ambiguous");
    if(!rootKey||!fullKey||!emptyKey)return reject("native magazine source keys unavailable or ambiguous");
    auto* full=sourceNode(root,owner,api,generation,fullKey,rootKey);
    auto* empty=sourceNode(root,owner,api,generation,emptyKey,rootKey);
    if(!full||!empty||!full->IsNode()||!full->name.c_str()||!empty->name.c_str()||std::strcmp(full->name.c_str(),"WeaponMagazine")||std::strcmp(empty->name.c_str(),"WeaponExtra3"))return reject("catalog child path does not match native magazine scene");
    // Exact catalog ancestry, not a guessed name-based sibling search.
    weaponRoot_.reset(root);worldRoot_.reset(world);full_.reset(full);empty_.reset(empty);
    fullCulled_=full->GetAppCulled();emptyCulled_=empty->GetAppCulled();
    spdlog::info("Magazine native admission: source={} emptySource={} cloning",fullKey,emptyKey);
    RE::NiCloningProcess process{};process.copyType=RE::NiCloningProcess::CopyType::kCopyExact;process.scale={1,1,1};
    using Clone=RE::NiObject*(*)(RE::NiObject*,RE::NiCloningProcess*);
    RE::NiPointer<RE::NiObject> cloned{reinterpret_cast<Clone>(REL::Module::get().base()+0x1C13FF0)(full,&process)};
    auto* node=cloned?cloned->IsNode():nullptr;
    if(!node||node==full||node->parent)return reject("engine did not produce an independent detached magazine clone");
    clone_.reset(node);cloneNodes_[0]=node;cloneCount_=1;
    for(std::size_t i=0;i<cloneCount_;++i) {
        auto* current=cloneNodes_[i];
        if(auto* geometry=current->IsTriShape();geometry&&geometry->skinInstance)return reject("magazine contains unsupported skinned geometry");
        if(auto* parent=current->IsNode())for(const auto& child:parent->children) {
            if(!child)continue;
            if(cloneCount_==cloneNodes_.size()||child->parent!=parent)return reject("magazine clone hierarchy exceeds its bound or has incorrect parents");
            cloneNodes_[cloneCount_++]=child.get();
        }
    }
    // A detached visual has no collision/controller authority. Original
    // magazine nodes and their physics remain entirely owned by ROCK/native.
    for(std::size_t i=0;i<cloneCount_;++i){cloneNodes_[i]->collisionObject.reset();cloneNodes_[i]->controllers.reset();}
    for(const auto& part:p.parts) {
        RE::NiAVObject* match{};
        for(std::size_t i=0;i<cloneCount_;++i)if(cloneNodes_[i]->name.c_str()&&part.name==cloneNodes_[i]->name.c_str()) {
            if(match)return reject("authored magazine part name is ambiguous in clone");match=cloneNodes_[i];
        }
        if(!match)return reject("authored magazine part is absent in clone");
        match->world=copy(part.weaponLocal); // temporary authored coordinate frame
    }
    // Topological traversal: animation tracks supply absolute weapon poses;
    // unanimated helpers retain the cloned local transform.
    for(std::size_t i=0;i<cloneCount_;++i) {
        auto* current=cloneNodes_[i];
        const auto found=std::find_if(p.parts.begin(),p.parts.end(),[&](const auto& part){return current->name.c_str()&&part.name==current->name.c_str();});
        if(current==clone_.get()){current->world=copy(p.seat);current->local=copy(transform(Pose{}));}
        else if(found!=p.parts.end())current->local=copy(compose(inverse(copy(current->parent->world)),found->weaponLocal));
        else current->world=copy(compose(copy(current->parent->world),copy(current->local)));
    }
    clone_->name=RE::BSFixedString("DIAMOND_LeftMagazine");
    spdlog::info("Magazine native clone prepared: nodes={} parts={}; initializing VR visibility",cloneCount_,p.parts.size());
    setCull(clone_.get(),true);
    spdlog::info("Magazine native admission complete: VR visibility initialized");
    return true;
}
bool NativeReload::present(const Transform& world,bool absent,bool carried) noexcept {
    if(!scene_)return false;
    auto& [weaponRoot_,worldRoot_,clone_,full_,empty_,cloneNodes_,cloneCount_,fullCulled_,emptyCulled_,hidden_]=*scene_;
    auto* player=RE::PlayerCharacter::GetSingleton();
    if(!clone_||!full_||!empty_||!player||!player->loadedData||player->loadedData->data3D.get()!=worldRoot_.get())return false;
    if(absent){setCull(full_.get(),true);setCull(empty_.get(),true);hidden_=true;}
    else if(hidden_){setCull(full_.get(),fullCulled_);setCull(empty_.get(),emptyCulled_);hidden_=false;}
    if(!carried){setCull(clone_.get(),true);return true;}
    const auto parent=copy(worldRoot_->world);
    if(!validTransform(world)||!validTransform(parent))return false;
    if(!clone_->parent)worldRoot_->AttachChild(clone_.get(),true);
    if(clone_->parent!=worldRoot_.get())return false;
    clone_->local=copy(compose(inverse(parent),world));setCull(clone_.get(),false);
    for(std::size_t i=0;i<cloneCount_;++i)cloneNodes_[i]->UpdateWorldData(nullptr);
    return true;
}
void NativeReload::clear() noexcept {
    if(!scene_)return;
    auto& [weaponRoot_,worldRoot_,clone_,full_,empty_,cloneNodes_,cloneCount_,fullCulled_,emptyCulled_,hidden_]=*scene_;
    if(hidden_){if(full_)setCull(full_.get(),fullCulled_);if(empty_)setCull(empty_.get(),emptyCulled_);}
    if(clone_&&worldRoot_&&clone_->parent==worldRoot_.get()){RE::NiPointer<RE::NiAVObject> detached;worldRoot_->DetachChild(clone_.get(),detached);}
    scene_.reset();
}
}
