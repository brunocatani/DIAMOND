#include "PCH.h"
#include "Runtime.h"
#include "LoosePresentation.h"
#include "NativeReserve.h"
#include "NativeAmmoHUD.h"
#include "NativeMagazineHUD.h"
#include "NativeCasing.h"
#include "GrabLocations.h"
#include "LoadedFormID.h"
#include "ContentCatalog.h"
#include "ContentSelection.h"
#include <Windows.h>
#include <spdlog/spdlog.h>
#include <cstring>
#include <set>
#include <cctype>

namespace diamond {
namespace {
bool sameMovingModel(std::uint32_t actual,std::uint32_t authored) noexcept {
    if(!actual||!authored)return false;
    const auto* a=RE::TESForm::GetFormByID<RE::BGSMod::Attachment::Mod>(actual);
    const auto* b=RE::TESForm::GetFormByID<RE::BGSMod::Attachment::Mod>(authored);
    if(!a||!b||a->attachPoint.keywordIndex!=b->attachPoint.keywordIndex)return false;
    // NONE-type collections are not receiver/operating geometry. Read the
    // existing native OMOD contract; keep no engine pointer beyond this call.
    RE::BGSMod::Attachment::Mod::Data ad{},bd{};a->GetData(ad);b->GetData(bd);
    if(ad.targetFormType!=RE::ENUM_FORM_ID::kWEAP||bd.targetFormType!=RE::ENUM_FORM_ID::kWEAP)return false;
    const auto normalize=[](char c){return c=='\\'?'/':static_cast<char>(std::tolower(static_cast<unsigned char>(c)));};
    const auto path=[&](const char* text){
        std::string_view p=text?text:"";
        constexpr std::string_view prefix="meshes/";
        if(p.size()>=prefix.size()&&std::equal(prefix.begin(),prefix.end(),p.begin(),[&](char x,char y){return x==normalize(y);}))p.remove_prefix(prefix.size());
        return p;
    };
    const auto x=path(a->model.c_str()),y=path(b->model.c_str());
    // Empty models are property-only OMODs in the same verified receiver slot.
    return x.size()==y.size()&&std::equal(x.begin(),x.end(),y.begin(),[&](char l,char r){return normalize(l)==normalize(r);});
}
}
void pulsePouchHaptic(float intensity,bool rightHand) noexcept;
void Runtime::settings(const std::filesystem::path& path) {settingsPath_=path;reloadSettings(true);}
bool Runtime::reloadSettings(bool createIfMissing) noexcept {
    try {
        auto next=loadPouchConfig(settingsPath_,createIfMissing);
        pouchSettings_.publish(next);
        spdlog::info("DIAMOND settings validated and queued: {}",settingsPath_.string());return true;
    }catch(const std::exception& error){spdlog::error("DIAMOND settings rejected; previous settings retained: {}",error.what());return false;}
    catch(...){return false;}
}
void Runtime::load(const std::filesystem::path& path) {
    // Plugin activation indexes are authoritative only at GameDataReady.
    contentPath_=path;
}

bool Runtime::connect() {
    using namespace rock::api;
    if(callback_)return true;
    const auto rockModule=GetModuleHandleW(L"ROCK.dll");
    const auto paperModule=GetModuleHandleW(L"PAPER.dll");
    if(!rockModule||!paperModule)return false;
    const auto query=reinterpret_cast<QueryInterfaceV1>(GetProcAddress(rockModule,"ROCKAPI_QueryInterfaceV1"));
    const auto physicalQuery=reinterpret_cast<paper::physical_reload::v3::Query>(GetProcAddress(paperModule,paper::physical_reload::v3::kExport));
    const auto contactsQuery=reinterpret_cast<storage::Query>(GetProcAddress(rockModule,storage::kExport));
    const auto stashQuery=reinterpret_cast<stash_conversion::Query>(GetProcAddress(rockModule,stash_conversion::kExport));
    stashConversion_=stashQuery?stashQuery(1,sizeof(stash_conversion::ApiV1)):nullptr;
    if(!stashConversion_||stashConversion_->size!=sizeof(*stashConversion_)||stashConversion_->version!=1||!stashConversion_->registerConverter){spdlog::error("ROCK StashConversion 1.0 required for magazine ammunition returns");return false;}
    const auto restQuery=reinterpret_cast<object_rest::Query>(GetProcAddress(rockModule,object_rest::kExport));
    const auto ejectionQuery=reinterpret_cast<ejection_contacts::v2::Query>(GetProcAddress(GetModuleHandleW(L"ROCK.dll"),ejection_contacts::v2::kExport));
    ejectionContacts_=ejectionQuery?ejectionQuery(2,sizeof(ejection_contacts::v2::Api)):nullptr;
    if(!ejectionContacts_||ejectionContacts_->size!=sizeof(*ejectionContacts_)||ejectionContacts_->version!=2||!ejectionContacts_->request||!ejectionContacts_->cancel) {
        spdlog::error("ROCK EjectionContacts 2.0 is required for magazine clearance from the weapon and both hands");return false;
    }
    spdlog::info("ROCK EjectionContacts 2.0 bound: magazine clearance includes both physical hands");
    objectRest_=restQuery?restQuery(1,sizeof(object_rest::ApiV1)):nullptr;
    if(!objectRest_||objectRest_->version!=1||objectRest_->size<sizeof(*objectRest_)||!objectRest_->watch||!objectRest_->cancel) {
        spdlog::error("ROCK ObjectRest 1.0 is required for physical magazine retirement; install the matching ROCK build");return false;
    }
    if(!query||!physicalQuery||!contactsQuery||paper::api::PaperApi::initialize()!=0)return false;
    contacts_=contactsQuery(1,sizeof(storage::ApiV1));
    if(!contacts_||contacts_->version!=1||contacts_->size<sizeof(*contacts_)||
        !contacts_->suppressContacts||!contacts_->clearContacts)return false;
    physical_=physicalQuery(3,sizeof(paper::physical_reload::v3::Api));
    if(!physical_||physical_->version!=3||physical_->size<sizeof(*physical_)||
        !physical_->acquire||!physical_->clear||!physical_->read)return false;
    spdlog::info("PAPER physical reload V3 connected: DIAMOND takeover is independent of PAPER animation readiness");
    if(rock_.connect(query,"DIAMOND")!=Status::Ok)return false;
    const auto pointApi=rock_.acquire(3,grabLocations_);
    if(pointApi!=Status::Ok){spdlog::error("WeaponParts 1.6 is required for authored grabs; negotiation status={}",static_cast<unsigned>(pointApi));rock_.close();return false;}
    const core::ApiV1* core{};
    if(rock_.acquire(5,core)!=Status::Ok||rock_.acquire(1,weapon_)!=Status::Ok||
        rock_.acquire(3,input_)!=Status::Ok||rock_.acquire(1,hands_)!=Status::Ok||
        rock_.acquire(1,collision_)!=Status::Ok||rock_.acquire(3,animation_)!=Status::Ok||rock_.acquire(3,grab_)!=Status::Ok||rock_.acquire(1,references_)!=Status::Ok){rock_.close();return false;}
    if(rock_.acquire(3,authoredHands_)!=Status::Ok){spdlog::error("ROCK Touch 1.1 is required to retain the inserted magazine grip");rock_.close();return false;}
    partCollision_=&grabLocations_->v1_5.v1_4.v1_3.v1_2;parts_=&partCollision_->v1;
    spdlog::info("ROCK WeaponParts 1.6 connected: authored operating-point capture and nearest-surface binding available");
    const loose_presentation::contract::Api* itemStates{};
    if(rock_.acquire(3,itemStates)==Status::Ok)loose_presentation::connect(itemStates,rock_.owner());
    else spdlog::warn("ROCK WeaponParts 1.7 unavailable; loose weapon presentation cannot be retained");
    const weaponparts::v1_6::Api* magazineParts{};
    if(magazineRock_.owner())magazineRock_.close();
    if(magazineRock_.connect(query,"DIAMOND_Magazines")!=Status::Ok||magazineRock_.acquire(3,magazineParts)!=Status::Ok){magazineRock_.close();rock_.close();return false;}
    paper_=paper::api::PaperApi::inst;
    paper::api::PaperConsumerRegistrationV1 registration;
    std::memcpy(registration.modName,"DIAMOND",8);
    registration.requestedCapabilities=static_cast<std::uint32_t>(paper::api::PaperConsumerCapabilityV1::RuntimeState)|
        static_cast<std::uint32_t>(paper::api::PaperConsumerCapabilityV1::AnimationAuthority);
    paper::api::PaperConsumerHandleV1 owner;
    if(paper_->registerConsumerV1(&registration,&owner)!=paper::api::PaperResultV1::Ok){magazineRock_.close();rock_.close();return false;}
    paperOwner_=owner.ownerToken;
    if(core->registerFrameCallbackForOwnerV1(rock_.owner(),&onFrame,this,&callback_)!=Status::Ok){
        paper_->unregisterConsumerV1(paperOwner_);paperOwner_=0;magazineRock_.close();rock_.close();return false;
    }
    slide_.connect({rock_.owner(),paperOwner_,parts_,hands_,weapon_,input_,physical_,false,grabLocations_,animation_});
    casingReady_=native_casing::install();
    nativeReady_=reload_.connect({{rock_.owner(),paperOwner_,parts_,hands_,weapon_,input_,physical_,false,magazineParts},input_,animation_,grab_,contacts_,partCollision_,&magazinePersistence_.ammo(),magazineRock_.owner(),authoredHands_,ejectionContacts_});
    magazineHands_.connect(rock_.owner(),grab_,hands_,references_,animation_);
    const diagnostics::ApiV1* diagnostics{};
    if(rock_.acquire(2,diagnostics)!=Status::Ok)spdlog::warn("Pouch boundary renderer unavailable; reload remains active");
    pouchUI_.connect(rock_.owner(),diagnostics);
    ammoUI_.connect();
    for(auto& ui:magazineUI_)ui.connect();
    spdlog::info("Bound regular ROCK/PAPER; chest pouch supply and saved world-magazine grips; nativeReady={}",nativeReady_);
    return true;
}
void Runtime::resolveForms() {
    if(!magazinePersistence_.installIdentityEvents()) {
        spdlog::error("Magazine inventory identity events unavailable; ammunition persistence disabled");
    }
    forms_=nullptr;pack_=nullptr;reset();
    auto* handler=RE::TESDataHandler::GetSingleton();if(!handler)return;
    if(!contentLoaded_) {
        const auto enabled=[&](std::string_view name){const auto* file=handler->LookupModByName(name);return file&&file->compileIndex!=0xff;};
        auto content=loadContentCatalog(contentPath_/"Packs",contentPath_.parent_path().parent_path().parent_path(),enabled);
        for(const auto& issue:content.issues)spdlog::error("Content {} rejected: {}",issue.packId,issue.message);
        for(auto& entry:content.weapons) {
            spdlog::info("Imported content {} template={} variants={} magazines={} objectsPlugin={}",entry.packId,entry.templateId,entry.profile.variants.size(),entry.magazines.size(),entry.generatedPlugin);
            catalog_.push_back({std::move(entry.profile),{},std::move(entry.magazines),std::move(entry.sounds),std::move(entry.generatedPlugin),entry.packId,entry.installed});
        }
        contentLoaded_=true;
    }
    const auto resolve=[&](const FormKey& key){return loadedFormID<RE::TESForm>(*handler,key);};
    for(auto& entry:catalog_) {
        entry.forms={};auto& forms=entry.forms;
        const auto* generated=handler->LookupModByName(entry.generatedPlugin);
        if(!generated||generated->compileIndex==0xff){spdlog::info("Reload content inactive: {} is not enabled",entry.generatedPlugin);continue;}
        const bool matchesOverride=!entry.pack.overrideMarker.localId||((resolve(entry.pack.overrideMarker)!=0)==entry.pack.requiresOverride);
        forms.weapon=matchesOverride?resolve(entry.pack.weapon):0;
        for(const auto& key:entry.pack.weaponAliases)if(const auto id=loadedFormID<RE::TESObjectWEAP>(*handler,key)) {
            forms.weaponAliases.push_back(id);
            spdlog::info("Resolved reload alias {} {:06X}: liveWeapon={:08X} authored={:08X}",key.plugin,key.localId,id,forms.weapon);
        }
        forms.magazineAttachPoint=resolve(entry.pack.magazineAttachPoint);
        if(entry.pack.operatingAttachPoint.localId)forms.operatingAttachPoint=resolve(entry.pack.operatingAttachPoint);
        if(!forms.magazineAttachPoint)forms.weapon=0;
        forms.standardReceiver=resolve(entry.pack.standardReceiver);
        for(const auto& key:entry.pack.embeddedMagazineReceivers)if(const auto id=resolve(key))forms.embeddedMagazineReceivers.push_back(id);
        for(const auto& key:entry.pack.blockedMods) {
            // Legacy SREP packs excluded these auxiliary mode selectors. The
            // owner now requires the regular rifle reload with either fitted.
            if(key.plugin=="1cas_servicerifle.esp"&&(key.localId==0xc7c0||key.localId==0xd847))continue;
            if(const auto id=resolve(key))forms.blockedMods.push_back(id);
        }
        for(const auto& key:entry.pack.magazineCollections)if(const auto id=resolve(key))forms.magazineCollections.push_back(id);
        for(const auto& v:entry.pack.variants) {
            const ResolvedSlidePack::Variant variant{resolve(v.receiver),resolve(v.magazine),v.operatingPart.localId?resolve(v.operatingPart):0,
                v.profile.operatingAttachPoint.localId?resolve(v.profile.operatingAttachPoint):0,bool(v.operatingPart.localId)};
            forms.selectorIndex.try_emplace({variant.receiver,variant.magazine,variant.operatingPart},forms.variants.size());
            forms.variants.push_back(variant);
        }
        spdlog::info("Resolved {} {:06X}: liveWeapon={:08X} variants={}",entry.pack.weapon.plugin,entry.pack.weapon.localId,forms.weapon,forms.variants.size());
    }
    // Resolve once on GameDataReady. Publish sorted, owning lookup containers;
    // frame/HUD/stash consumers never allocate or scan the entire catalog.
    std::vector<WorldMagazineGrip> grips;
    std::vector<MagazineType> types;
    for(const auto& entry:catalog_)for(const auto& magazine:entry.magazines)for(const auto& form:{magazine.fullForm,magazine.emptyForm}) {
        const auto base=resolve(form);if(!base)continue;grips.push_back({base,&magazine});
        types.push_back({base,resolve(magazine.fullForm),resolve(magazine.emptyForm),magazine.looseCapacity()});
    }
    std::stable_sort(types.begin(),types.end(),[](const auto& a,const auto& b){return a.base<b.base;});
    magazineHands_.profiles(grips);
    magazineTypes_.swap(types);
    if(const auto config=pouchSettings_.take())pouchConfig_=config;
    if(pouchConfig_&&!pouch_.prepare(*pouchConfig_))spdlog::error("Ammo pouch model preparation failed; pouch supply disabled");

}
const Runtime::MagazineType* Runtime::magazineType(std::uint32_t base) const noexcept {
    const auto found=std::lower_bound(magazineTypes_.begin(),magazineTypes_.end(),base,
        [](const auto& entry,std::uint32_t id){return entry.base<id;});
    return found!=magazineTypes_.end()&&found->base==base?&*found:nullptr;
}
void Runtime::reset() noexcept {
    reserve::clear();returnCandidate_={};
    recovering_=false;recoveryDelay_=recoveryInterval_=0;
    magazineRest_.reset();
    checkedWeapon_=checkedComposition_=0;checkedCollision_=0;profile_=nullptr;world_=skeleton_=provider_=0;reported_=-1;faulted_=false;resetPending_=true;
}
void Runtime::report(int state,const char* message) {
    if(reported_==state)return;
    reported_=state;spdlog::info("Preflight: {}",message);
}
void Runtime::clearMechanisms() {
    if(reload_.bound()&&!reload_.captureForSave(slide_))spdlog::info("Reload scene leaving its recorded item; retaining the last completed ammunition state");
    native_casing::manual(0);native_ammo_hud::replace(false);ammoUI_.hide();hudAnchor_.clear();
    reportSlide(slide_.clear());cleanupPending_=!reload_.clear();slide_.externalControl(false);
    if(!cleanupPending_)boundMagazine_.reset();
    if(cleanupPending_)report(14,"reload cleanup pending on provider owner thread");
}
void Runtime::recover(const rock::api::core::SnapshotV1& frame,
    const rock::api::weapon::EquippedWeaponStateV1& weapon) {
    clearMechanisms();checkedWeapon_=checkedComposition_=0;
    recoveryInterval_=recovering_?std::min(2.f,recoveryInterval_*2):.25f;
    recoveryDelay_=recoveryInterval_;recovering_=true;
    recoveryWeapon_=weapon.weaponFormId;recoveryGeneration_=weapon.weaponGenerationKey;
    const bool guarded=reload_.guardRecovery(frame,recoveryWeapon_,recoveryGeneration_,profile_&&profile_->mechanism==Mechanism::ManualBolt);
    report(15,"physical reload interrupted; recovering recorded state automatically");
    spdlog::info("Reload recovery scheduled on frame loop: weapon={:08X} delay={:.2f}s inputGuard={}",recoveryWeapon_,recoveryDelay_,guarded);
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
    auto ammunitionLock=runtime.magazinePersistence_.frameLock();if(!ammunitionLock)return;
    runtime.magazinePersistence_.applyIdentityEvents();
    if(runtime.stashConversion_&&runtime.stashRegisteredOwner_!=runtime.rock_.owner()) {
        if(runtime.stashConversion_->registerConverter(runtime.rock_.owner(),&Runtime::convertStash,&runtime)==rock::api::Status::Ok)runtime.stashRegisteredOwner_=runtime.rock_.owner();
    }
    if(runtime.reload_.bound()&&!runtime.reload_.ammunitionBound())runtime.reset();
    if(runtime.magazineEpoch_!=runtime.magazinePersistence_.epoch()){runtime.magazineEpoch_=runtime.magazinePersistence_.epoch();runtime.reset();}
    if(runtime.faulted_){
        runtime.recoveryDelay_=std::max(0.f,runtime.recoveryDelay_-std::clamp(snapshot->deltaSeconds,0.f,.1f));
        if(runtime.recoveryDelay_>0)return;
        runtime.reset(); // reacquire through normal identity/lifecycle gates
    }
    try {
        native_casing::update(*snapshot,runtime.grab_,runtime.rock_.owner());
        runtime.samplePalms(*snapshot);
        runtime.pouchGrab_=runtime.pouchInput(*snapshot);
        runtime.claimPhysicalReload(*snapshot);
        runtime.frame(*snapshot);
        // Binding cleanup can retire a previous per-part lease. Keep the
        // native item takeover alive while source/collision work catches up.
        runtime.claimPhysicalReload(*snapshot);
        constexpr auto magazineWrites=static_cast<std::uint32_t>(rock::api::core::LifecycleFlag::PhysicsWriteAllowed)|static_cast<std::uint32_t>(rock::api::core::LifecycleFlag::VisualWriteAllowed);
        if(runtime.magazinePersistence_.ready()&&snapshot->providerReady&&snapshot->frikSkeletonReady&&!snapshot->menuBlocking&&!snapshot->configBlocking&&
            (snapshot->lifecycleFlags&magazineWrites)==magazineWrites)runtime.reload_.recoverPendingDrops();
        native_casing::manual(runtime.reload_.bound()&&(runtime.slide_.mechanism()==Mechanism::ManualBolt||runtime.slide_.mechanism()==Mechanism::BreakAction)&&runtime.casingReady_?runtime.slide_.weaponForm():0);
        const auto& pouch=runtime.pouch_.config();
        const bool feedback=runtime.pouchAvailable_&&runtime.reload_.canSupplyMagazine()&&pouch.haptics&&pouch.hapticIntensity>0;
        if(runtime.pouchFeedback_.update(feedback,snapshot->deltaSeconds,pouch.hapticInterval))pulsePouchHaptic(pouch.hapticIntensity,runtime.reload_.supplyHand()==rock::api::Hand::Right);
        rock::api::hands::HeadPoseV1 head;Point viewer{};
        const bool headValid=runtime.hands_->getHeadPose(runtime.rock_.owner(),&head)==rock::api::Status::Ok&&head.valid&&
            head.sample.worldGeneration==snapshot->worldGeneration&&head.sample.skeletonGeneration==snapshot->skeletonGeneration&&
            head.sample.providerGeneration==snapshot->providerGeneration&&head.sample.frameIndex<=snapshot->frameIndex&&snapshot->frameIndex-head.sample.frameIndex<=1;
        if(headValid)std::copy_n(head.transform.translate,3,viewer.begin());
        runtime.updateAmmoHUD(*snapshot,headValid?&viewer:nullptr);
        runtime.updateMagazineHUD(*snapshot,headValid?&viewer:nullptr);
        runtime.updateMagazineRest(*snapshot);
        if(runtime.pouchVisible_) {
            const auto hint=snapshot->menuBlocking||snapshot->configBlocking?PouchHint::Paused:
                !runtime.reload_.canSupplyMagazine()?PouchHint::Unavailable:
                !runtime.pouchInside_?PouchHint::Outside:runtime.pouchFree_?PouchHint::Ready:PouchHint::Busy;
            runtime.pouchUI_.present(pouch,runtime.pouchWorld_,*snapshot,hint,runtime.pouchInside_,headValid?&viewer:nullptr);
        }else runtime.pouchUI_.hide();
        const bool failed=!runtime.magazineHands_.update(*snapshot,runtime.reload_.ownsMagazineHand()?runtime.reload_.supplyHand():rock::api::Hand::None,runtime.slide_.operatingHand());
        if(failed&&!runtime.magazineGripFailed_)spdlog::warn("Saved world-magazine grip rejected; released its visual/drive leases");
        runtime.magazineGripFailed_=failed;
        runtime.pouchReturn(*snapshot);
    }catch(...){runtime.magazineRest_.suspend(runtime.objectRest_,runtime.rock_.owner());runtime.clearMechanisms();runtime.hideMagazineHUD();runtime.magazineHands_.clear();runtime.pouch_.detach();runtime.pouchUI_.hide();runtime.faulted_=true;runtime.recoveryDelay_=.25f;spdlog::error("DIAMOND callback failed; preserving recorded ammunition and retrying through lifecycle admission");}
}
void Runtime::prepareSave() {
    auto lock=magazinePersistence_.pauseFrames();
    if(magazinePersistence_.ready()&&!reload_.captureForSave(slide_))spdlog::warn("Pre-save ammunition sample no longer matches bound weapon; retaining its completed instance state");
}
void Runtime::prepareLoad() {auto lock=magazinePersistence_.pauseFrames();native_casing::resetMotion();reset();}
void Runtime::hideMagazineHUD() noexcept {
    for(unsigned i=0;i<2;++i){magazineUI_[i].hide();native_magazine_hud::replace(i,0,false);}
}
void Runtime::updateMagazineRest(const rock::api::core::SnapshotV1& frame) {
    using namespace rock::api;
    if(!magazinePersistence_.ready()||!nativeReady_||!frame.providerReady||!frame.frikSkeletonReady){magazineRest_.suspend(objectRest_,rock_.owner());return;}
    if(frame.menuBlocking||frame.configBlocking||!(frame.lifecycleFlags&static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed)))return;
    std::array<std::uint32_t,2> held{},targeted{};bool handsReady=true;
    for(unsigned i=0;i<2;++i){const auto side=i?Hand::Left:Hand::Right;grab::HandInteractionStateV1 state;
        const auto status=grab_->v1_2.v1_1.v1.getHandInteractionStateV1(rock_.owner(),side,&state);
        const bool current=status==Status::Ok&&state.hand==side&&state.worldGeneration==frame.worldGeneration&&
            state.skeletonGeneration==frame.skeletonGeneration&&state.providerGeneration==frame.providerGeneration&&
            state.frameIndex<=frame.frameIndex&&frame.frameIndex-state.frameIndex<=1;
        if(current){held[i]=heldMagazineReference(frame,side,state);targeted[i]=state.targetFormId;}
        else handsReady=false;
        // Recovering a previously unseen magazine must not depend on the HUD
        // being visible or the viewer/head pose being available.
        std::uint32_t base{},rounds{};Transform world;Point center{};float radius{};
        if(held[i]&&NativeReload::worldMagazine(held[i],base,world,center,radius)) {
            if(const auto* type=magazineType(base))NativeReload::worldRounds(magazinePersistence_.ammo(),held[i],type->full,type->empty,type->capacity,rounds);
        }
    }
    // Do not turn missing/stale hand observations into permission to delete.
    if(!handsReady)return;
    const auto result=magazineRest_.update(objectRest_,rock_.owner(),frame,magazinePersistence_.ammo().world(),targeted);
    const auto expired=magazineRest_.expired();
    constexpr auto visual=static_cast<std::uint32_t>(core::LifecycleFlag::VisualWriteAllowed);
    if(expired&&(frame.lifecycleFlags&visual)&&NativeReload::expireEmptyMagazine(magazinePersistence_.ammo(),expired))
        spdlog::info("Empty dropped magazine expired after 10 seconds: ref={:08X}",expired);
    if(result!=Status::Ok&&result!=restIssue_)spdlog::warn("Magazine rest registration pending: ROCK status={}",static_cast<unsigned>(result));
    restIssue_=result;
}
void Runtime::updateMagazineHUD(const rock::api::core::SnapshotV1& frame,const Point* viewer) {
    using namespace rock::api;
    constexpr auto writes=static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed)|static_cast<std::uint32_t>(core::LifecycleFlag::VisualWriteAllowed);
    if(!viewer||!frame.providerReady||!frame.frikSkeletonReady||frame.menuBlocking||frame.configBlocking||
       (frame.lifecycleFlags&writes)!=writes||!magazinePersistence_.ready()||!nativeReady_){hideMagazineHUD();return;}
    const auto nativeTargets=native_magazine_hud::targets();std::uint32_t first{};bool firstHealthy{};
    for(unsigned i=0;i<2;++i) {
        grab::HandInteractionStateV1 held;
        const auto side=i?Hand::Left:Hand::Right;
        const auto heldReference=grab_->v1_2.v1_1.v1.getHandInteractionStateV1(rock_.owner(),side,&held)==Status::Ok?heldMagazineReference(frame,side,held):0;
        std::uint32_t chosen{},rounds{};const MagazineType* type{};Transform world;Point center{};float radius{};
        for(const auto reference:{heldReference}) {
            std::uint32_t base{};
            if(!reference||!NativeReload::worldMagazine(reference,base,world,center,radius))continue;
            const auto* found=magazineType(base);
            if(!found||!NativeReload::worldRounds(magazinePersistence_.ammo(),reference,found->full,found->empty,found->capacity,rounds))continue;
            type=found;chosen=reference;break;
        }
        bool healthy{};
        if(!chosen)magazineUI_[i].hide();
        else if(i&&chosen==first){magazineUI_[i].hide();healthy=firstHealthy;}
        else healthy=magazineUI_[i].present({rounds,false,true,true,type->capacity},looseMagazineHudPose(center,radius,*viewer));
        // Ground magazines have no label. Suppress only their exact native
        // rollover; no custom panel or ammo-ledger entry is created by aiming.
        std::uint32_t aimedBase{};Transform aimedWorld;Point aimedCenter{};float aimedRadius{};
        const bool aimedMagazine=nativeTargets[i].reference&&NativeReload::worldMagazine(nativeTargets[i].reference,aimedBase,aimedWorld,aimedCenter,aimedRadius)&&
            magazineType(aimedBase)!=nullptr;
        native_magazine_hud::replace(i,nativeTargets[i].handle,aimedMagazine&&(nativeTargets[i].reference!=heldReference||healthy));
        if(!i){first=chosen;firstHealthy=healthy;}
    }
}
void Runtime::samplePalms(const rock::api::core::SnapshotV1& frame) {
    using namespace rock::api;palms_={};hudPalms_={};
    if(!frame.providerReady||!frame.frikSkeletonReady||frame.menuBlocking||frame.configBlocking)return;
    std::array<collision::PlayerColliderDescriptorV1,collision::kMaxColliderDescriptors> colliders{};
    SampleV1 sample;std::uint32_t count{};
    if(collision_->getSample(rock_.owner(),&sample)!=Status::Ok||
        collision_->copyPlayerColliderDescriptorsV1(rock_.owner(),colliders.data(),static_cast<unsigned>(colliders.size()),&count)!=Status::Ok||count>colliders.size())return;
    const auto values=std::span(colliders).first(count);
    palms_[0]=palmSample(values,sample,frame,Hand::Right);palms_[1]=palmSample(values,sample,frame,Hand::Left);
    hudPalms_[0]=palmSample(values,sample,frame,Hand::Right,PalmSampleUse::Visual);
    hudPalms_[1]=palmSample(values,sample,frame,Hand::Left,PalmSampleUse::Visual);
}
void Runtime::updateAmmoHUD(const rock::api::core::SnapshotV1& frame,const Point* viewer) {
    using namespace rock::api;
    const auto report=[&](const char* reason){if(reason!=hudReason_&&(!hudReason_||frame.frameIndex<hudLogFrame_||frame.frameIndex-hudLogFrame_>=90)){hudReason_=reason;hudLogFrame_=frame.frameIndex;spdlog::info("Ammo HUD: {} weapon={:08X} frame={}",reason,slide_.weaponForm(),frame.frameIndex);}};
    const auto close=[&](const char* reason){ammoUI_.hide();native_ammo_hud::replace(false);report(reason);};
    if(!forms_||!reload_.bound()){hudAnchor_.clear();close("no active physical reload; native counter retained");return;}
    if(!frame.providerReady||!frame.frikSkeletonReady||frame.menuBlocking||frame.configBlocking||
        !(frame.lifecycleFlags&static_cast<unsigned>(core::LifecycleFlag::VisualWriteAllowed))){close("lifecycle paused; native counter retained");return;}
    if(!viewer){close("head pose unavailable; native counter retained");return;}
    Hand firing=Hand::None;
    if(weapon_->getPrimaryHandV1(rock_.owner(),&firing)!=Status::Ok||(firing!=Hand::Right&&firing!=Hand::Left)){close("firing hand unavailable; native counter retained");return;}
    const auto palm=firing==Hand::Right?0:1;
    weapon::EquippedWeaponGripStateV1 grip;
    constexpr auto required=static_cast<unsigned>(weapon::EquippedWeaponGripStateFlagV1::Valid)|
        static_cast<unsigned>(weapon::EquippedWeaponGripStateFlagV1::WeaponWorldValid);
    if(weapon_->getEquippedWeaponGripStateV1(rock_.owner(),&grip)!=Status::Ok||(grip.flags&required)!=required||
        grip.weaponGenerationKey!=checkedWeapon_||grip.weaponFormId!=slide_.weaponForm()||!validTransform(grip.weaponWorld)){close("weapon pose unavailable; native counter retained");return;}
    weapon::EquippedWeaponHandlingStateV1 handling;
    const bool attached=weapon_->getEquippedWeaponHandlingStateV1(rock_.owner(),&handling)==Status::Ok&&
        handling.weaponFormId==grip.weaponFormId&&handling.weaponGenerationKey==grip.weaponGenerationKey&&
        !(handling.runtimeFlags&static_cast<unsigned>(weapon::EquippedWeaponHandlingRuntimeFlagV1::PartCarryActive));
    const auto* anchor=hudAnchor_.update(grip.weaponGenerationKey,firing,grip.weaponWorld,hudPalms_[palm]?&*hudPalms_[palm]:nullptr,attached);
    if(!anchor){close("waiting for attached firing-palm pose; native counter retained");return;}
    if(!pouchConfig_){close("settings unavailable");return;}
    const auto pose=weaponHudPose(grip.weaponWorld,*anchor,*viewer,pouchConfig_->ammoHudOffset);
    const bool replacement=ammoUI_.present(reload_.ammo(),pose);
    const bool suppression=native_ammo_hud::replace(replacement);
    report(!replacement?"replacement unavailable; native counter retained":!suppression?"replacement ready; native visibility hook unavailable":
        pose.opacity>0?"replacement visible; native suppression requested":"inspection fade; native suppression requested");
}
rock::api::stash_conversion::Result ROCK_CALL Runtime::convertStash(std::uint32_t reference,std::uint32_t base,void* context) noexcept {
    using namespace rock::api::stash_conversion;
    if(!context)return {Decision::Reject};
    auto& self=*static_cast<Runtime*>(context);
    // Recognize the base even when saving/locking prevents a transaction: never
    // let an owned magazine fall through into ordinary inventory activation.
    if(!self.magazineType(base))return {Decision::Pass};
    auto lock=self.magazinePersistence_.frameLock();if(!lock)return {Decision::Reject};
    try{return self.returnMagazine(reference,base);}catch(...){self.magazinePersistence_.ammo().available=false;return {Decision::Reject};}
}
rock::api::stash_conversion::Result Runtime::returnMagazine(std::uint32_t reference,std::uint32_t base) {
    using namespace rock::api::stash_conversion;
    auto& ledger=magazinePersistence_.ammo();if(!nativeReady_||!magazinePersistence_.ready())return {Decision::Reject};
    const auto* type=magazineType(base);
    if(!type)return {Decision::Pass};
    auto* ref=RE::TESForm::GetFormByID<RE::TESObjectREFR>(reference);
    if(!ref||ref->IsDeleted()||ref->IsDisabled()||!ref->GetObjectReference()||ref->GetObjectReference()->formID!=base)return {Decision::Reject};
    std::uint32_t rounds{};
    if(!NativeReload::worldRounds(ledger,reference,type->full,type->empty,type->capacity,rounds))return {Decision::Reject};
    // Version-one saves did not record a cartridge form. Resolve it only through
    // the exactly compatible equipped magazine; never use an unrelated weapon.
    reload_.resolveMagazineAmmo(reference);
    auto* saved=ledger.find(reference);if(!saved)return {Decision::Reject};
    const auto ammo=saved->ammoForm;
    if(rounds&&!ammo){spdlog::warn("Magazine return needs ammunition identity ref={:08X}; equip its matching weapon once",reference);return {Decision::Reject};}
    if(!reload_.releaseMagazineForReturn(reference))return {Decision::Reject};
    RE::NiPointer<RE::TESObjectREFR> retain{ref};
    saved->rounds=0; // Reserve the payload before native inventory notifications.
    if(!reserve::give(ammo,rounds)){saved->rounds=rounds;ledger.available=false;return {Decision::Reject};}
    ledger.remove(reference);ref->Disable();ref->SetWantsDelete(true);
    spdlog::info("Magazine ammunition returned ref={:08X} ammo={:08X} rounds={} reserve={}",reference,ammo,rounds,reserve::count(ammo));
    return {Decision::Consumed,ammo,rounds};
}
void Runtime::pouchReturn(const rock::api::core::SnapshotV1& frame) {
    using namespace rock::api;
    const bool generations=returnWorld_==frame.worldGeneration&&returnSkeleton_==frame.skeletonGeneration;
    returnWorld_=frame.worldGeneration;returnSkeleton_=frame.skeletonGeneration;
    const auto writes=static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed);
    if(!generations||!pouchVisible_||!frame.providerReady||frame.menuBlocking||frame.configBlocking||!(frame.lifecycleFlags&writes)){returnCandidate_={};return;}
    for(unsigned i=0;i<2;++i) {
        const auto hand=i?Hand::Left:Hand::Right;
        grab::HandInteractionStateV1 state;
        if(!palms_[i]||grab_->v1_2.v1_1.v1.getHandInteractionStateV1(rock_.owner(),hand,&state)!=Status::Ok){returnCandidate_[i]=0;continue;}
        const auto observed=heldMagazineReference(frame,hand,state);
        grab::v1_3::HeldObjectPose live;
        const auto heldStatus=grab_->getHeldObjectPose(rock_.owner(),hand,&live);
        const auto held=heldStatus==Status::Ok?live.referenceFormId:observed;
        const auto candidate=pouchReleasedReference(returnCandidate_[i],held,heldStatus);
        if(!candidate)continue;
        const auto& palm=*palms_[i];
        const bool inside=insidePouch(pouch_.config(),pouchWorld_,{palm.translate[0],palm.translate[1],palm.translate[2]});
        if(magazinePersistence_.ammo().find(candidate))spdlog::info("Pouch release observed ref={:08X} hand={} inside={}",candidate,static_cast<unsigned>(hand),inside);
        if(!inside)continue;
        const auto peer=i?Hand::Right:Hand::Left;grab::v1_3::HeldObjectPose other;
        const auto peerStatus=grab_->getHeldObjectPose(rock_.owner(),peer,&other);
        if((peerStatus==Status::Ok&&other.referenceFormId==candidate)||(peerStatus!=Status::Ok&&peerStatus!=Status::HandUnavailable))continue;
        auto* ref=RE::TESForm::GetFormByID<RE::TESObjectREFR>(candidate);auto* base=ref?ref->GetObjectReference():nullptr;
        if(base) {
            const auto result=returnMagazine(candidate,base->formID);
            spdlog::info("Pouch magazine return ref={:08X} hand={} decision={} rounds={}",candidate,static_cast<unsigned>(hand),static_cast<unsigned>(result.decision),result.count);
        }
    }
}
bool Runtime::pouchInput(const rock::api::core::SnapshotV1& frame) {
    using namespace rock::api;
    pouchAvailable_=pouchVisible_=pouchInside_=pouchFree_=false;
    if(const auto config=pouchSettings_.take()) {
        pouchConfig_=config;pouchNeedsConfigure_=true;
    }
    const auto visual=static_cast<std::uint32_t>(core::LifecycleFlag::VisualWriteAllowed);
    if(resetPending_||!frame.providerReady||!frame.frikSkeletonReady||!(frame.lifecycleFlags&visual)) {
        pouch_.detach();pouchPress_.reset();return false;
    }
    if(pouchNeedsConfigure_&&pouchConfig_) {
        const auto& config=pouchConfig_;pouch_.configure(*config);pouchNeedsConfigure_=false;pouchFeedback_.reset();
        spdlog::info("DIAMOND settings applied on frame {}: position=({:.2f},{:.2f},{:.2f}) scale={:.2f} pickupHalf=({:.2f},{:.2f},{:.2f}) hudRightUpOut=({:.2f},{:.2f},{:.2f})",frame.frameIndex,
            config->chestLocal.translate[0],config->chestLocal.translate[1],config->chestLocal.translate[2],config->chestLocal.scale,
            config->grabHalfExtents[0],config->grabHalfExtents[1],config->grabHalfExtents[2],
            config->ammoHudOffset[0],config->ammoHudOffset[1],config->ammoHudOffset[2]);
    }
    pouchVisible_=pouch_.update(frame.skeletonGeneration,pouchWorld_);
    const auto writes=static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed)|static_cast<std::uint32_t>(core::LifecycleFlag::VisualWriteAllowed);
    if(frame.menuBlocking||frame.configBlocking||(frame.lifecycleFlags&writes)!=writes) {
        pouchPress_.reset();return false;
    }
    if(!reload_.selectMagazineHand(frame)){pouchPress_.reset();return false;}
    const auto supply=reload_.supplyHand();const auto palm=supply==Hand::Left?1:0;
    if(pouchHand_!=supply){pouchPress_.reset();pouchHand_=supply;}
    input::RawWandButtonStateV1 grab;grab::HandInteractionStateV1 interaction;
    const bool available=pouchVisible_&&palms_[palm]&&
        input_->v1_3.v1_2.v1_1.v1.getRawWandButtonStateV1(rock_.owner(),supply,2,&grab)==Status::Ok&&grab.available;
    const bool inside=available&&insidePouch(pouch_.config(),pouchWorld_,{palms_[palm]->translate[0],palms_[palm]->translate[1],palms_[palm]->translate[2]});
    const bool free=inside&&grab_->v1_2.v1_1.v1.getHandInteractionStateV1(rock_.owner(),supply,&interaction)==Status::Ok&&
        interaction.worldGeneration==frame.worldGeneration&&interaction.skeletonGeneration==frame.skeletonGeneration&&interaction.providerGeneration==frame.providerGeneration&&
        interaction.frameIndex<=frame.frameIndex&&frame.frameIndex-interaction.frameIndex<=1&&pouchHandFree(interaction);
    pouchAvailable_=free&&reload_.canSupplyMagazine()&&(supply==Hand::Left||reload_.supportsRightMagazine());
    pouchInside_=inside;pouchFree_=free;
    return pouchPress_.update(available,grab.held!=0,inside,pouchAvailable_);
}
void Runtime::claimPhysicalReload(const rock::api::core::SnapshotV1& frame) {
    auto* player=RE::PlayerCharacter::GetSingleton();
    auto* data=player&&player->currentProcess?player->currentProcess->middleHigh:nullptr;
    auto* item=data&&!data->equippedItems.empty()?data->equippedItems[0].item.object:nullptr;
    const auto weapon=item?item->formID:0;
    const auto pack=std::find_if(catalog_.begin(),catalog_.end(),[&](const auto& entry){return entry.forms.acceptsWeapon(weapon);});
    rock::api::weapon::EquippedWeaponStateV1 published;
    const bool fallback=checkedWeapon_&&!profile_&&
        weapon_->getEquippedWeaponStateV1(rock_.owner(),&published)==rock::api::Status::Ok&&
        published.weaponFormId==weapon&&published.weaponGenerationKey==checkedWeapon_;
    if(!nativeReady_||!magazinePersistence_.ready()||!frame.providerReady||frame.menuBlocking||frame.configBlocking||!weapon||pack==catalog_.end()||fallback) {
        (void)physical_->clear(paperOwner_);return;
    }
    paper::physical_reload::v3::Request request;
    request.weaponFormId=weapon;request.observedFrame=frame.frameIndex;
    request.worldGeneration=frame.worldGeneration;request.skeletonGeneration=frame.skeletonGeneration;
    request.rockProviderGeneration=frame.providerGeneration;
    const bool manual=profile_&&pack_==&pack->pack?profile_->mechanism==Mechanism::ManualBolt:
        !pack->pack.variants.empty()&&std::all_of(pack->pack.variants.begin(),pack->pack.variants.end(),
            [](const auto& variant){return variant.profile.mechanism==Mechanism::ManualBolt;});
    if(manual)request.flags=static_cast<std::uint32_t>(paper::physical_reload::v3::Flag::ManualCycle);
    const auto result=physical_->acquire(paperOwner_,&request);
    if(result!=paper::api::PaperResultV1::Ok)report(18,"early physical reload ownership unavailable");
}
void Runtime::frame(const rock::api::core::SnapshotV1& snapshot) {
    using namespace rock::api;
    if(resetPending_||cleanupPending_){clearMechanisms();resetPending_=false;if(cleanupPending_)return;}
    if(!magazinePersistence_.ready()){clearMechanisms();checkedWeapon_=checkedComposition_=0;report(17,"magazine ammunition persistence unavailable");return;}
    if(catalog_.empty()){report(0,"no valid weapon packs; no interaction authority acquired");return;}
    const auto writes=static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed)|static_cast<std::uint32_t>(core::LifecycleFlag::VisualWriteAllowed);
    if(!snapshot.providerReady||!snapshot.frikSkeletonReady||snapshot.menuBlocking||snapshot.configBlocking||(snapshot.lifecycleFlags&writes)!=writes){
        if(reported_!=1)spdlog::info("Reload lifecycle suspended: frame={} ready={} skeleton={} menu={} config={} flags={:08X} reason={}",
            snapshot.frameIndex,snapshot.providerReady,snapshot.frikSkeletonReady,snapshot.menuBlocking,snapshot.configBlocking,snapshot.lifecycleFlags,static_cast<unsigned>(snapshot.lastLifecycleReason));
        clearMechanisms();
        checkedWeapon_=checkedComposition_=0;report(1,"suspended by lifecycle/menu");return;
    }
    if(world_!=snapshot.worldGeneration||skeleton_!=snapshot.skeletonGeneration||provider_!=snapshot.providerGeneration){
        clearMechanisms();
        checkedWeapon_=checkedComposition_=0;world_=snapshot.worldGeneration;skeleton_=snapshot.skeletonGeneration;provider_=snapshot.providerGeneration;
    }
    weapon::EquippedWeaponStateV1 equipped;
    const auto drawn=static_cast<std::uint32_t>(weapon::EquippedWeaponStateFlagV1::Valid)|static_cast<std::uint32_t>(weapon::EquippedWeaponStateFlagV1::WeaponDrawn);
    if(weapon_->getEquippedWeaponStateV1(rock_.owner(),&equipped)!=Status::Ok||
        (equipped.flags&drawn)!=drawn){
        clearMechanisms();
        checkedWeapon_=checkedComposition_=0;report(2,"supported weapon is not equipped");return;
    }
    if(std::none_of(catalog_.begin(),catalog_.end(),[&](const auto& value){return value.forms.acceptsWeapon(equipped.weaponFormId);})) {clearMechanisms();pack_=nullptr;forms_=nullptr;checkedWeapon_=checkedComposition_=0;report(2,"equipped weapon record has no authored reload");return;}
    weapon::WeaponCompositionStateV1 composition;
    if(weapon_->getWeaponCompositionStateV1(rock_.owner(),&composition)!=Status::Ok||
        composition.weaponGenerationKey!=equipped.weaponGenerationKey||!composition.compositionSignature){clearMechanisms();checkedWeapon_=0;report(4,"waiting for weapon composition");return;}
    SampleV1 partsSample;
    if(parts_->getSample(rock_.owner(),&partsSample)!=Status::Ok){clearMechanisms();checkedWeapon_=0;report(4,"waiting for weapon-part publication");return;}
    if(recovering_&&(recoveryWeapon_!=equipped.weaponFormId||recoveryGeneration_!=equipped.weaponGenerationKey)){
        recovering_=false;recoveryDelay_=recoveryInterval_=0;
    }
    if(recovering_){
        (void)reload_.guardRecovery(snapshot,equipped.weaponFormId,equipped.weaponGenerationKey,profile_&&profile_->mechanism==Mechanism::ManualBolt);
        recoveryDelay_=std::max(0.f,recoveryDelay_-std::clamp(snapshot.deltaSeconds,0.f,.1f));
        if(recoveryDelay_>0)return;
    }
    if(checkedWeapon_==composition.weaponGenerationKey&&checkedComposition_==composition.compositionSignature&&checkedCollision_==partsSample.collisionGeneration){
        const bool fullReload=reload_.bound(),wasBound=slide_.bound();const auto update=fullReload?reload_.update(snapshot,slide_,pouchGrab_,hudPalms_[1]?&*hudPalms_[1]:nullptr,hudPalms_[0]?&*hudPalms_[0]:nullptr,palms_[1]?&*palms_[1]:nullptr,palms_[0]?&*palms_[0]:nullptr):slide_.update(snapshot);reportSlide(update);
        if(fullReload&&update.event==SlideEvent::Failed){recover(snapshot,equipped);return;}
        if((wasBound||update.event==SlideEvent::Cancelled)&&!slide_.bound())checkedWeapon_=0;
        if(fullReload&&recovering_){recovering_=false;recoveryInterval_=0;spdlog::info("Reload recovered automatically weapon={:08X}",equipped.weaponFormId);}
        return;
    }
    clearMechanisms();
    if(cleanupPending_)return;
    std::array<weapon::WeaponCompositionEntryV1,weapon::kMaxCompositionEntries> entries;
    std::uint32_t count{};
    if(weapon_->copyWeaponCompositionEntriesV1(rock_.owner(),entries.data(),static_cast<std::uint32_t>(entries.size()),&count)!=Status::Ok||count>entries.size())return;
    const auto selection=selectContentVariant(catalog_,composition,std::span(entries).first(count),sameMovingModel);
    if(selection.ambiguous)spdlog::warn("Reload packs {} and {} both claim weapon={:08X}; the newer pack {} is used",
        catalog_[selection.index].packId,catalog_[selection.ignored].packId,equipped.weaponFormId,catalog_[selection.index].packId);
    const int selected=selection.variant;
    if(selected<0){
        profile_=nullptr;checkedWeapon_=composition.weaponGenerationKey;checkedComposition_=composition.compositionSignature;checkedCollision_=partsSample.collisionGeneration;
        report(5,"no compatible magazine or moving-part configuration");
        spdlog::info("Reload admission rejected weapon={:08X} generation={} reason={} part={:08X}; nonmoving accessories are not selectors",equipped.weaponFormId,equipped.weaponGenerationKey,
            admissionReasonName(selection.diagnostic.reason),selection.diagnostic.record);
        for(const auto& entry:std::span(entries).first(count)) {
            const auto* mod=RE::TESForm::GetFormByID<RE::BGSMod::Attachment::Mod>(entry.omodFormId);
            spdlog::info("Equipped mod {:08X} attachPoint={:08X} flags={} model={}",entry.omodFormId,entry.attachPointFormId,entry.flags,mod&&mod->model.c_str()?mod->model.c_str():"");
        }
        recovering_=false;return;
    }
    const auto* selectedWeapon=&catalog_[selection.index];pack_=&selectedWeapon->pack;forms_=&selectedWeapon->forms;
    profile_=&pack_->variants[static_cast<std::size_t>(selected)].profile;
    if(std::none_of(entries.begin(),entries.begin()+count,[&](const auto& e){return (e.flags&1)&&!(e.flags&2)&&e.omodFormId==forms_->variants[selected].receiver;})) {
        const bool compatible=std::any_of(entries.begin(),entries.begin()+count,[&](const auto& e){return (e.flags&1)&&!(e.flags&2)&&sameMovingModel(e.omodFormId,forms_->variants[selected].receiver);});
        spdlog::info("Receiver admitted through {} using authored receiver {:08X}",compatible?"matching physical model":"standard receiver policy",forms_->variants[selected].receiver);
    }
    std::uint32_t copied{},total{};
    if(parts_->copySources(rock_.owner(),equipped.weaponGenerationKey,sources_.data(),static_cast<std::uint32_t>(sources_.size()),&copied,&total)!=Status::Ok||
        !copied||copied!=total||copied>sources_.size()){report(6,"waiting for complete native source catalog");return;}
    checkedWeapon_=composition.weaponGenerationKey;checkedComposition_=composition.compositionSignature;checkedCollision_=partsSample.collisionGeneration;
    spdlog::info("Selected slide profile={} receiver={:08X} magazine={:08X} followers={} samples={}",profile_->recipeId,
        forms_->variants[selected].receiver,forms_->variants[selected].magazine,profile_->slideTracks.size(),profile_->frames);
    const auto resolved=bindSlideSources(*profile_,equipped.weaponFormId,equipped.weaponGenerationKey,std::span(sources_).first(copied));
    if(resolved.status!=SourceBindingStatus::Ready) {
        report(7,"native slide binding incomplete; control remains inactive");
        const auto requested=resolved.status==SourceBindingStatus::MissingFrame?profile_->framePath:
            resolved.failedTrack<profile_->tracks.size()?profile_->tracks[resolved.failedTrack].runtimePath:std::string{};
        spdlog::warn("Slide sources status={} reason={} requested={} matches={} failedTrack={} colliders={} catalog={}",
            static_cast<unsigned>(resolved.status),sourceMatchReasonName(resolved.sourceMatch.reason),requested,resolved.sourceMatch.matches,resolved.failedTrack,resolved.count,copied);
        if(!recovering_)for(std::uint32_t n=0;n<copied;++n)spdlog::info("Source key={} parent={} body={} name={}",sources_[n].sourceKey,sources_[n].parentKey,sources_[n].bodyId,sources_[n].name);
        recover(snapshot,equipped);return;
    }
    SlideBinding binding;binding.generation=equipped.weaponGenerationKey;binding.weaponForm=equipped.weaponFormId;
    binding.anchorKey=resolved.anchor;binding.trackKeys=resolved.tracks;
    for(const auto i:profile_->slideTracks)spdlog::info("Slide follower {} -> source {}",profile_->tracks[i].runtimePath,binding.trackKeys[i]);
    if(profile_->mechanism==Mechanism::ManualBolt&&!casingReady_){report(16,"manual bolt casing event unavailable; weapon authority not acquired");return;}
    const auto& targets=resolved.targets;const auto targetCount=resolved.count;
    const auto status=slide_.bind(*profile_,binding,std::span(targets).first(targetCount));
    if(status!=Status::Ok){report(11,"slide grab target admission failed");spdlog::warn("Slide bind status={} colliders={}",static_cast<unsigned>(status),targetCount);recover(snapshot,equipped);return;}
    if(profile_->grabPoints){
        spdlog::info("Operating grab locations registered: points={} source={} generation={}; whole-part acquisition disabled",profile_->grabPoints->size(),binding.trackKeys[profile_->slideTrack],binding.generation);
        for(const auto& point:*profile_->grabPoints)spdlog::info("Grab location '{}' xyz=({:.4f},{:.4f},{:.4f}) radius={:.2f} hands={}",point.name,point.position[0],point.position[1],point.position[2],point.radius,point.hands);
    }
    bool accepted=true;
    for(const auto& target:std::span(targets).first(targetCount)) {
        weaponparts::WeaponPartResolutionQueryV1 query;query.weaponGenerationKey=binding.generation;query.sourceKey=target.sourceKey;query.bodyId=target.bodyId;
        weaponparts::WeaponPartResolutionResultV1 resolution;
        const auto result=parts_->queryWeaponPartTargetResolutionV1(rock_.owner(),&query,&resolution);
        const bool won=result==Status::Ok&&resolution.matched&&resolution.winningOwnerToken==rock_.owner()&&resolution.groupId==1&&resolution.grabMode==weaponparts::WeaponPartGrabModeV1::AttachOnly;
        spdlog::info("Slide target source={} body={} status={} matched={} owner={} group={} mode={} accepted={}",
            target.sourceKey,target.bodyId,static_cast<unsigned>(result),resolution.matched,resolution.winningOwnerToken,resolution.groupId,static_cast<unsigned>(resolution.grabMode),won);
        accepted=accepted&&won;
    }
    if(!accepted){report(12,"ROCK did not grant every slide grab target");recover(snapshot,equipped);return;}
    const auto& magazineRecord=pack_->variants[static_cast<std::size_t>(selected)].magazine;
    const auto& magazines=selectedWeapon->magazines;const auto& sounds=selectedWeapon->sounds;
    const auto magazine=std::find_if(magazines.begin(),magazines.end(),[&](const auto& value){return value.record==magazineRecord;});
    if(magazine!=magazines.end()) {
        boundMagazine_=*magazine;
        if(profile_->feed) {
            boundMagazine_->unitLoading=profile_->feed->unitLoading;
            boundMagazine_->tubeFeed=profile_->feed->tubeFeed;
            boundMagazine_->loadWhileClosed=profile_->feed->loadWhileClosed;
        }
        const auto sound=std::find_if(sounds.begin(),sounds.end(),[&](const auto& value){return value.weapon==pack_->weapon&&value.magazine==magazineRecord;});
        if(!nativeReady_||!reload_.bind(*boundMagazine_,binding,std::span(sources_).first(copied),sound==sounds.end()?nullptr:&*sound,profile_->openBolt,profile_->mechanism)) {
            // One dump per binding attempt, like operating-source rejection.
            // Preserve the real ancestry when a native clone cannot be built.
            if(!recovering_)for(std::uint32_t n=0;n<copied;++n)spdlog::info("Reload source key={} parent={} body={} name={}",sources_[n].sourceKey,sources_[n].parentKey,sources_[n].bodyId,sources_[n].name);
            report(13,"reload scene/native binding failed; retrying native scene admission");recover(snapshot,equipped);return;
        }
        slide_.externalControl(true);
    }else spdlog::info("No authored left-hand magazine grip; retaining slide-only behavior for {:06X}",magazineRecord.localId);
    spdlog::info("Weapon reload ready: operatingColliders={} followers={} authoringFrame={}",targetCount,profile_->slideTracks.size(),binding.anchorKey);
    report(8,"slide grab and full follower motion ready");
    const bool fullReload=reload_.bound();
    const auto update=fullReload?reload_.update(snapshot,slide_,pouchGrab_,hudPalms_[1]?&*hudPalms_[1]:nullptr,hudPalms_[0]?&*hudPalms_[0]:nullptr,palms_[1]?&*palms_[1]:nullptr,palms_[0]?&*palms_[0]:nullptr):slide_.update(snapshot);reportSlide(update);
    if(fullReload&&update.event==SlideEvent::Failed){recover(snapshot,equipped);return;}
    if(fullReload&&recovering_){recovering_=false;recoveryInterval_=0;spdlog::info("Reload recovered automatically weapon={:08X}",equipped.weaponFormId);}
}
}
