#include "PCH.h"
#include "Runtime.h"
#include <Windows.h>
#include <spdlog/spdlog.h>
#include <cstring>

namespace diamond {
void Runtime::load(const std::filesystem::path& path) {
    if(!std::filesystem::exists(path)) {
        spdlog::info("No Glock export at {}; waiting for a tested Reload Maker export",path.string());return;
    }
    try {
        profile_=loadProfile(path);
        spdlog::info("Imported recipe={} mods={} tracks={} frames={} animationSha256={}",
            profile_->recipeId,profile_->mods.size(),profile_->tracks.size(),profile_->frames,profile_->animationHash);
    }catch(const std::exception& error){profile_.reset();spdlog::error("Glock export rejected: {}",error.what());}
}
bool Runtime::connect() {
    using namespace rock::api;
    if(callback_)return true;
    const auto rockModule=GetModuleHandleW(L"ROCK.dll");
    const auto paperModule=GetModuleHandleW(L"PAPER.dll");
    if(!rockModule||!paperModule)return false;
    const auto query=reinterpret_cast<QueryInterfaceV1>(GetProcAddress(rockModule,"ROCKAPI_QueryInterfaceV1"));
    const auto physicalQuery=reinterpret_cast<paper::physical_reload::Query>(GetProcAddress(paperModule,"PAPERAPI_QueryPhysicalReloadV1"));
    if(!query||!physicalQuery||paper::api::PaperApi::initialize()!=0)return false;
    physical_=physicalQuery(1,sizeof(paper::physical_reload::ApiV1));
    if(!physical_||physical_->version!=1||physical_->size<sizeof(*physical_)||
        !physical_->acquire||!physical_->clear||!physical_->read)return false;
    if(rock_.connect(query,"DIAMOND")!=Status::Ok)return false;
    const core::ApiV1* core{};
    // The foundation observes only; control permissions are not granted by discovery.
    if(rock_.acquire(5,core)!=Status::Ok||rock_.acquire(1,weapon_)!=Status::Ok||
        rock_.acquire(1,parts_)!=Status::Ok||rock_.acquire(1,input_)!=Status::Ok){rock_.close();return false;}
    paper_=paper::api::PaperApi::inst;
    paper::api::PaperConsumerRegistrationV1 registration;
    std::memcpy(registration.modName,"DIAMOND",8);
    registration.requestedCapabilities=static_cast<std::uint32_t>(paper::api::PaperConsumerCapabilityV1::RuntimeState);
    paper::api::PaperConsumerHandleV1 owner;
    if(paper_->registerConsumerV1(&registration,&owner)!=paper::api::PaperResultV1::Ok){rock_.close();return false;}
    paperOwner_=owner.ownerToken;
    if(core->registerFrameCallbackForOwnerV1(rock_.owner(),&onFrame,this,&callback_)!=Status::Ok){
        paper_->unregisterConsumerV1(paperOwner_);paperOwner_=0;rock_.close();return false;
    }
    spdlog::info("Bound regular ROCK Input 1.2/WeaponParts 1.1 and PAPER physical reload 1; readiness inspection active");
    return true;
}
void Runtime::resolveForms() {
    forms_={};reset();
    if(!profile_)return;
    auto* handler=RE::TESDataHandler::GetSingleton();if(!handler)return;
    // CommonLib's lookup resolves regular/ESL load indexes from the active game.
    forms_.weapon=handler->LookupFormID(profile_->weapon.localId,profile_->weapon.plugin);
    forms_.modCount=profile_->mods.size();
    for(std::size_t i=0;i<forms_.modCount;++i)forms_.mods[i]=handler->LookupFormID(profile_->mods[i].localId,profile_->mods[i].plugin);
    spdlog::info("Resolved Glock form={:08X}; {} source mods",forms_.weapon,forms_.modCount);
}
void Runtime::reset() noexcept {
    checkedWeapon_=checkedComposition_=0;world_=skeleton_=provider_=0;reported_=-1;faulted_=false;
}
void Runtime::report(int state,const char* message) {
    if(reported_==state)return;
    reported_=state;spdlog::info("Preflight: {}",message);
}
void ROCK_CALL Runtime::onFrame(const rock::api::core::SnapshotV1* snapshot,void* context) noexcept {
    if(!snapshot||!context)return;
    auto& runtime=*static_cast<Runtime*>(context);
    if(runtime.faulted_)return;
    try{runtime.frame(*snapshot);}catch(...){runtime.faulted_=true;OutputDebugStringA("DIAMOND preflight stopped after callback failure\n");}
}
void Runtime::frame(const rock::api::core::SnapshotV1& snapshot) {
    using namespace rock::api;
    if(!profile_){report(0,"waiting for Glock.json; no interaction authority acquired");return;}
    if(!snapshot.providerReady||!snapshot.frikSkeletonReady||snapshot.menuBlocking||snapshot.configBlocking){
        checkedWeapon_=checkedComposition_=0;report(1,"suspended by lifecycle/menu");return;
    }
    if(world_!=snapshot.worldGeneration||skeleton_!=snapshot.skeletonGeneration||provider_!=snapshot.providerGeneration){
        checkedWeapon_=checkedComposition_=0;world_=snapshot.worldGeneration;skeleton_=snapshot.skeletonGeneration;provider_=snapshot.providerGeneration;
    }
    weapon::EquippedWeaponStateV1 equipped;
    if(weapon_->getEquippedWeaponStateV1(rock_.owner(),&equipped)!=Status::Ok||
        equipped.weaponFormId!=forms_.weapon||!forms_.weapon){
        checkedWeapon_=checkedComposition_=0;report(2,"supported Glock is not equipped");return;
    }
    paper::api::PaperRuntimeStateV1 paperState;
    if(!paper_->getRuntimeStateV1(paperOwner_,&paperState)||paperState.weaponFormId!=equipped.weaponFormId||
        paperState.weaponGenerationKey!=equipped.weaponGenerationKey||paperState.worldGeneration!=snapshot.worldGeneration||
        paperState.skeletonGeneration!=snapshot.skeletonGeneration||paperState.rockProviderGeneration!=snapshot.providerGeneration){
        checkedWeapon_=checkedComposition_=0;report(3,"waiting for matching PAPER snapshot");return;
    }
    weapon::WeaponCompositionStateV1 composition;
    if(weapon_->getWeaponCompositionStateV1(rock_.owner(),&composition)!=Status::Ok||
        composition.weaponGenerationKey!=equipped.weaponGenerationKey||!composition.compositionSignature){report(4,"waiting for weapon composition");return;}
    if(checkedWeapon_==composition.weaponGenerationKey&&checkedComposition_==composition.compositionSignature)return;
    std::array<weapon::WeaponCompositionEntryV1,weapon::kMaxCompositionEntries> entries;
    std::uint32_t count{};
    if(weapon_->copyWeaponCompositionEntriesV1(rock_.owner(),entries.data(),static_cast<std::uint32_t>(entries.size()),&count)!=Status::Ok||count>entries.size())return;
    if(!matchesComposition(forms_,composition,std::span(entries).first(count))){
        checkedWeapon_=composition.weaponGenerationKey;checkedComposition_=composition.compositionSignature;
        report(5,"equipped mods differ from exported configuration");return;
    }
    std::uint32_t copied{},total{};
    if(parts_->copySources(rock_.owner(),equipped.weaponGenerationKey,sources_.data(),static_cast<std::uint32_t>(sources_.size()),&copied,&total)!=Status::Ok||
        !copied||copied!=total||copied>sources_.size()){report(6,"waiting for complete native source catalog");return;}
    checkedWeapon_=composition.weaponGenerationKey;checkedComposition_=composition.compositionSignature;
    std::array<bool,64> selected{};
    for(const auto track:profile_->slideTracks)selected[track]=true;
    for(const auto track:profile_->magazineTracks)selected[track]=true;
    for(std::size_t i=0;i<profile_->tracks.size();++i)if(selected[i]) {
        const auto& track=profile_->tracks[i];
        if(!resolveSource(track.path,equipped.weaponGenerationKey,std::span(sources_).first(copied))){
            report(7,"exported source path missing or ambiguous; control remains inactive");
            spdlog::warn("Unresolved source path: {} ({})",track.path,track.name);return;
        }
    }
    report(8,"Glock configuration and source paths matched; physical magazine handover not installed in this foundation build");
}
}
