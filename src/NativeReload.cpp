#include "PCH.h"
#include "LoadedFormID.h"
#include "NativeReload.h"
#include "Admission.h"
#include "SourcePath.h"
#include <RE/NetImmerse/NiCloningProcess.h>
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cctype>
#include <spdlog/spdlog.h>

namespace diamond {
struct NativeReload::Scene {
    RE::NiPointer<RE::NiNode> weaponRoot,worldRoot,clone;
    RE::NiPointer<RE::NiNode> emptyClone;
    RE::NiPointer<RE::NiAVObject> full,empty;
    RE::NiPointer<RE::NiAVObject> parked;
    bool parkedCulled{};
    std::array<RE::NiAVObject*,128> cloneNodes{}; // borrowed from owned clone
    std::size_t cloneCount{};
    std::array<RE::NiAVObject*,128> payloadNodes{};
    std::array<bool,128> payloadCulled{};
    std::size_t payloadCount{};
    std::array<RE::NiAVObject*,256> excludedNodes{}; // borrowed from retained full/empty roots
    std::array<bool,256> excludedCulled{};
    std::size_t excludedCount{};
    bool fullCulled{},emptyCulled{},hidden{},sharedBody{};
    const MagazineProfile* profile{};
    std::uint32_t fullForm{},emptyForm{};
    std::uint32_t dropReference{};
    bool dropping{},dropFull{};
    float dropElapsed{},dropLoadWait{};
};
NativeReload::NativeReload()=default;
NativeReload::~NativeReload()=default;
namespace {
using namespace rock::api;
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
std::uint32_t spawn(std::uint32_t form,const Transform& world) noexcept {
    if(!validTransform(world)||std::abs(world.scale-1.f)>.001f)return 0;
    auto* handler=RE::TESDataHandler::GetSingleton();auto* player=RE::PlayerCharacter::GetSingleton();
    auto* cell=player?player->GetParentCell():nullptr;auto* base=RE::TESForm::GetFormByID(form);
    auto* object=base?base->As<RE::TESBoundObject>():nullptr;
    if(!handler||!cell||!object)return 0;
    RE::NEW_REFR_DATA data{};data.location={world.translate[0],world.translate[1],world.translate[2]};data.direction=referenceAngles(world);
    data.object=object;data.interior=cell->IsInterior()?cell:nullptr;data.world=cell->IsExterior()?cell->worldSpace:nullptr;
    data.clearStillLoadingFlag=true;data.initializeScripts=false;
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
RE::NiAVObject* magazinePiece(RE::NiAVObject* root,std::string_view path) noexcept {
    // The profile parser validates the root name. Cloning can rename that root;
    // every descendant component must still match uniquely in either tree.
    path.remove_prefix(path.find('/')+1);auto* object=root;unsigned depth=0;
    while(!path.empty()&&++depth<64) {
        const auto slash=path.find('/');const auto part=path.substr(0,slash);auto* parent=object?object->IsNode():nullptr;
        if(!parent||parent->children.size()>8192)return nullptr;object=nullptr;
        for(const auto& child:parent->children)if(child&&child->name.c_str()&&part==child->name.c_str()) {
            if(object||child->parent!=parent)return nullptr;object=child.get();
        }
        if(slash==std::string_view::npos)return object&&object->IsTriShape()?object:nullptr;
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
    auto& s=*scene_;
    const auto reject=[&](const char* stage){spdlog::warn("Magazine scene binding failed: {}",stage);clear();return false;};
    auto* handler=RE::TESDataHandler::GetSingleton();
    if(!handler)return reject("native form lookup unavailable");
    s.fullForm=loadedFormID<RE::TESForm>(*handler,p.fullForm);
    s.emptyForm=loadedFormID<RE::TESForm>(*handler,p.emptyForm);s.profile=&p;s.sharedBody=p.sharedBody;
    const auto matches=[](RE::TESObjectMISC* object,const std::string& model,const std::string& name){
        return object&&(model.empty()||modelPathMatches(model,object->model.c_str()))&&(name.empty()||name==object->fullName.c_str());
    };
    for(const auto formId:{s.fullForm,s.emptyForm}) {
        auto* form=RE::TESForm::GetFormByID(formId);
        const bool full=formId==s.fullForm;
        if(!form||!matches(form->As<RE::TESObjectMISC>(),full?p.expectedFullModel:p.expectedEmptyModel,full?p.expectedFullName:p.expectedEmptyName))return reject("physical magazine record is missing or differs from its generated binding");
    }
    auto* player=RE::PlayerCharacter::GetSingleton();
    auto* root=findWeapon(player->firstPerson3D.get());
    auto* world=player->loadedData&&player->loadedData->data3D?player->loadedData->data3D->IsNode():nullptr;
    const auto rootKey=resolveSource("Weapon",weapon,generation,sources);
    const auto fullKey=resolveSource(p.fullPath,weapon,generation,sources);
    const auto emptyKey=p.sharedBody?fullKey:resolveSource(p.emptyPath,weapon,generation,sources);
    if(!root||!world)return reject("native first-person/world root unavailable or ambiguous");
    if(!rootKey||!fullKey||!emptyKey)return reject("native magazine source keys unavailable or ambiguous");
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
    for(bool fullBody:{true,false})for(const auto& path:fullBody?p.excludedFullPieces:p.excludedEmptyPieces) {
        auto* node=magazinePiece(fullBody?full:empty,path);if(!node)return reject("excluded magazine piece is absent, ambiguous or not a rigid surface");
        if(std::find(s.excludedNodes.begin(),s.excludedNodes.begin()+s.excludedCount,node)!=s.excludedNodes.begin()+s.excludedCount)continue;
        if(s.excludedCount==s.excludedNodes.size())return reject("too many excluded magazine pieces");
        s.excludedNodes[s.excludedCount]=node;s.excludedCulled[s.excludedCount++]=node->GetAppCulled();
    }
    if(!p.parkedMagazinePath.empty()) {
        const auto key=resolveSource(p.parkedMagazinePath,weapon,generation,sources);
        auto* parked=key?sourceNode(root,owner,api,generation,key,rootKey):nullptr;
        if(!parked||parked==full||parked==empty)return reject("native spare magazine is missing or aliases the physical body");
        s.parked.reset(parked);s.parkedCulled=parked->GetAppCulled();
    }
    spdlog::info("Magazine native admission: source={} emptySource={} cloning",fullKey,emptyKey);
    RE::NiCloningProcess process{};process.copyType=RE::NiCloningProcess::CopyType::kCopyExact;process.scale={1,1,1};
    using Clone=RE::NiObject*(*)(RE::NiObject*,RE::NiCloningProcess*);
    RE::NiPointer<RE::NiObject> cloned{reinterpret_cast<Clone>(REL::Module::get().base()+0x1C13FF0)(full,&process)};
    auto* node=cloned?cloned->IsNode():nullptr;
    if(!node||node==full||node->parent)return reject("engine did not produce an independent detached magazine clone");
    s.clone.reset(node);s.cloneNodes[0]=node;s.cloneCount=1;
    for(std::size_t i=0;i<s.cloneCount;++i) {
        auto* current=s.cloneNodes[i];
        if(auto* geometry=current->IsTriShape();geometry&&geometry->skinInstance)return reject("magazine contains unsupported skinned geometry");
        if(auto* parent=current->IsNode())for(const auto& child:parent->children) {
            if(!child)continue;
            if(s.cloneCount==s.cloneNodes.size()||child->parent!=parent)return reject("magazine clone hierarchy exceeds its bound or has incorrect parents");
            s.cloneNodes[s.cloneCount++]=child.get();
        }
    }
    // This clone is the short, socket-constrained extraction presentation.
    // At the exported clearance point an engine reference owns all subsequent
    // motion and collision. Held magazines never use this visual clone.
    for(std::size_t i=0;i<s.cloneCount;++i){s.cloneNodes[i]->collisionObject.reset();s.cloneNodes[i]->controllers.reset();}
    for(const auto& part:p.parts) {
        RE::NiAVObject* match{};
        for(std::size_t i=0;i<s.cloneCount;++i)if(s.cloneNodes[i]->name.c_str()&&part.name==s.cloneNodes[i]->name.c_str()) {
            if(match)return reject("authored magazine part name is ambiguous in clone");match=s.cloneNodes[i];
        }
        if(!match){spdlog::warn("Missing magazine clone part '{}' for magazine {:06X} model '{}'",part.name,p.record.localId,p.model);return reject("authored magazine part is absent in clone");}
        match->world=copy(part.weaponLocal); // temporary authored coordinate frame
        if(p.sharedBody&&!p.hasPayloadSelector())setCull(match,false); // Restore the exported loaded presentation, not a post-shot cull.
    }
    // Topological traversal: animation tracks supply absolute weapon poses;
    // unanimated helpers retain the cloned local transform.
    for(std::size_t i=0;i<s.cloneCount;++i) {
        auto* current=s.cloneNodes[i];
        const auto found=std::find_if(p.parts.begin(),p.parts.end(),[&](const auto& part){return current->name.c_str()&&part.name==current->name.c_str();});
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
    if(!emptyNode||emptyNode==emptySource||emptyNode->parent||s.cloneCount==s.cloneNodes.size())return reject("empty extraction clone failed");
    s.emptyClone.reset(emptyNode);const auto emptyStart=s.cloneCount;s.cloneNodes[s.cloneCount++]=emptyNode;
    for(std::size_t i=emptyStart;i<s.cloneCount;++i) {
        auto* current=s.cloneNodes[i];current->collisionObject.reset();current->controllers.reset();
        if(p.sharedBody&&current!=emptyNode&&current->name.c_str()) {
            const std::string_view name=current->name.c_str();
            const bool cartridge=p.hasPayloadSelector()?p.isPayload(name):std::any_of(p.parts.begin(),p.parts.end(),[&](const auto& part){return part.name!=sourceLeaf(p.fullPath)&&part.name==name;});
            if(cartridge)setCull(current,true);
        }
        if(auto* shape=current->IsTriShape();shape&&shape->skinInstance)return reject("empty extraction clone is skinned");
        if(auto* parent=current->IsNode())for(const auto& child:parent->children)if(child) {
            if(child->parent!=parent||s.cloneCount==s.cloneNodes.size())return reject("empty extraction hierarchy invalid");
            s.cloneNodes[s.cloneCount++]=child.get();
        }
    }
    // M1A's empty follower is a distinct sampled pose, not a hidden body.
    s.emptyClone->world=copy(p.seat);
    for(std::size_t i=emptyStart+1;i<s.cloneCount;++i) {
        auto* current=s.cloneNodes[i];
        const auto found=std::find_if(p.emptyParts.begin(),p.emptyParts.end(),[&](const auto& part){return current->name.c_str()&&part.name==current->name.c_str();});
        if(found!=p.emptyParts.end()) {current->world=copy(found->weaponLocal);current->local=copy(compose(inverse(copy(current->parent->world)),found->weaponLocal));}
        else current->world=copy(compose(copy(current->parent->world),copy(current->local)));
    }
    spdlog::info("Magazine native clone prepared: nodes={} parts={}; initializing VR visibility",s.cloneCount,p.parts.size());
    for(bool fullBody:{true,false})for(const auto& path:fullBody?p.excludedFullPieces:p.excludedEmptyPieces) {
        auto* node=magazinePiece(fullBody?s.clone.get():s.emptyClone.get(),path);if(!node)return reject("excluded magazine piece is missing from extraction clone");setCull(node,true);
    }
    setCull(s.clone.get(),true);
    setCull(s.emptyClone.get(),true);
    spdlog::info("Magazine native admission complete: VR visibility initialized");
    return true;
}
bool NativeReload::startDrop(bool full) noexcept {
    if(!scene_||scene_->dropping)return false;
    scene_->dropping=true;scene_->dropFull=full;scene_->dropElapsed=0;scene_->dropReference=0;scene_->dropLoadWait=0;return true;
}
bool NativeReload::dropping() const noexcept {return scene_&&scene_->dropping;}
std::uint32_t NativeReload::spawnMagazine(const Transform& world) noexcept {
    return scene_?spawn(scene_->fullForm,world):0;
}
bool NativeReload::magazinePose(std::uint32_t id,Transform& world) const noexcept {
    if(!scene_)return false;auto* ref=magazineRef(id,scene_->fullForm,scene_->emptyForm);
    auto* node=ref?ref->Get3D():nullptr;if(!node)return false;
    world=copy(node->world);return validTransform(world);
}
bool NativeReload::consumeMagazine(std::uint32_t id) noexcept {
    if(!scene_)return false;auto* ref=magazineRef(id,scene_->fullForm,scene_->emptyForm);if(!ref)return false;
    // Caller has received ROCK's exact-reference force-release completion.
    // Match regular ROCK LooseGrenadeRuntime's established retirement path.
    RE::NiPointer<RE::TESObjectREFR> retained{ref};ref->Disable();ref->SetWantsDelete(true);return true;
}
void NativeReload::payload(bool loaded) noexcept {
    if(!scene_)return;auto& s=*scene_;
    for(std::size_t i=0;i<s.payloadCount;++i)setCull(s.payloadNodes[i],!loaded||s.payloadCulled[i]);
}
bool NativeReload::present(const Transform& world,bool absent,float delta) noexcept {
    if(!scene_)return false;
    auto& s=*scene_;
    auto* player=RE::PlayerCharacter::GetSingleton();
    if(!s.clone||!s.full||!s.empty||!player||!player->loadedData||player->loadedData->data3D.get()!=s.worldRoot.get())return false;
    if(absent){setCull(s.full.get(),true);if(!s.sharedBody)setCull(s.empty.get(),true);s.hidden=true;}
    else if(s.hidden){setCull(s.full.get(),s.fullCulled);if(!s.sharedBody)setCull(s.empty.get(),s.emptyCulled);s.hidden=false;}
    if(s.parked)setCull(s.parked.get(),true);
    for(std::size_t i=0;i<s.excludedCount;++i)setCull(s.excludedNodes[i],true);
    if(!s.dropping){setCull(s.clone.get(),true);setCull(s.emptyClone.get(),true);return true;}
    const auto parent=copy(s.worldRoot->world);
    if(!validTransform(world)||!validTransform(parent)||!std::isfinite(delta)||delta<0)return false;
    // Play the authored clearance path at double speed; native gravity takes
    // over at the same physical exit point, with no change to the loose body.
    constexpr float extractionSpeed=2.f;
    const auto& p=*s.profile;s.dropElapsed=std::min(p.dropSeconds,s.dropElapsed+delta*extractionSpeed);
    const float t=s.dropElapsed/p.dropSeconds,distance=p.travel*t*t*(3-2*t);
    const auto local=magazineRailPose(p,distance);
    const auto dropWorld=compose(world,local);
    auto* visual=s.dropFull?s.clone.get():s.emptyClone.get();
    if(!visual->parent)s.worldRoot->AttachChild(visual,true);
    if(visual->parent!=s.worldRoot.get())return false;
    visual->local=copy(compose(inverse(parent),dropWorld));setCull(visual,false);
    for(std::size_t i=0;i<s.cloneCount;++i)s.cloneNodes[i]->UpdateWorldData(nullptr);
    if(s.dropElapsed>=p.dropSeconds) {
        if(!s.dropReference) {
            s.dropReference=spawn(s.dropFull?s.fullForm:s.emptyForm,dropWorld);if(!s.dropReference)return false;
            spdlog::info("Reload: {} magazine cleared socket; dynamic reference={:08X}",s.dropFull?"full":"empty",s.dropReference);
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
    sound_.clear();
    if(!scene_)return;
    auto& s=*scene_;
    for(std::size_t i=0;i<s.payloadCount;++i)setCull(s.payloadNodes[i],s.payloadCulled[i]);
    for(std::size_t i=0;i<s.excludedCount;++i)setCull(s.excludedNodes[i],s.excludedCulled[i]);
    if(s.parked)setCull(s.parked.get(),s.parkedCulled);
    if(s.hidden){if(s.full)setCull(s.full.get(),s.fullCulled);if(s.empty&&!s.sharedBody)setCull(s.empty.get(),s.emptyCulled);}
    if(s.clone&&s.worldRoot&&s.clone->parent==s.worldRoot.get()){RE::NiPointer<RE::NiAVObject> detached;s.worldRoot->DetachChild(s.clone.get(),detached);}
    if(s.emptyClone&&s.worldRoot&&s.emptyClone->parent==s.worldRoot.get()){RE::NiPointer<RE::NiAVObject> detached;s.worldRoot->DetachChild(s.emptyClone.get(),detached);}
    scene_.reset();
}
float NativeReload::extractionProgress() const noexcept {
    if(!scene_||!scene_->profile||scene_->profile->dropSeconds<=0)return 0;
    const float t=std::clamp(scene_->dropElapsed/scene_->profile->dropSeconds,0.f,1.f);return t*t*(3-2*t);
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
