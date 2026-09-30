#include "PCH.h"
#include "AmmoPouch.h"
#include <RE/NetImmerse/NiCloningProcess.h>
#include <Windows.h>
#include <spdlog/spdlog.h>
#include <cstring>

namespace diamond {
struct AmmoPouch::Scene {
    RE::NiPointer<RE::NiNode> pouch,chest;
    RE::NiPointer<RE::NiAVObject> root;
    std::array<RE::NiAVObject*,32> nodes{};std::size_t count{};
    std::uint32_t generation{};bool searched{};
};
AmmoPouch::AmmoPouch()=default;
AmmoPouch::~AmmoPouch()=default;
namespace {
template<std::size_t N>bool verified(std::uintptr_t rva,const std::array<std::uint8_t,N>& expected) {
    std::array<std::uint8_t,N> actual{};SIZE_T read{};
    return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(REL::Module::get().base()+rva),actual.data(),N,&read)&&read==N&&actual==expected;
}
RE::NiNode* chestNode(RE::NiAVObject* root) {
    std::array<RE::NiAVObject*,8192> nodes{};nodes[0]=root;std::size_t count=1;RE::NiNode* found{};
    for(std::size_t i=0;i<count;++i) {
        auto* node=nodes[i]->IsNode();if(!node)continue;
        if(node->name.c_str()&&!std::strcmp(node->name.c_str(),"Chest")){if(found)return nullptr;found=node;}
        for(const auto& child:node->children)if(child) {
            if(child->parent!=node||count==nodes.size())return nullptr;
            nodes[count++]=child.get();
        }
    }
    return found;
}
}
bool AmmoPouch::prepare(const PouchConfig& config) {
    detach();scene_.reset();config_=config;
    // Same qualified FO4VR loader/clone entries used by regular ROCK's
    // LooseMolotovVisual. The source mesh/materials remain engine-owned assets.
    if(!verified(0x1D0DEE0,std::to_array<std::uint8_t>({0x48,0x89,0x5C,0x24,0x08,0x57,0x48,0x83,0xEC,0x30,0x48,0x8B,0xDA,0x48,0x8D,0x54,0x24,0x20}))||
        !verified(0x1C13FF0,std::to_array<std::uint8_t>({0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xEC,0x20,0x48,0x8B,0x01}))||
        !verified(0x1C23380,std::to_array<std::uint8_t>({0x0F,0xB6,0x81,0x08,0x01,0,0,0x24,0x01,0x3A,0xC2,0x74,0x5B})))return false;
    using Load=int(*)(const char*,RE::NiPointer<RE::NiNode>*,const std::uint64_t*);
    RE::NiPointer<RE::NiNode> model;const std::uint64_t flags[2]{0,0x2D};
    if(reinterpret_cast<Load>(REL::Module::get().base()+0x1D0DEE0)("Data/Meshes/props/militaryammobag.nif",&model,flags)!=0||!model)return false;
    RE::NiCloningProcess process{};process.copyType=RE::NiCloningProcess::CopyType::kCopyExact;process.scale={1,1,1};
    using Clone=RE::NiObject*(*)(RE::NiObject*,RE::NiCloningProcess*);
    RE::NiPointer<RE::NiObject> cloned{reinterpret_cast<Clone>(REL::Module::get().base()+0x1C13FF0)(model.get(),&process)};
    auto* node=cloned?cloned->IsNode():nullptr;if(!node||node==model.get()||node->parent)return false;
    auto next=std::make_unique<Scene>();next->pouch.reset(node);next->nodes[0]=node;next->count=1;
    for(std::size_t i=0;i<next->count;++i) {
        auto* current=next->nodes[i];current->collisionObject.reset();current->controllers.reset();
        if(auto* shape=current->IsTriShape();shape&&shape->skinInstance)return false;
        if(auto* parent=current->IsNode())for(const auto& child:parent->children)if(child) {
            if(child->parent!=parent||next->count==next->nodes.size())return false;
            next->nodes[next->count++]=child.get();
        }
    }
    node->name=RE::BSFixedString("DIAMOND_AmmoPouch");
    using Cull=void(*)(RE::NiAVObject*,bool);reinterpret_cast<Cull>(REL::Module::get().base()+0x1C23380)(node,false);
    scene_=std::move(next);configure(config);spdlog::info("Ammo pouch prepared: vanilla Military Ammo Bag, Chest attachment, no loose collision");return true;
}
void AmmoPouch::configure(const PouchConfig& config) noexcept {
    config_=config;if(!scene_)return;
    auto* node=scene_->pouch.get();
    for(int r=0;r<3;++r)for(int c=0;c<3;++c)node->local.rotate.entry[r][c]=config.chestLocal.rotate[r*3+c];
    node->local.translate={config.chestLocal.translate[0],config.chestLocal.translate[1],config.chestLocal.translate[2]};node->local.scale=config.chestLocal.scale;
    if(!config.enabled)detach();
}
void AmmoPouch::detach() noexcept {
    if(!scene_)return;auto& s=*scene_;
    if(s.pouch&&s.pouch->parent){RE::NiPointer<RE::NiAVObject> detached;s.pouch->parent->DetachChild(s.pouch.get(),detached);}
    s.chest.reset();s.root.reset();s.generation=0;s.searched=false;
}
bool AmmoPouch::update(std::uint32_t generation,rock::api::Transform& world) {
    if(!scene_||!generation||!config_.enabled)return false;auto& s=*scene_;
    auto* player=RE::PlayerCharacter::GetSingleton();auto* root=player&&player->loadedData?player->loadedData->data3D.get():nullptr;
    if(!root){detach();return false;}
    if(s.root.get()!=root||s.generation!=generation){detach();s.root.reset(root);s.generation=generation;}
    if(!s.searched){s.searched=true;s.chest.reset(chestNode(root));if(!s.chest)spdlog::warn("Ammo pouch: live Chest bone unavailable or ambiguous; supply disabled");}
    if(!s.chest)return false;
    const RE::NiAVObject* ancestor=s.chest.get();unsigned depth=0;
    while(ancestor&&ancestor!=root&&depth++<64)ancestor=ancestor->parent;
    if(ancestor!=root){detach();return false;}
    if(!s.pouch->parent) {
        s.chest->AttachChild(s.pouch.get(),true);
        spdlog::info("Ammo pouch attached: Chest generation={} local=({:.3f},{:.3f},{:.3f}) scale={:.3f}",generation,
            config_.chestLocal.translate[0],config_.chestLocal.translate[1],config_.chestLocal.translate[2],config_.chestLocal.scale);
    }
    if(s.pouch->parent!=s.chest.get()){detach();return false;}
    for(std::size_t i=0;i<s.count;++i)s.nodes[i]->UpdateWorldData(nullptr);
    const auto& t=s.pouch->world;
    for(int r=0;r<3;++r)for(int c=0;c<3;++c)world.rotate[r*3+c]=t.rotate.entry[r][c];
    world.translate[0]=t.translate.x;world.translate[1]=t.translate.y;world.translate[2]=t.translate.z;world.scale=t.scale;
    return validTransform(world);
}
}
