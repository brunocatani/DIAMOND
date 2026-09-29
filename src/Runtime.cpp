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
    if(rock_.acquire(5,core)!=Status::Ok||rock_.acquire(1,weapon_)!=Status::Ok||
        rock_.acquire(3,parts_)!=Status::Ok||rock_.acquire(3,input_)!=Status::Ok||rock_.acquire(1,hands_)!=Status::Ok){rock_.close();return false;}
    paper_=paper::api::PaperApi::inst;
    paper::api::PaperConsumerRegistrationV1 registration;
    std::memcpy(registration.modName,"DIAMOND",8);
    registration.requestedCapabilities=static_cast<std::uint32_t>(paper::api::PaperConsumerCapabilityV1::RuntimeState)|
        static_cast<std::uint32_t>(paper::api::PaperConsumerCapabilityV1::AnimationAuthority);
    paper::api::PaperConsumerHandleV1 owner;
    if(paper_->registerConsumerV1(&registration,&owner)!=paper::api::PaperResultV1::Ok){rock_.close();return false;}
    paperOwner_=owner.ownerToken;
    if(core->registerFrameCallbackForOwnerV1(rock_.owner(),&onFrame,this,&callback_)!=Status::Ok){
        paper_->unregisterConsumerV1(paperOwner_);paperOwner_=0;rock_.close();return false;
    }
    slide_.connect({rock_.owner(),paperOwner_,parts_,hands_,weapon_,&input_->v1_1.v1,physical_});
    spdlog::info("Bound regular ROCK/PAPER; Glock slide pull-and-return test active, native ammunition unchanged");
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
    checkedWeapon_=checkedComposition_=0;world_=skeleton_=provider_=0;reported_=-1;faulted_=false;resetPending_=true;
}
void Runtime::report(int state,const char* message) {
    if(reported_==state)return;
    reported_=state;spdlog::info("Preflight: {}",message);
}
void Runtime::reportSlide(const SlideUpdate& update) {
    if(update.event==SlideEvent::None)return;
    if(update.event==SlideEvent::Failed){
        if(lastSlideFailure_==update.reason&&lastSlideFailureStatus_==update.status)return;
        lastSlideFailure_=update.reason;lastSlideFailureStatus_=update.status;
    }else {lastSlideFailure_=nullptr;lastSlideFailureStatus_=0;}
    spdlog::info("Slide event={} reason={} status={} progress={:.3f} peak={:.3f}",static_cast<unsigned>(update.event),
        update.reason?update.reason:"none",update.status,update.progress,update.peak);
}
void ROCK_CALL Runtime::onFrame(const rock::api::core::SnapshotV1* snapshot,void* context) noexcept {
    if(!snapshot||!context)return;
    auto& runtime=*static_cast<Runtime*>(context);
    if(runtime.faulted_){runtime.slide_.clear();return;}
    try{runtime.frame(*snapshot);}catch(...){runtime.slide_.clear();runtime.faulted_=true;OutputDebugStringA("DIAMOND slide control stopped after callback failure\n");}
}
void Runtime::frame(const rock::api::core::SnapshotV1& snapshot) {
    using namespace rock::api;
    if(resetPending_){reportSlide(slide_.clear());resetPending_=false;}
    if(!profile_){report(0,"waiting for Glock.json; no interaction authority acquired");return;}
    const auto writes=static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed)|static_cast<std::uint32_t>(core::LifecycleFlag::VisualWriteAllowed);
    if(!snapshot.providerReady||!snapshot.frikSkeletonReady||snapshot.menuBlocking||snapshot.configBlocking||(snapshot.lifecycleFlags&writes)!=writes){
        reportSlide(slide_.clear());
        checkedWeapon_=checkedComposition_=0;report(1,"suspended by lifecycle/menu");return;
    }
    if(world_!=snapshot.worldGeneration||skeleton_!=snapshot.skeletonGeneration||provider_!=snapshot.providerGeneration){
        reportSlide(slide_.clear());
        checkedWeapon_=checkedComposition_=0;world_=snapshot.worldGeneration;skeleton_=snapshot.skeletonGeneration;provider_=snapshot.providerGeneration;
    }
    weapon::EquippedWeaponStateV1 equipped;
    const auto drawn=static_cast<std::uint32_t>(weapon::EquippedWeaponStateFlagV1::Valid)|static_cast<std::uint32_t>(weapon::EquippedWeaponStateFlagV1::WeaponDrawn);
    if(weapon_->getEquippedWeaponStateV1(rock_.owner(),&equipped)!=Status::Ok||
        equipped.weaponFormId!=forms_.weapon||!forms_.weapon||(equipped.flags&drawn)!=drawn){
        reportSlide(slide_.clear());
        checkedWeapon_=checkedComposition_=0;report(2,"supported Glock is not equipped");return;
    }
    paper::api::PaperRuntimeStateV1 paperState;
    if(!paper_->getRuntimeStateV1(paperOwner_,&paperState)||paperState.weaponFormId!=equipped.weaponFormId||
        paperState.weaponGenerationKey!=equipped.weaponGenerationKey||paperState.worldGeneration!=snapshot.worldGeneration||
        paperState.skeletonGeneration!=snapshot.skeletonGeneration||paperState.rockProviderGeneration!=snapshot.providerGeneration||
        paperState.frameIndex>snapshot.frameIndex||snapshot.frameIndex-paperState.frameIndex>1){
        reportSlide(slide_.clear());
        checkedWeapon_=checkedComposition_=0;report(3,"waiting for matching PAPER snapshot");return;
    }
    weapon::WeaponCompositionStateV1 composition;
    if(weapon_->getWeaponCompositionStateV1(rock_.owner(),&composition)!=Status::Ok||
        composition.weaponGenerationKey!=equipped.weaponGenerationKey||!composition.compositionSignature){reportSlide(slide_.clear());checkedWeapon_=0;report(4,"waiting for weapon composition");return;}
    if(checkedWeapon_==composition.weaponGenerationKey&&checkedComposition_==composition.compositionSignature){
        const bool wasBound=slide_.bound();const auto update=slide_.update(snapshot,paperState);reportSlide(update);
        if((wasBound||update.event==SlideEvent::Cancelled)&&!slide_.bound())checkedWeapon_=0;
        return;
    }
    reportSlide(slide_.clear());
    std::array<weapon::WeaponCompositionEntryV1,weapon::kMaxCompositionEntries> entries;
    std::uint32_t count{};
    if(weapon_->copyWeaponCompositionEntriesV1(rock_.owner(),entries.data(),static_cast<std::uint32_t>(entries.size()),&count)!=Status::Ok||count>entries.size())return;
    if(!matchesComposition(forms_,composition,std::span(entries).first(count))){
        checkedWeapon_=composition.weaponGenerationKey;checkedComposition_=composition.compositionSignature;
        report(5,"equipped mods differ from exported configuration");
        for(const auto& entry:std::span(entries).first(count))spdlog::info("Equipped mod {:08X} flags={}",entry.omodFormId,entry.flags);
        for(std::size_t i=0;i<forms_.modCount;++i)spdlog::info("Expected mod {:08X}",forms_.mods[i]);
        return;
    }
    std::uint32_t copied{},total{};
    if(parts_->copySources(rock_.owner(),equipped.weaponGenerationKey,sources_.data(),static_cast<std::uint32_t>(sources_.size()),&copied,&total)!=Status::Ok||
        !copied||copied!=total||copied>sources_.size()){report(6,"waiting for complete native source catalog");return;}
    checkedWeapon_=composition.weaponGenerationKey;checkedComposition_=composition.compositionSignature;
    SlideBinding binding;binding.generation=equipped.weaponGenerationKey;binding.weaponForm=equipped.weaponFormId;
    for(auto i:profile_->slideTracks) {
        const auto& track=profile_->tracks[i];
        binding.trackKeys[i]=resolveSource(track.path,equipped.weaponGenerationKey,std::span(sources_).first(copied));
        if(!binding.trackKeys[i]){
            report(7,"exported source path missing or ambiguous; control remains inactive");
            spdlog::warn("Unresolved source path: {} ({})",track.path,track.name);
            for(std::uint32_t n=0;n<copied;++n)if(track.name==sources_[n].name)
                spdlog::warn("Candidate source={} parent={} name={}",sources_[n].sourceKey,sources_[n].parentKey,sources_[n].name);
            return;
        }
        spdlog::info("Slide follower {} -> source {}",track.path,binding.trackKeys[i]);
    }
    const auto primaryKey=binding.trackKeys[profile_->slideTrack];
    const auto find=[&](std::uint64_t key)->const weaponparts::SourceV1*{
        for(std::uint32_t i=0;i<copied;++i)if(sources_[i].sourceKey==key)return &sources_[i];return nullptr;
    };
    const auto* primary=find(primaryKey);if(!primary)return;
    // The exported primary path is WEAPON/WeaponBolt. Its actual named parent
    // supplies the authoring-to-runtime frame, including the equipped fit.
    binding.anchorKey=primary->parentKey;
    const auto separator=profile_->tracks[profile_->slideTrack].path.find_last_of('/');
    const auto anchorPath=profile_->tracks[profile_->slideTrack].path.substr(0,separator);
    if(separator==std::string::npos||resolveSource(anchorPath,binding.generation,std::span(sources_).first(copied))!=binding.anchorKey){report(9,"authoring weapon frame is ambiguous");return;}
    std::array<weaponparts::WeaponPartTargetV1,weaponparts::kMaxTargets> targets;std::uint32_t targetCount=0;
    for(std::uint32_t i=0;i<copied;++i) {
        const auto& source=sources_[i];if(source.bodyId==0x7fffffff)continue;
        const auto* node=&source;bool descendant=false;
        for(unsigned depth=0;node&&depth<64;++depth){if(node->sourceKey==primaryKey){descendant=true;break;}node=find(node->parentKey);}
        if(!descendant)continue;
        if(targetCount==targets.size()){report(10,"slide collider target capacity exceeded");return;}
        auto& target=targets[targetCount++];target.flags=static_cast<std::uint32_t>(weaponparts::WeaponPartTargetFlagV1::MatchSourceKey)|
            static_cast<std::uint32_t>(weaponparts::WeaponPartTargetFlagV1::NonExclusive);
        target.grabMode=weaponparts::WeaponPartGrabModeV1::AttachOnly;target.weaponGenerationKey=binding.generation;
        target.sourceKey=source.sourceKey;target.groupId=1;target.priority=100;
    }
    const auto status=slide_.bind(*profile_,binding,std::span(targets).first(targetCount));
    if(status!=Status::Ok){report(11,"slide grab target admission failed");spdlog::warn("Slide bind status={} colliders={}",static_cast<unsigned>(status),targetCount);return;}
    spdlog::info("Glock slide ready: colliders={} followers={} authoringFrame={}; grab the slide with the free hand",targetCount,profile_->slideTracks.size(),binding.anchorKey);
    report(8,"slide grab and full follower motion ready");
    reportSlide(slide_.update(snapshot,paperState));
}
}
