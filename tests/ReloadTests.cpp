#include "ReloadDriver.h"
#include "Admission.h"
#include "GrabLocations.h"
#include "LiveRoundMotion.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
#include <spdlog/spdlog.h>

namespace test {
using namespace rock::api;
core::SnapshotV1 frame;

weapon::EquippedWeaponStateV1 weapon;
Transform hand;
std::uint64_t gripSequence=1;
std::uint32_t rounds=2,shells{},drives{};
std::uint32_t liveRounds{},spentCases{},ejectionCount{};
bool failEject{},restoreSpent{};
unsigned contactQueries{};
Status ROCK_CALL loadingContact(OwnerToken,const weaponparts::WeaponContactQuery* query,weaponparts::WeaponContactResult*) noexcept {assert(query->radiusGame==1);++contactQueries;return Status::NotReady;}
bool restoreRecordedAmmo{};
Status guideResult=Status::Ok;
bool mountedGrip{},magGripHeld{},mountedTargets{},slideTargets{},retainedDrop{},loadingDriven{};
Hand mountedSide=Hand::Left;
unsigned naturalGrabMode{},forceGrabRequests{};
std::uint64_t physicalGripSequence=9;
Transform displayedHand;
bool authoredHandLease{};
std::uint64_t authoredHandExpiry{};
float retainedDistance{};
bool busy{},grip{},paperLease{},inputLease{},leftGate{},rightGate{},reservation{},poseLease{},absent{},carried{},failFill{};
bool reloadHeld{},leftHeld{},rawAvailable=true;
bool tapArmed{},tapHeld{};float tapSeconds{};std::uint64_t taps{};
bool triggerHeld{};
std::vector<std::uint32_t> playedSounds;
std::uint32_t heldReference{},nextReference=1000,spawned{},consumed{},dropped{};
std::map<std::uint32_t,Transform> references;
std::map<std::uint32_t,std::uint32_t> magazineRounds;
const diamond::MagazineProfile* boundMagazine{};
std::uint32_t dropRounds{},lastDroppedReference{},savedRounds{},savedFlags{};
grab::InteractionCommandResultV1 command;
unsigned commandWait{},dropFrames{};
bool guideLease{},blocked{},contactLease{},denyContacts{};
bool installedCollisionSuppressed{},denyInstalledCollision{};
bool parkedMagazineExpected{};
std::uint64_t installedCollisionExpiry{};
std::uint64_t contactExpiry{};
std::uint32_t staleHeldReference{};
Transform physicalTarget;
Hand capturedHand=Hand::None,gripHand=Hand::Left;
Hand primaryHand=Hand::Right,magazineSide=Hand::Left;
bool eitherHandScenario{};
bool rifleMechanism{};
std::uint32_t expectedPhysicalFlags{};
std::array<Transform,64> driven;
paper::api::PaperResultV1 paperResult=paper::api::PaperResultV1::Ok;
animation::HandVisualAuthorityRequestV1 pose;
Status ROCK_CALL targets(OwnerToken owner,const weaponparts::WeaponPartTargetV1* values,std::uint32_t count) noexcept{if(owner==3){assert(count&&values[0].groupId==2);mountedTargets=true;}else slideTargets=true;return Status::Ok;}
Status ROCK_CALL clearTargets(OwnerToken owner) noexcept{if(owner==3){mountedTargets=false;mountedGrip=false;}else slideTargets=false;return Status::Ok;}
Status ROCK_CALL registerPoints(OwnerToken owner,const weaponparts::v1_3::GrabPoint* points,std::uint32_t count) noexcept {
    assert(count>0&&count<=32);for(unsigned i=0;i<count;++i)assert(points[i].sourceKey>=100&&points[i].weaponGenerationKey==11&&points[i].groupId==(owner==3?2u:1u));
    assert(owner!=3); // Magazine acquisition uses source-body contact, not authored points.
    return Status::Ok;
}
Status ROCK_CALL drive(OwnerToken owner,const weaponparts::WeaponPartDriveTargetV1* values,std::uint32_t n) noexcept{if(owner==3){assert(n==1&&values[0].groupId==2&&values[0].sourceKey==801);loadingDriven=true;return Status::Ok;}assert(paperLease);drives=n;for(unsigned i=0;i<n;++i)driven[i]=values[i].targetTransform;return Status::Ok;}
Status ROCK_CALL clearDrive(OwnerToken owner) noexcept{if(owner==3){loadingDriven=false;return Status::Ok;}drives=0;return Status::Ok;}
Status ROCK_CALL results(OwnerToken owner,weaponparts::WeaponPartDriveApplicationResultV1* out,std::uint32_t,std::uint32_t* n) noexcept {
    *n=drives;for(std::uint32_t i=0;i<drives;++i){out[i]={};out[i].ownerToken=owner;out[i].groupId=1;out[i].weaponGenerationKey=weapon.weaponGenerationKey;out[i].frameIndex=frame.frameIndex;out[i].result=weaponparts::WeaponPartDriveApplicationV1::Applied;}return Status::Ok;
}
Status ROCK_CALL readWeapon(OwnerToken,weapon::EquippedWeaponStateV1* out) noexcept{*out=weapon;return Status::Ok;}
Status ROCK_CALL primary(OwnerToken,Hand* out) noexcept{*out=primaryHand;return Status::Ok;}
Status ROCK_CALL source(OwnerToken,std::uint64_t generation,std::uint64_t key,weaponparts::SourcePoseV1* out) noexcept{*out={};out->weaponGenerationKey=generation;out->sourceKey=key;out->world=out->weaponRootLocal=diamond::transform(diamond::Pose{});return Status::Ok;}
Status ROCK_CALL readGrip(OwnerToken owner,Hand h,weaponparts::WeaponPartGripStateV1* out) noexcept {
    if(mountedTargets&&mountedGrip&&h==mountedSide){*out={};out->active=out->attachOnly=1;out->hand=h;out->gripSequence=55;out->weaponGenerationKey=11;out->providerOwnerToken=3;out->providerGroupId=2;return Status::Ok;}
    *out={};if(grip&&h==gripHand){out->active=out->attachOnly=1;out->hand=h;out->gripSequence=gripSequence;out->weaponGenerationKey=weapon.weaponGenerationKey;out->providerOwnerToken=owner;out->providerGroupId=1;}return Status::Ok;
}
Status ROCK_CALL readHand(OwnerToken,Hand h,hands::HandFrameV1* out) noexcept {
    *out={};out->flags=1;out->hand=h;out->transform=hand;out->frameIndex=frame.frameIndex;out->worldGeneration=frame.worldGeneration;out->skeletonGeneration=frame.skeletonGeneration;out->providerGeneration=frame.providerGeneration;return Status::Ok;
}
Status ROCK_CALL suppress(OwnerToken,const input::HandInputSuppressionRequestV1* value) noexcept{(value->hand==Hand::Left?leftGate:rightGate)=true;return Status::Ok;}
Status ROCK_CALL clearGate(OwnerToken,Hand h) noexcept{(h==Hand::Left?leftGate:rightGate)=false;return Status::Ok;}
Status ROCK_CALL sample(OwnerToken,SampleV1* s) noexcept{*s={};s->frameIndex=frame.frameIndex;s->worldGeneration=frame.worldGeneration;s->skeletonGeneration=frame.skeletonGeneration;s->providerGeneration=frame.providerGeneration;return Status::Ok;}
Status ROCK_CALL capture(OwnerToken,const input::v1_3::ReloadGestureRequest* request) noexcept{
    assert(request->hand==primaryHand);if(!inputLease){tapArmed=rawAvailable&&!reloadHeld;tapHeld=false;tapSeconds=0;}
    capturedHand=request->hand;inputLease=true;rightGate=(request->flags&1)!=0;return Status::Ok;
}
Status ROCK_CALL clearCapture(OwnerToken) noexcept{inputLease=rightGate=false;capturedHand=Hand::None;return Status::Ok;}
Status ROCK_CALL button(OwnerToken owner,input::v1_3::ReloadGestureState* s) noexcept{*s={};s->active=inputLease;s->owner=owner;s->hand=capturedHand;s->tapSequence=taps;return Status::Ok;}
Status ROCK_CALL rawButton(OwnerToken,Hand h,std::uint32_t id,input::RawWandButtonStateV1* s) noexcept {
    assert(id==2||id==7||id==33);*s={};s->available=rawAvailable;s->held=id==2?(h==magazineSide&&magGripHeld):id==33?triggerHeld:h==Hand::Right?reloadHeld:leftHeld;s->sampleSequence=frame.frameIndex;
    s->availabilityReason=rawAvailable?input::InputAvailabilityReasonV1::Available:input::InputAvailabilityReasonV1::BlockingMenu;return Status::Ok;
}
Status ROCK_CALL interaction(OwnerToken,Hand h,grab::HandInteractionStateV1* s) noexcept {
    carried=heldReference!=0;
    const auto observed=staleHeldReference?staleHeldReference:heldReference;
    *s={};s->hand=h;s->flags=1|((busy||observed)?8:0);s->phase=(busy||observed)?grab::HandInteractionPhaseV1::Holding:grab::HandInteractionPhaseV1::Idle;s->frameIndex=frame.frameIndex;s->worldGeneration=frame.worldGeneration;s->skeletonGeneration=frame.skeletonGeneration;s->providerGeneration=frame.providerGeneration;
    s->targetFormId=observed;s->primaryBodyId=observed?1:0x7fffffff;s->heldBodyCount=observed?1:0;s->gripSequence=9;
    if(reservation&&!observed&&lastDroppedReference){s->phase=grab::HandInteractionPhaseV1::Selecting;s->flags|=8;s->targetFormId=lastDroppedReference;}
    if(eitherHandScenario&&h!=magazineSide) {
        s->flags=1|static_cast<unsigned>(grab::HandInteractionFlagV1::PartCarry);
        s->phase=grab::HandInteractionPhaseV1::Holding;s->targetFormId=weapon.weaponFormId;s->heldBodyCount=0;
    }
    return Status::Ok;
}
Status ROCK_CALL forceGrab(OwnerToken,const grab::ForceGrabRequestV1* request,std::uint64_t* id) noexcept {
    assert(request->hand==magazineSide&&references.contains(request->targetFormId));
    ++forceGrabRequests;
    command={};command.commandId=*id=100;command.targetFormId=request->targetFormId;command.kind=grab::InteractionCommandKindV1::ForceGrab;
    command.state=grab::InteractionCommandStateV1::Queued;commandWait=2;return Status::RequestQueued;
}
Status ROCK_CALL forceRelease(OwnerToken,const grab::ForceReleaseRequestV1* request,std::uint64_t* id) noexcept {
    assert(request->targetFormId==heldReference&&(request->flags&2));
    command={};command.commandId=*id=101;command.targetFormId=request->targetFormId;command.kind=grab::InteractionCommandKindV1::ForceRelease;
    command.state=grab::InteractionCommandStateV1::Queued;commandWait=2;return Status::RequestQueued;
}
Status ROCK_CALL result(OwnerToken,std::uint64_t id,grab::InteractionCommandResultV1* out) noexcept {assert(id==command.commandId);*out=command;return Status::Ok;}
Status ROCK_CALL cancel(OwnerToken,std::uint64_t) noexcept {commandWait=0;if(command.state==grab::InteractionCommandStateV1::Queued){command.state=grab::InteractionCommandStateV1::Cancelled;return Status::Ok;}return Status::RequestNotFound;}
Status ROCK_CALL reserve(OwnerToken,const grab::OffhandReservationRequestV1* value) noexcept {assert(value->reservation==grab::OffhandReservation::ReloadReserved);reservation=true;return Status::Ok;}
Status ROCK_CALL releaseReservation(OwnerToken) noexcept {reservation=false;return Status::Ok;}
Status ROCK_CALL authoredHand(OwnerToken owner,const touch::v1_1::AuthoredHand* request) noexcept {
    assert(owner==1&&request->hand==magazineSide&&request->flags==6&&request->referenceFormId==weapon.weaponFormId);
    assert(request->sample.frameIndex==frame.frameIndex&&request->sample.worldGeneration==frame.worldGeneration);
    authoredHandLease=true;authoredHandExpiry=frame.frameIndex+request->leaseFrames;return Status::Ok;
}
Status ROCK_CALL clearAuthoredHand(OwnerToken owner,Hand side) noexcept {assert(owner==1&&side==magazineSide);authoredHandLease=false;return Status::Ok;}
Status ROCK_CALL guide(OwnerToken,const grab::v1_3::HeldObjectTarget* target) noexcept {
    if(!heldReference)return Status::HandUnavailable;
    if(guideResult!=Status::Ok)return guideResult;
    assert(target->referenceFormId==heldReference&&target->gripSequence==9);physicalTarget=target->rootWorld;guideLease=true;
    // Reproduce the provider failure if the old weapon-pair route is used.
    assert(!target->connectedWeaponFormId&&!target->connectedWeaponGeneration);
    return Status::Ok;
}
Status ROCK_CALL clearGuide(OwnerToken,Hand) noexcept {guideLease=false;return Status::Ok;}
Status ROCK_CALL suppressContacts(OwnerToken owner,const storage::TargetV1* request) noexcept {
    assert(owner==1&&request->size==sizeof(*request)&&request->version==1);
    assert(request->hand==magazineSide&&request->gripSequence==9&&request->reference.referenceFormId==heldReference);
    assert(request->reference.worldGeneration==frame.worldGeneration&&request->reference.skeletonGeneration==frame.skeletonGeneration&&request->reference.providerGeneration==frame.providerGeneration);
    if(denyContacts)return Status::OwnerConflict;
    contactLease=true;contactExpiry=frame.frameIndex+3;return Status::Ok;
}
Status ROCK_CALL clearContacts(OwnerToken) noexcept {contactLease=false;return Status::Ok;}
Status ROCK_CALL suppressInstalledCollision(OwnerToken owner,const weaponparts::v1_2::CollisionSuppression* request) noexcept {
    assert(owner==1&&request->weaponGenerationKey==weapon.weaponGenerationKey&&request->sample.frameIndex==frame.frameIndex);
    assert(request->sourceCount>=1&&request->sourceCount<=2);
    bool physical=false,parked=false;
    for(unsigned i=0;i<request->sourceCount;++i){assert(request->sourceKeys[i]==800||request->sourceKeys[i]==801);physical|=request->sourceKeys[i]==800;parked|=request->sourceKeys[i]==801;}
    assert(parkedMagazineExpected?parked:physical);
    if(request->sourceCount==2)assert(request->sourceKeys[1]==801);
    if(denyInstalledCollision)return Status::TargetUnavailable;
    installedCollisionSuppressed=physical;installedCollisionExpiry=frame.frameIndex+request->leaseFrames;return Status::Ok;
}
Status ROCK_CALL clearInstalledCollision(OwnerToken) noexcept {installedCollisionSuppressed=false;return Status::Ok;}
Status ROCK_CALL physicalPose(OwnerToken,Hand hand,grab::v1_3::HeldObjectPose* pose) noexcept {
    if(!heldReference)return Status::HandUnavailable;
    *pose={};pose->hand=hand;pose->referenceFormId=heldReference;pose->gripSequence=physicalGripSequence;pose->rootWorld=references.at(heldReference);sample(1,&pose->sample);return Status::Ok;
}
void physicsStep() {
    if(!inputLease||!rawAvailable){tapArmed=tapHeld=false;tapSeconds=0;}
    else if(!tapArmed){if(!reloadHeld)tapArmed=true;}
    else if(reloadHeld){if(tapHeld)tapSeconds+=frame.deltaSeconds;else {tapHeld=true;tapSeconds=0;}}
    else if(tapHeld){if(tapSeconds<.3f)++taps;tapHeld=false;tapSeconds=0;}

    if(frame.frameIndex>installedCollisionExpiry)installedCollisionSuppressed=false;
    if(frame.frameIndex>authoredHandExpiry)authoredHandLease=false;
    if(absent&&carried&&!boundMagazine->unitLoading)assert(installedCollisionSuppressed); // no invisible mag blocking approach
    if(!heldReference||frame.frameIndex>contactExpiry)contactLease=false;
    if(heldReference&&guideLease&&(!blocked||contactLease))references[heldReference]=physicalTarget;
    // Reproduce 4 October SREP: a held grab acquires the emerging reference
    // after the part grip releases, before (or during) the queued ForceGrab.
    if(!heldReference&&!mountedTargets&&!authoredHandLease&&magGripHeld&&references.contains(lastDroppedReference)&&
        (naturalGrabMode==1||(naturalGrabMode==2&&commandWait&&command.kind==grab::InteractionCommandKindV1::ForceGrab)))heldReference=lastDroppedReference;
    if(commandWait&&!--commandWait) {
        command.state=grab::InteractionCommandStateV1::Succeeded;command.frameIndex=frame.frameIndex;
        heldReference=command.kind==grab::InteractionCommandKindV1::ForceGrab?command.targetFormId:0;
    }
}
unsigned refuseFingerClear{};
Status ROCK_CALL setPose(OwnerToken,const animation::HandVisualAuthorityRequestV1* p) noexcept{
    pose=*p;poseLease=true;
    // ROCK's fixed part pose and its collision-reframed publication remain
    // live at priorities 100 and 110 until the installed targets clear.
    displayedHand=mountedGrip&&p->priority<=110?diamond::transform(diamond::Pose{}):p->worldTransform;
    return Status::Ok;
}
Status ROCK_CALL clearPose(OwnerToken,Hand) noexcept{if(refuseFingerClear){--refuseFingerClear;return Status::Busy;}poseLease=false;return Status::Ok;}
paper::api::PaperResultV1 PAPER_CALL acquire(std::uint64_t,const paper::physical_reload::v3::Request* request) noexcept{
    assert(request->version==3&&request->flags==expectedPhysicalFlags);
    if(paperResult==paper::api::PaperResultV1::Ok)paperLease=true;return paperResult;
}
paper::api::PaperResultV1 PAPER_CALL clearPaper(std::uint64_t) noexcept{paperLease=false;return paper::api::PaperResultV1::Ok;}
paper::api::PaperResultV1 PAPER_CALL readPaper(std::uint64_t owner,paper::physical_reload::v3::State* s) noexcept{*s={};s->active=paperLease;s->owner=owner;return paper::api::PaperResultV1::Ok;}
}
// Test the production orchestrator through its existing native boundary. These
// definitions replace ONLY NativeReload.cpp in this test executable.
namespace diamond {
struct NativeReload::Scene {};
NativeReload::NativeReload()=default;
NativeReload::~NativeReload()=default;
void NativeReload::capturePresentation(const Profile&,std::span<const std::uint64_t>,std::span<const rock::api::weaponparts::WeaponPartDriveTargetV1>) noexcept {}
bool NativeReload::initialize() noexcept{return true;}
bool NativeReload::worldMagazine(std::uint32_t id,std::uint32_t& base,rock::api::Transform& world,Point& center,float& radius) noexcept {const auto it=test::references.find(id);if(it==test::references.end())return false;base=1;world=it->second;center={world.translate[0],world.translate[1],world.translate[2]};radius=1;return true;}
std::uint32_t NativeReload::capacity() const noexcept{return test::boundMagazine?test::boundMagazine->capacity:0;}
bool NativeReload::hasReserve() const noexcept{return true;}
bool NativeReload::count(std::uint32_t,std::uint32_t& out) const noexcept{out=test::rounds;return true;}
bool NativeReload::fill(std::uint32_t,std::uint32_t n) const noexcept{if(test::failFill)return false;test::rounds=n;return true;}
bool NativeReload::ejectChamber(std::uint32_t,ChamberEjection kind) const noexcept {
    test::ejectionCount=test::rounds;
    if(test::failEject)return false;
    ++test::shells;
    if(kind==ChamberEjection::LiveRound)++test::liveRounds;else {assert(kind==ChamberEjection::SpentCase);++test::spentCases;}
    return true;
}
bool NativeReload::bindMagazine(const MagazineProfile& p,rock::api::OwnerToken,const rock::api::weaponparts::ApiV1&,std::uint32_t,std::uint64_t,std::span<const rock::api::weaponparts::SourceV1>){test::boundMagazine=&p;return true;}
bool NativeReload::bindAmmunition(std::uint32_t loaded,InstalledMagazine& state) noexcept {
    state={};state.capacity=test::boundMagazine->capacity;
    state.rounds=test::restoreRecordedAmmo?test::savedRounds:test::restoreSpent?loaded:loaded?loaded-1:0;
    state.flags=test::restoreRecordedAmmo?test::savedFlags:Installed|(test::restoreSpent?SpentCase:loaded?Chamber:0u);
    if(test::restoreRecordedAmmo)test::rounds=state.loaded();return true;
}
bool NativeReload::saveAmmunition(std::uint32_t rounds,std::uint32_t flags,const MechanismState&) noexcept {test::savedRounds=rounds;test::savedFlags=flags;return true;}
bool NativeReload::ammunitionBound() const noexcept {return true;}
bool NativeReload::countForSave(std::uint32_t& out) const noexcept {out=test::rounds;return true;}
bool NativeReload::magazineRounds(std::uint32_t ref,std::uint32_t& rounds) noexcept {if(!test::references.contains(ref))return false;const auto i=test::magazineRounds.find(ref);rounds=i==test::magazineRounds.end()?test::boundMagazine->capacity:i->second;return true;}
void NativeReload::recoverPendingDrops() noexcept {}
bool NativeReload::startDrop(std::uint32_t rounds) noexcept{test::dropFrames=3;test::dropRounds=rounds;test::lastDroppedReference=0;test::retainedDrop=false;test::retainedDistance=0;return true;}
bool NativeReload::retainDrop(float distance,bool held) noexcept {test::retainedDistance=distance;test::retainedDrop=held;return true;}
std::uint32_t NativeReload::extractedReference() const noexcept {return test::lastDroppedReference;}
bool NativeReload::dropping() const noexcept{return test::dropFrames!=0;}
float NativeReload::extractionProgress() const noexcept{return test::retainedDrop?std::clamp(test::retainedDistance/test::boundMagazine->travel,0.f,1.f):test::dropFrames?1-float(test::dropFrames)/3:1;}
std::uint32_t NativeReload::soundForm(const FormKey& key) const noexcept{return key.localId;}
bool NativeReload::playSound(std::uint32_t id,float) noexcept{test::playedSounds.push_back(id);return true;}
bool NativeReload::present(const rock::api::Transform&,bool absent,float) noexcept{test::absent=absent;
    if(test::retainedDrop&&test::retainedDistance<test::boundMagazine->travel+test::boundMagazine->releaseMargin)return true;
    if(test::dropFrames&&!--test::dropFrames){++test::dropped;const auto id=test::lastDroppedReference=test::nextReference++;test::references[id]=test::retainedDrop?magazineRailPose(*test::boundMagazine,test::retainedDistance):transform(Pose{});test::magazineRounds[id]=test::dropRounds;}return true;}
std::uint32_t NativeReload::spawnMagazine(const rock::api::Transform& pose) noexcept{const auto id=test::nextReference++;test::references[id]=pose;test::magazineRounds[id]=test::boundMagazine->looseCapacity();++test::spawned;return id;}
bool NativeReload::magazinePose(std::uint32_t id,rock::api::Transform& pose) const noexcept{const auto found=test::references.find(id);if(found==test::references.end())return false;pose=(test::guideLease&&id==test::heldReference)?test::physicalTarget:found->second;return true;}
bool NativeReload::consumeMagazine(std::uint32_t id) noexcept{assert(test::heldReference!=id);++test::consumed;test::magazineRounds.erase(id);return test::references.erase(id)==1;}
void NativeReload::payload(bool) noexcept{}
void NativeReload::clear() noexcept{test::absent=false;test::dropFrames=0;}
}
int main(int argc,char** argv) {
    using namespace diamond;using namespace test;
    spdlog::set_level(spdlog::level::off);assert(argc>=3&&argc<=5);
    auto pack=loadSlidePack(argv[1]);std::vector<GrabLocations> applicable;
    for(const auto& g:loadGrabLocations(DIAMOND_GRAB_POINTS_FIXTURE))if(matchesGrabSource(pack,g))applicable.push_back(g);
    applyGrabLocations(pack,applicable);const auto magazines=loadMagazines(argv[2]);
    const bool manualReleaseTest=argc==4&&std::string_view(argv[3])=="--manual-release";
    const bool tubeTest=argc==4&&std::string_view(argv[3])=="--tube";
    const bool cellTest=argc==4&&std::string_view(argv[3])=="--cell-lever";
    const bool eitherHandTest=argc==4&&std::string_view(argv[3])=="--either-hand";
    const bool ammoTest=argc==4&&std::string_view(argv[3])=="--magazine-ammo";
    const bool recoveryTest=argc==4&&std::string_view(argv[3])=="--recovery";
    const bool ejectionTest=argc==4&&std::string_view(argv[3])=="--chamber-ejection";
    const bool retainedTest=manualReleaseTest||(argc==4&&std::string_view(argv[3])=="--retained")||(argc==5&&std::string_view(argv[4])=="--retained");
    const auto magazineId=argc>=4&&!tubeTest&&!manualReleaseTest&&!cellTest&&!eitherHandTest&&!recoveryTest&&!ammoTest&&!ejectionTest&&!(retainedTest&&argc==4)?static_cast<std::uint32_t>(std::stoul(argv[3],nullptr,0)):magazines.front().record.localId;
    const auto variant=std::find_if(pack.variants.begin(),pack.variants.end(),[&](const auto& v){return v.magazine.localId==magazineId&&
        (v.receiver==pack.standardReceiver||std::find(pack.embeddedMagazineReceivers.begin(),pack.embeddedMagazineReceivers.end(),v.receiver)!=pack.embeddedMagazineReceivers.end());});
    assert(variant!=pack.variants.end());auto profile=variant->profile;
    if(cellTest){profile.mechanism=Mechanism::CellLever;profile.springReturn=false;profile.lastShotHoldOpen=false;profile.boltTrack=profile.slideTrack;profile.ejectProgress=.95f;}
    std::vector<Profile::GrabPoint> cellPoints(1);cellPoints[0].position={0,0,0};cellPoints[0].radius=1;cellPoints[0].hands=3;
    if(cellTest){profile.slapClose=true;profile.grabPoints=cellPoints;}
    auto mag=*std::find_if(magazines.begin(),magazines.end(),[&](const auto& m){return m.record.localId==magazineId;});
    if(tubeTest){mag.unitLoading=true;profile.magazineRelease=MagazineRelease::None;mag.loadingParts.push_back({"Weapon/WeaponExtra3",{{0,Pose{{0,0,1}}},{1,Pose{}}}});}
    // The legacy Glock fixture predates right-hand authoring. Give this
    // routing test a distinct explicit right fit, never a runtime fallback.
    if(eitherHandTest||manualReleaseTest||tubeTest) {
        mag.rightGrip.hand=Hand::Right;mag.rightGrip.placement=mag.handInMagazine;
        mag.rightGrip.placement.translate[0]+=2;mag.rightGrip.fingers=mag.fingers;
        mag.rightGrip.fingers[0].translate[0]+=.25f;
    }
    parkedMagazineExpected=!mag.parkedMagazinePaths.empty();
    const auto soundPack=retainedTest?loadSounds(std::filesystem::path(argv[1]).parent_path()/(std::filesystem::path(argv[1]).stem().string()+"Sounds.json")):
        argc==5?loadSounds(argv[4]):std::vector<SoundProfile>{};
    const SoundProfile* soundProfile=nullptr;for(const auto& s:soundPack)if(s.magazine==mag.record)soundProfile=&s;
    if(argc==5&&!retainedTest)assert(soundProfile);
    const auto played=[&](const std::string& id){
        if(!soundProfile)return std::ptrdiff_t(0);
        const auto cue=std::find_if(soundProfile->cues.begin(),soundProfile->cues.end(),[&](const auto& c){return c.id==id;});
        return cue==soundProfile->cues.end()?std::ptrdiff_t(0):std::count(playedSounds.begin(),playedSounds.end(),cue->descriptor.localId);
    };
    weaponparts::v1_6::Api pointApi{};pointApi.setAnchoredOperatingGrabPoints=&registerPoints;pointApi.v1_5.setPinkyOperatingGrabPoints=&registerPoints;
    auto& partCollision=pointApi.v1_5.v1_4.v1_3.v1_2;auto& parts=partCollision.v1;parts.setWeaponPartTargetsV1=&targets;parts.clearWeaponPartTargetsV1=&clearTargets;
    parts.getSample=&sample;partCollision.setCollisionSuppression=&suppressInstalledCollision;partCollision.clearCollisionSuppression=&clearInstalledCollision;
    parts.setWeaponPartDriveTargetsV1=&drive;parts.clearWeaponPartDriveTargetsV1=&clearDrive;parts.copyWeaponPartDriveApplicationResultsV1=&results;
    parts.queryWeaponContactAtPoint=&loadingContact;parts.getWeaponPartGripStateV1=&readGrip;parts.querySourcePose=&source;
    hands::ApiV1 hands{};hands.getHandFrameV1=&readHand;
    weapon::ApiV1 weapons{};weapons.getEquippedWeaponStateV1=&readWeapon;weapons.getPrimaryHandV1=&primary;
    input::v1_4::Api input{};input.v1_3.v1_2.v1_1.v1.setHandInputSuppressionV1=&suppress;input.v1_3.v1_2.v1_1.v1.clearHandInputSuppressionV1=&clearGate;input.v1_3.v1_2.v1_1.v1.getSample=&sample;
    input.v1_3.v1_2.v1_1.v1.getRawWandButtonStateV1=&rawButton;
    input.setGameplayReloadGesture=&capture;input.v1_3.clearReloadGesture=&clearCapture;input.v1_3.getReloadGesture=&button;
    grab::v1_3::Api grabApi{};auto& baseGrab=grabApi.v1_2.v1_1.v1;baseGrab.getHandInteractionStateV1=&interaction;baseGrab.getSample=&sample;
    baseGrab.requestForceGrabV1=&forceGrab;baseGrab.requestForceReleaseV1=&forceRelease;baseGrab.getInteractionCommandResultV1=&result;baseGrab.cancelInteractionCommandV1=&cancel;
    baseGrab.acquireOffhandReservationV1=&reserve;baseGrab.renewOffhandReservationV1=&reserve;baseGrab.releaseOffhandReservationV1=&releaseReservation;
    grabApi.setHeldObjectTarget=&guide;grabApi.clearHeldObjectTarget=&clearGuide;
    grabApi.getHeldObjectPose=&physicalPose;
    storage::ApiV1 contacts{};contacts.suppressContacts=&suppressContacts;contacts.clearContacts=&clearContacts;
    animation::ApiV1 animation{};animation.setHandVisualAuthorityV1=&setPose;animation.clearHandVisualAuthorityV1=&clearPose;
    touch::v1_1::Api authoredApi{};authoredApi.v1.getSample=&sample;authoredApi.setAuthoredHand=&authoredHand;authoredApi.clearAuthoredHand=&clearAuthoredHand;
    paper::physical_reload::v3::Api paperApi{};paperApi.acquire=&acquire;paperApi.clear=&clearPaper;paperApi.read=&readPaper;
    frame.providerReady=frame.frikSkeletonReady=1;frame.worldGeneration=1;frame.skeletonGeneration=2;frame.providerGeneration=3;
    frame.lifecycleFlags=static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed)|static_cast<std::uint32_t>(core::LifecycleFlag::VisualWriteAllowed);frame.deltaSeconds=1.f/90;
    test::weapon.weaponFormId=100;test::weapon.weaponGenerationKey=11;test::weapon.flags=1|512;

    SlideBinding binding;binding.weaponForm=100;binding.generation=11;binding.anchorKey=9;
    expectedPhysicalFlags=profile.mechanism==Mechanism::ManualBolt?1u:0u;
    for(auto track:profile.slideTracks)binding.trackKeys[track]=100+track;
    SlideServices services{1,2,&parts,&hands,&weapons,&input,&paperApi,true};
    services.animation=&animation;
    services.grabLocations=&pointApi;
    SlideDriver slide;slide.connect(services);ReloadDriver reload;assert(reload.connect({services,&input,&animation,&grabApi,&contacts,&partCollision,nullptr,(retainedTest||tubeTest)?3u:0u,&authoredApi}));
    weaponparts::WeaponPartTargetV1 target;
    std::array<weaponparts::SourceV1,5> sources{};
    sources[0].sourceKey=9;sources[1].sourceKey=800;sources[2].sourceKey=801;
    std::strcpy(sources[0].name,"Weapon");std::strcpy(sources[1].name,"WeaponMagazine");std::strcpy(sources[2].name,"WeaponExtra3");
    for(auto& source:sources)source.weaponGenerationKey=binding.generation;
    sources[1].parentKey=sources[2].parentKey=9;
    if(retainedTest)sources[1].bodyId=800;
    sources[3].sourceKey=802;sources[3].parentKey=9;std::strcpy(sources[3].name,"MagHelperRotate");
    sources[4].sourceKey=803;sources[4].parentKey=9;std::strcpy(sources[4].name,"WeaponOptics2");
    if(mag.parkedMagazinePaths==std::vector<std::string>{"Weapon/WeaponOptics2/MagHelperRotate/MagHelper"}) {
        std::strcpy(sources[2].name,"MagHelper");sources[2].parentKey=802;sources[3].parentKey=803;
        // The original imported path skipped a real animated bone and failed
        // before cloning. Never solve that by ignoring arbitrary ancestors.
        assert(!resolveSource("Weapon/MagHelperRotate/MagHelper",binding.weaponForm,binding.generation,sources));
        assert(resolveSource(mag.parkedMagazinePaths.front(),binding.weaponForm,binding.generation,sources)==801);
    }
    {
        auto optional=mag;optional.parkedMagazinePaths={"Weapon/WeaponOptics2","Weapon/RemovedSpare"};
        assert(reload.bind(optional,binding,sources,soundProfile));assert(reload.clear());
        optional.parkedMagazinePaths={"Weapon/RemovedSpare"};
        assert(reload.bind(optional,binding,sources,soundProfile));
        assert(reload.clear());
        optional.parkedMagazinePaths={"Weapon/WrongParent/WeaponOptics2"};
        assert(!reload.bind(optional,binding,sources,soundProfile));
    }
    const auto bind=[&]{assert(slide.bind(profile,binding,std::span(&target,1))==Status::Ok);assert(reload.bind(mag,binding,sources,soundProfile,false,cellTest));slide.externalControl(true);};
    const auto step=[&](bool pouchGrab=false){++frame.frameIndex;physicsStep();auto palm=hand;palm.translate[0]+=5;auto event=reload.update(frame,slide,pouchGrab,retainedTest?&palm:nullptr);
        if(event.event==SlideEvent::Failed)std::cerr<<"Frame "<<frame.frameIndex<<": "<<event.reason<<" status="<<event.status<<std::endl;
        assert(event.event!=SlideEvent::Failed);};
    const auto handAt=[&](float distance){auto p=mag.seat;for(int i=0;i<3;++i)p.translate[i]+=mag.outward[i]*distance;hand=compose(p,magazineHand(mag,magazineSide));};
    if(tubeTest){
        MagazineProfile assisted;assisted.unitLoading=true;assisted.travel=8;assisted.captureRadius=.5f;assisted.releaseMargin=1;assisted.outward={0,1,0};
        assisted.seat=assisted.handInMagazine=assisted.rightGrip.placement=transform(Pose{});
        for(const auto side:{Hand::Left,Hand::Right}){
            MagazineMotion motion;motion.eject();auto raw=transform(Pose{{4,0,0}});motion.supply(assisted,raw,side);
            auto physical=transform(Pose{{2,0,0}});motion.move(assisted,raw,&physical,false,true);assert(motion.phase()==MagazinePhase::Free);
            motion.move(assisted,raw,&physical,true,true);assert(motion.phase()==MagazinePhase::Rail&&motion.pose().translate[1]==2);
            raw.translate[1]-=2;motion.move(assisted,raw,&physical);assert(motion.phase()==MagazinePhase::Seating);
            motion.eject();motion.dropped();motion.reset();motion.eject();raw=transform(Pose{{4,0,0}});motion.supply(assisted,raw,side);
            motion.move(assisted,raw,&raw,true,true);assert(motion.phase()==MagazinePhase::Free);
            assisted.unitLoading=false;motion.move(assisted,raw,&physical);assert(motion.phase()==MagazinePhase::Free);motion.move(assisted,raw,&physical,true,true);assert(motion.phase()==MagazinePhase::Rail);assisted.unitLoading=true;
        }
        const auto repeat=[&](unsigned n){for(unsigned i=0;i<n;++i)step();};
        const auto closed=sampleSlide(profile,profile.slideTrack,0),open=sampleSlide(profile,profile.slideTrack,1);
        const auto pull=[&](float u){hand=transform(closed);for(unsigned i=0;i<3;++i)hand.translate[i]+=u*(open.position[i]-closed.position[i]);};
        for(const auto side:{Hand::Left,Hand::Right}){
        magazineSide=gripHand=side;primaryHand=side==Hand::Left?Hand::Right:Hand::Left;++gripSequence;const auto liveBefore=liveRounds;
        rounds=1;bind();step();assert(reload.ammo().magazinePresent&&reload.ammo().chambered);
        grip=true;pull(0);step();pull(1);step();grip=false;repeat(4);
        assert(slide.locked()&&!reload.ammo().chambered&&rounds==0&&liveRounds==liveBefore+1);
        reloadHeld=true;step();reloadHeld=false;step();assert(slide.locked());
        for(int shell=0;shell<2;++shell){
            handAt(100);step(true);repeat(6);assert(heldReference&&magazineRounds.at(heldReference)==1);
            handAt(mag.travel);repeat(5);assert(loadingDriven);handAt(0);repeat(12);assert(!loadingDriven);
            assert(!heldReference&&rounds==unsigned(shell+1)&&reload.ammo().magazinePresent&&!reload.ammo().chambered&&slide.locked());
        }
        ++gripSequence;grip=true;pull(1);step();pull(1.08f);step();grip=false;repeat(40);
        assert(!slide.locked()&&reload.ammo().chambered&&reload.ammo().magazine==1&&rounds==2);
        --rounds;step();assert(reload.ammo().chambered&&reload.ammo().magazine==0);--rounds;step();assert(slide.locked()&&!reload.ammo().chambered);
        assert(reload.captureForSave(slide)&&savedRounds==0&&(savedFlags&Installed)&&(savedFlags&CatchOpen));
        assert(reload.clear());slide.clear();
        }
        assert(contactQueries>0);
        std::cout<<"PASS bilateral tube shell insertion, chamber isolation, retained tube, bolt eject/catch/release and persistence\n";return 0;
    }
    if(manualReleaseTest){
        for(const auto side:{Hand::Left,Hand::Right}){
            mountedSide=magazineSide=side;primaryHand=side==Hand::Left?Hand::Right:Hand::Left;
            profile.magazineRelease=MagazineRelease::Manual;rounds=4;handAt(0);bind();step();
            reloadHeld=true;step();reloadHeld=false;step();assert(!absent&&rounds==4);
            busy=true;step();magGripHeld=true;step();assert(!mountedTargets&&!poseLease&&!absent);
            magGripHeld=busy=false;step();
            magGripHeld=true;handAt(2);step();step();step();assert(!absent&&!mountedTargets); // held-before-contact cannot acquire
            handAt(0);mountedGrip=true;step();assert(!poseLease&&!absent);
            magGripHeld=mountedGrip=false;step();mountedGrip=magGripHeld=true;step();assert(reload.supplyHand()==side&&poseLease&&!absent);
            handAt(.2f);step();assert(!absent&&rounds==4); // no extraction from pose or small motion
            mountedGrip=magGripHeld=false;step();assert(!absent&&!poseLease);
            handAt(0);mountedGrip=magGripHeld=true;step();handAt(.6f);step();
            assert(absent&&retainedDrop&&rounds==1);
            handAt(mag.travel+mag.releaseMargin+1);for(int i=0;i<16;++i)step();
            assert(heldReference&&heldReference==lastDroppedReference&&magazineRounds.at(heldReference)==3&&reload.ownsMagazineHand());
            magGripHeld=mountedGrip=false;heldReference=0;step();
            slide.lockOpen();reloadHeld=true;step();reloadHeld=false;step();assert(!slide.locked()); // independent bolt release
            assert(reload.clear());slide.clear();
        }
        mountedSide=magazineSide=Hand::Left;primaryHand=Hand::Right;
        profile.magazineRelease=MagazineRelease::Button;rounds=4;handAt(0);bind();step();
        mountedGrip=magGripHeld=true;step();handAt(mag.travel);step();assert(!absent&&rounds==4);
        reloadHeld=true;step();reloadHeld=false;step();assert(absent&&rounds==1&&retainedDrop);
        assert(reload.clear());slide.clear();
        std::cout<<"PASS manual acquisition, threshold, release, bilateral handoff and button latch\n";return 0;
    }
    if(cellTest) {
        const auto repeat=[&](unsigned n){for(unsigned i=0;i<n;++i)step();};
        const auto closed=sampleSlide(profile,profile.slideTrack,0),open=sampleSlide(profile,profile.slideTrack,1);
        const auto pull=[&](float u){hand=transform(closed);for(unsigned i=0;i<3;++i)hand.translate[i]+=u*(open.position[i]-closed.position[i]);};
        rounds=4;bind();step();assert(!reload.ammo().chambered&&reload.ammo().magazine==4&&!rightGate);
        reloadHeld=true;step();reloadHeld=false;repeat(8);assert(!absent&&rounds==4);
        --rounds;step();assert(!reload.ammo().chambered&&reload.ammo().magazine==3);
        assert(reload.captureForSave(slide)&&savedRounds==3&&!(savedFlags&Chamber));
        grip=true;pull(0);step();pull(.4f);step();assert(!absent&&rightGate);
        pull(1);step();grip=false;repeat(8);assert(absent&&rounds==0&&slide.progress()>.99f);
        const auto cell=lastDroppedReference;assert(magazineRounds.at(cell)==3&&!liveRounds&&!spentCases);
        handAt(100);heldReference=cell;step();handAt(mag.travel);repeat(5);handAt(0);repeat(12);
        assert(!absent&&rounds==3&&!reload.ammo().chambered&&rightGate);
        ++gripSequence;grip=true;pull(1);step();pull(0);step();grip=false;repeat(3);
        assert(rounds==3&&!rightGate&&!reload.ammo().chambered);
        // Reopen by hand, then close using a swept free-palm contact.
        ++gripSequence;grip=true;pull(0);step();pull(1);step();grip=false;repeat(3);
        auto palm=transform(Pose{});palm.translate[0]=-3;
        assert(!slide.slapContact(frame,Hand::Left,&palm));
        ++frame.frameIndex;assert(!slide.slapContact(frame,Hand::Left,&palm)); // stationary hover
        ++frame.frameIndex;palm.translate[0]=0;assert(slide.slapContact(frame,Hand::Left,&palm));
        repeat(30);assert(slide.progress()==0&&!reload.ammo().chambered);
        assert(slide.clear().event!=SlideEvent::Failed&&reload.clear());
        std::cout<<"PASS cell button isolation, lever ejection, partial charge recovery, closure and persistence\n";return 0;
    }
    if(eitherHandTest) {
        eitherHandScenario=true;
        assert(mag.rightGrip.hand==Hand::Right);
        for(const auto primary:{Hand::Left,Hand::Right})for(const auto side:{Hand::Left,Hand::Right}) {
            primaryHand=primary;magazineSide=side;rounds=0;heldReference=0;reloadHeld=false;
            bind();
            const auto place=[&](float distance){auto p=mag.seat;for(int i=0;i<3;++i)p.translate[i]+=mag.outward[i]*distance;hand=compose(p,magazineHand(mag,side));};
            place(100);step();assert(reload.supplyHand()==side);
            reloadHeld=true;step();reloadHeld=false;step();for(int i=0;i<8;++i)step();
            const auto before=spawned,used=consumed;
            // Runtime chooses the same physical hand before pouch input.
            assert(reload.selectMagazineHand(frame)&&reload.supplyHand()==side);
            step(true);for(int i=0;i<8;++i)step();assert(spawned==before+1&&heldReference);
            place(mag.travel);for(int i=0;i<8;++i)step();
            assert(pose.hand==side&&reload.supplyHand()==side);
            const auto& fingers=side==Hand::Left?mag.fingers:mag.rightGrip.fingers;
            for(int i=0;i<15;++i)assert(std::memcmp(&pose.fingerLocalTransforms[i],&fingers[i],sizeof(Transform))==0);
            place(0);for(int i=0;i<16;++i)step();
            assert(consumed==used+1&&!heldReference&&rounds==mag.capacity&&!guideLease&&!contactLease);
            assert(reload.clear());slide.clear();
        }
        std::cout<<"PASS: both physical insertion hands under either primary mapping, same authored poses and single magazine consumption\n";
        return 0;
    }
    if(recoveryTest){
        const auto repeat=[&](unsigned n){for(unsigned i=0;i<n;++i)step();};
        const auto tap=[&]{reloadHeld=true;step();reloadHeld=false;step();};
        for(bool loaded:{false,true}){
            rounds=loaded?4u:0u;handAt(100);bind();step();tap();repeat(8);
            const auto reference=lastDroppedReference;heldReference=reference;step();
            const auto beforeSpawn=spawned,beforeConsume=consumed,beforeDrop=dropped;
            for(const auto status:{Status::TargetUnavailable,Status::GenerationMismatch,Status::NotReady,Status::Busy}){
                guideResult=status;repeat(40);
                assert(reload.bound()&&slide.bound()&&paperLease&&inputLease&&absent&&heldReference==reference);
                assert(!guideLease&&!contactLease&&!poseLease&&rounds==(loaded?1u:0u)&&reload.ownsMagazineHand());
                guideResult=Status::Ok;step();assert(guideLease&&poseLease&&heldReference==reference);
            }
            const bool caught=slide.locked();
            for(const auto status:{paper::api::PaperResultV1::NotReady,paper::api::PaperResultV1::StaleSnapshot}){
                paperResult=status;repeat(40);assert(reload.bound()&&inputLease&&rightGate&&heldReference==reference&&slide.locked()==caught);
                // A native reload must not replenish the absent magazine while
                // PAPER is unavailable. Save/recovery keeps the recorded load.
                rounds=mag.capacity;assert(reload.captureForSave(slide)&&savedRounds==0&&!(savedFlags&Installed));
                paperResult=paper::api::PaperResultV1::Ok;step();assert(rounds==(loaded?1u:0u)&&reload.bound()&&guideLease);
            }
            assert(spawned==beforeSpawn&&consumed==beforeConsume&&dropped==beforeDrop);
            // Rebuild the scene using the same saved item state after a hard
            // failure; the exact loose reference stays in the player's hand.
            denyInstalledCollision=true;++frame.frameIndex;
            assert(reload.update(frame,slide).event==SlideEvent::Failed);
            assert(!(savedFlags&Installed)&&bool(savedFlags&Chamber)==loaded&&heldReference==reference);
            denyInstalledCollision=false;restoreRecordedAmmo=true;rounds=mag.capacity;bind();step();restoreRecordedAmmo=false;
            assert(reload.bound()&&absent&&rounds==(loaded?1u:0u)&&heldReference==reference&&guideLease);
            handAt(mag.travel);repeat(8);handAt(0);repeat(16);
            assert(!absent&&consumed==beforeConsume+1&&rounds==(loaded?4u:0u));
            assert(reload.clear());slide.clear();
        }
        std::cout<<"PASS: shared/stale magazine drive recovery, PAPER pause, preserved missing magazine and exact-reference reinsertion\n";return 0;
    }
    if(retainedTest) {
        const auto repeat=[&](unsigned n){for(unsigned i=0;i<n;++i)step();};
        const auto tap=[&]{reloadHeld=true;step();reloadHeld=false;step();};
        const float clearDistance=mag.travel+mag.releaseMargin+.1f;
        for(const auto acquisition:{0u,1u,2u})for(const auto remaining:{0u,std::min(3u,mag.capacity),mag.capacity}) {
            naturalGrabMode=acquisition;
            const auto beforeDrops=dropped,beforeConsumed=consumed,beforeRequests=forceGrabRequests;
            rounds=remaining+1;handAt(0);bind();step();assert(!mountedTargets&&slideTargets);
            mountedGrip=magGripHeld=true;step();assert(reload.ownsMagazineHand()&&poseLease&&!slide.held());
            const auto expected=compose(mag.seat,mag.handInMagazine);
            for(int k=0;k<3;++k)assert(std::abs(displayedHand.translate[k]-expected.translate[k])<.001f);
            tap();assert(absent&&rounds==1&&retainedDrop&&dropRounds==remaining);
            const auto soundsBefore=playedSounds.size();
            handAt(mag.travel*.5f);repeat(100);assert(dropped==beforeDrops&&retainedDrop&&reload.ownsMagazineHand());
            const auto midway=compose(magazineRailPose(mag,mag.travel*.5f),mag.handInMagazine);
            for(int k=0;k<3;++k)assert(std::abs(displayedHand.translate[k]-midway.translate[k])<.001f);
            if(soundProfile)for(const auto& cue:soundProfile->cues)if(cue.enabled&&cue.trigger==SoundTrigger::Extraction&&cue.progress>0&&cue.progress<.5f)
                assert(std::find(playedSounds.begin()+soundsBefore,playedSounds.end(),cue.descriptor.localId)!=playedSounds.end());
            handAt(clearDistance);repeat(12);
            assert(dropped==beforeDrops+1&&heldReference==lastDroppedReference&&magazineRounds.at(heldReference)==remaining);
            assert(!reservation&&!mountedTargets&&slideTargets&&reload.ownsMagazineHand());
            assert(forceGrabRequests==beforeRequests+(acquisition==1?0u:1u)&&!commandWait&&pose.priority>100); // Authored grip outranks ROCK's generic grab.
            handAt(0);repeat(20);assert(absent&&consumed==beforeConsumed&&rounds==1); // blocked immediate recapture
            handAt(clearDistance+mag.captureRadius*3);repeat(110);
            handAt(mag.travel);repeat(8);handAt(0);repeat(15);
            assert(!absent&&rounds==remaining+1&&consumed==beforeConsumed+1&&!heldReference);
            assert(reload.ownsMagazineHand()&&poseLease&&authoredHandLease&&reservation&&!guideLease&&!contactLease&&!installedCollisionSuppressed);
            handAt(clearDistance+20);repeat(180); // still squeezed: stay on the seated magazine
            assert(!absent&&rounds==remaining+1&&consumed==beforeConsumed+1&&authoredHandLease&&reservation);
            for(int k=0;k<3;++k)assert(std::abs(displayedHand.translate[k]-expected.translate[k])<.001f);
            if(acquisition==1){
                // No new grab edge: reload tap unlocks this same installed grip.
                handAt(0);tap();assert(absent&&retainedDrop&&rounds==1&&authoredHandLease);
                handAt(clearDistance);repeat(12);
                assert(heldReference==lastDroppedReference&&magazineRounds.at(heldReference)==remaining&&!authoredHandLease&&!reservation&&guideLease);
                handAt(clearDistance+mag.captureRadius*3);repeat(110);handAt(mag.travel);repeat(8);handAt(0);repeat(15);
                assert(!absent&&rounds==remaining+1&&consumed==beforeConsumed+2&&authoredHandLease);
            }
            if(acquisition!=2){magGripHeld=mountedGrip=false;step();assert(!reload.ownsMagazineHand()&&!poseLease&&!authoredHandLease&&!reservation);}
            assert(reload.clear());slide.clear();magGripHeld=mountedGrip=false;
            assert(!reservation&&!poseLease&&!mountedTargets&&!authoredHandLease);
        }
        naturalGrabMode=0;
        // Letting go during the asynchronous body-to-installed transfer must
        // release the hand immediately, not latch it again at completion.
        rounds=4;handAt(0);bind();step();tap();repeat(6);
        handAt(100);magGripHeld=true;step(true);repeat(4);
        handAt(mag.travel);repeat(8);handAt(0);
        for(unsigned i=0;i<60&&!(commandWait&&command.kind==grab::InteractionCommandKindV1::ForceRelease);++i)step();
        assert(commandWait&&authoredHandLease&&poseLease);
        commandWait=6;magGripHeld=false;step();
        assert(!authoredHandLease&&!reservation&&!poseLease);
        repeat(8);assert(reload.bound()&&!absent&&!heldReference&&!reload.ownsMagazineHand()&&!poseLease);
        assert(reload.clear());slide.clear();
        // A selected/stale publication is not proof of the exact live grab.
        // Delay adoption while reference or grip witnesses disagree, then
        // adopt once the same physical hold is published coherently.
        rounds=4;handAt(0);bind();step();mountedGrip=magGripHeld=true;step();tap();
        naturalGrabMode=1;physicalGripSequence=10;handAt(clearDistance);repeat(12);
        assert(reload.bound()&&reservation&&!guideLease&&heldReference==lastDroppedReference);
        physicalGripSequence=9;staleHeldReference=lastDroppedReference+100;repeat(4);
        assert(reservation&&!guideLease&&rounds==1);
        staleHeldReference=0;repeat(3);
        assert(reload.bound()&&!reservation&&guideLease&&magazineRounds.at(heldReference)==3);
        naturalGrabMode=0;magGripHeld=false;heldReference=0;repeat(3);
        assert(reload.bound()&&!reload.ownsMagazineHand()&&!poseLease&&!guideLease);
        assert(reload.clear());slide.clear();
        // Releasing during withdrawal continues normal physical ejection.
        rounds=4;handAt(0);bind();step();mountedGrip=magGripHeld=true;step();tap();
        handAt(mag.travel*.4f);step();const auto oldDrops=dropped;
        mountedGrip=magGripHeld=false;repeat(10);
        assert(dropped==oldDrops+1&&!heldReference&&!reload.ownsMagazineHand()&&!reservation&&rounds==1&&magazineRounds.at(lastDroppedReference)==3);
        assert(reload.clear());slide.clear();
        // A released grip while ForceGrab is queued must cancel, not consume,
        // refill, force a new permanent hold, or fail the weapon.
        rounds=4;handAt(0);bind();step();mountedGrip=magGripHeld=true;step();tap();handAt(clearDistance);
        for(unsigned i=0;i<20&&!commandWait;++i)step();assert(commandWait);
        commandWait=6;magGripHeld=false;repeat(12);
        assert(reload.bound()&&!heldReference&&!reservation&&rounds==1&&magazineRounds.at(lastDroppedReference)==3);
        assert(reload.clear());slide.clear();
        std::cout<<"PASS: retained insertion/extraction, continuous grab, explicit unlock, lease cleanup, pose arbitration, exact handoffs and magazine rounds\n";return 0;
    }
    if(ejectionTest) {
        // These are the native body's flags, not the NIF collision flags.
        // The old check accepted 0x400 even though native velocity setters
        // ignore bodies without dynamic initialization (bit 0x2).
        assert(!liveRoundDynamic(0x400,12)&&!liveRoundDynamic(0x402,0));
        assert(!liveRoundDynamic(0x401,0)&&!liveRoundDynamic(0x406,12));
        assert(liveRoundDynamic(0x402,12)&&liveRoundDynamic(0x40a,12));
        // Native 3D can arrive after the ejection call. Tickets apply once,
        // survive a short load wait, and cannot launch a picked-up/old-world
        // object or grow without bound. The world item outlives the ticket.
        LiveRoundMotion pending;pending.world(7);
        const LiveRoundLaunch round{400,500,600,{90,20,-10},{1,2,3}};
        assert(!pending.add({})&&pending.add(round)&&!pending.add(round));
        unsigned launched{},expired{},cancelled{};
        bool loaded=false,pickedUp=false;
        const auto apply=[&](const LiveRoundLaunch& e,bool timeout) {
            assert(e.ammo==round.ammo&&e.cell==round.cell&&e.velocity==round.velocity&&e.spin==round.spin);
            if(pickedUp){++cancelled;return true;}
            if(loaded){++launched;return true;}
            if(timeout)++expired;return false;
        };
        pending.update(.02f,apply);assert(!pending.empty()&&!launched);
        loaded=true;pending.update(.02f,apply);pending.update(.02f,apply);assert(pending.empty()&&launched==1);
        assert(pending.add(round));pickedUp=true;pending.update(.02f,apply);assert(cancelled==1&&launched==1&&pending.empty());
        pickedUp=false;loaded=false;assert(pending.add(round));
        for(unsigned i=0;i<30;++i)pending.update(.1f,apply);
        assert(expired==1&&pending.empty()&&launched==1);
        assert(pending.add(round));pending.world(8);loaded=true;pending.update(.02f,apply);assert(launched==1&&pending.empty());
        assert(pending.add(round));pending.clear();pending.update(.02f,apply);assert(launched==1&&pending.empty());
        for(unsigned i=0;i<LiveRoundMotion::capacity;++i){auto entry=round;entry.reference+=i;assert(pending.add(entry));}
        auto excess=round;excess.reference+=100;assert(!pending.available()&&!pending.add(excess));
        pending.clear();assert(pending.available());
        // A gravity-only magazine drop is still a real motion handoff. Zero
        // velocity must survive deferred body creation and be applied once,
        // never every frame (which would suppress gravity and later contacts).
        const LiveRoundLaunch magazineDrop{700,800,600,{},{}};
        assert(pending.add(magazineDrop));unsigned dropWrites{};bool bodyReady=false;
        const auto drop=[&](const LiveRoundLaunch& entry,bool timeout){
            assert(!timeout&&entry.reference==700&&entry.velocity==Point{}&&entry.spin==Point{});
            if(!bodyReady)return false;++dropWrites;return true;
        };
        pending.update(.01f,drop);assert(dropWrites==0&&!pending.empty());
        bodyReady=true;pending.update(.01f,drop);pending.update(.01f,drop);assert(dropWrites==1&&pending.empty());
        const bool manual=profile.mechanism==Mechanism::ManualBolt;
        const auto repeat=[&](int n){for(int i=0;i<n;++i)step();};
        const auto pull=[&](float u){
            if(manual){hand=transform(Pose{});for(int i=0;i<3;++i)hand.translate[i]=profile.inputAxis[i]*profile.inputTravel*u;}
            else hand=transform(sampleSlide(profile,profile.slideTrack,u));
        };
        const auto open=[&]{++gripSequence;grip=true;pull(0);step();pull(1);repeat(60);};
        const auto close=[&]{if(manual){pull(0);repeat(60);}grip=false;repeat(60);};
        // Keep one physical grab for the entire magazine. Returning forward
        // must chamber again without a grab-release edge. Also reverse as
        // soon as closed is submitted, before its next-frame acknowledgement.
        for(bool fastReversal:{false,true})for(bool spentStart:{false,true}) {
            if(spentStart&&!manual)continue;
            restoreSpent=spentStart;rounds=4;bind();step();
            ++gripSequence;grip=true;pull(0);step();
            const auto heldSequence=gripSequence;const auto oldLive=liveRounds;
            const auto oldSpent=spentCases;
            for(unsigned cycle=0;cycle<4+(spentStart?1u:0u);++cycle) {
                pull(1);repeat(60);
                const auto ejectedLive=cycle+1-(spentStart?1u:0u);
                assert(gripSequence==heldSequence&&grip&&liveRounds==oldLive+ejectedLive&&rounds==4-ejectedLive);
                assert(spentCases==oldSpent+(spentStart?1u:0u));
                repeat(12);assert(liveRounds==oldLive+ejectedLive);
                if(rounds) {
                    pull(0);step();
                    for(unsigned n=0;n<120&&slide.progress()>0;++n)step();
                    assert(slide.progress()==0);
                    if(!fastReversal){repeat(3);assert(reload.ammo().chambered);}
                }
            }
            pull(1);repeat(20);assert(liveRounds==oldLive+4&&rounds==0);
            grip=false;assert(slide.clear().event!=SlideEvent::Failed&&reload.clear());
        }
        for(int scenario=0;scenario<(manual?3:2);++scenario) {
            // Fresh live chamber, then a fired shot, then a saved fired case.
            rounds=3;restoreSpent=scenario==2;bind();step();
            if(scenario==1){--rounds;step();repeat(30);}
            const auto before=rounds,oldLive=liveRounds,oldSpent=spentCases;
            const bool live=!(manual&&scenario!=0);
            open();
            assert(liveRounds==oldLive+(live?1:0)&&spentCases==oldSpent+(live?0:1));
            assert(rounds==before-(live?1:0)&&!reload.ammo().chambered);
            assert(ejectionCount==before-(live?1:0)); // debit BEFORE creating a recoverable item
            repeat(60);assert(liveRounds+spentCases==oldLive+oldSpent+1); // holding rearward never ejects twice
            close();assert(rounds==before-(live?1:0)&&reload.ammo().chambered);
            assert(slide.clear().event!=SlideEvent::Failed&&reload.clear());
        }
        restoreSpent=false;rounds=0;bind();step();
        const auto oldEjections=liveRounds+spentCases;
        open();grip=false;repeat(60);assert(liveRounds+spentCases==oldEjections&&rounds==0);
        assert(slide.clear().event!=SlideEvent::Failed&&reload.clear());
        // Rejected reference creation restores the original chamber count.
        rounds=3;bind();step();failEject=true;++gripSequence;grip=true;pull(0);step();pull(1);
        bool failed=false;
        for(int i=0;i<90&&!failed;++i){++frame.frameIndex;physicsStep();failed=reload.update(frame,slide,false).event==SlideEvent::Failed;}
        assert(failed&&rounds==3&&liveRounds+spentCases==oldEjections);
        grip=false;failEject=false;assert(slide.clear().event!=SlideEvent::Failed&&reload.clear());
        // A failed debit must never create a world item in the first place.
        rounds=3;bind();step();failFill=true;++gripSequence;grip=true;pull(0);step();pull(1);failed=false;
        for(int i=0;i<90&&!failed;++i){++frame.frameIndex;physicsStep();failed=reload.update(frame,slide,false).event==SlideEvent::Failed;}
        assert(failed&&rounds==3&&liveRounds+spentCases==oldEjections);
        grip=false;failFill=false;assert(slide.clear().event!=SlideEvent::Failed&&reload.clear());
        // Ejecting the last live round still creates one item after debit to 0.
        rounds=1;bind();step();open();assert(rounds==0&&ejectionCount==0&&liveRounds+spentCases==oldEjections+1);
        assert(!reload.ammo().chambered);grip=false;assert(slide.clear().event!=SlideEvent::Failed&&reload.clear());
        std::cout<<"PASS: live/spent/empty ejection, debit-before-spawn, rollback, last live round, one object per pull and bounded delayed physics lifecycle\n";
        return 0;
    }
    if(ammoTest) {
        // A full magazine plus the separately retained chamber: three shots
        // leave capacity-3 in the physical magazine, never a fresh full load.
        rounds=mag.capacity+1;bind();step();rounds-=3;
        assert(reload.captureForSave(slide)&&savedRounds==mag.capacity-3&&(savedFlags&Chamber));
        step(); // No double-counting when the animation owner resumes after save.
        assert(savedRounds==mag.capacity-3&&reload.ammo().chambered);
        const auto repeat=[&](unsigned n){for(unsigned i=0;i<n;++i)step();};
        const auto eject=[&]{reloadHeld=true;step();reloadHeld=false;repeat(8);assert(absent&&rounds==1);};
        eject();const auto partial=lastDroppedReference;assert(magazineRounds.at(partial)==mag.capacity-3);
        handAt(100);heldReference=partial;step();handAt(mag.travel);repeat(5);handAt(0);repeat(12);
        assert(!absent&&rounds==mag.capacity-2&&savedRounds==mag.capacity-3&&!references.contains(partial));
        eject();const auto sameRounds=lastDroppedReference;assert(magazineRounds.at(sameRounds)==mag.capacity-3);
        // A separate spare retains its own count and cannot overwrite the first.
        handAt(100);step(true);repeat(4);const auto spare=heldReference;assert(spare&&magazineRounds.at(spare)==mag.capacity);
        magazineRounds[spare]=2;heldReference=0;step();heldReference=spare;step();handAt(mag.travel);repeat(5);handAt(0);repeat(12);
        assert(!absent&&rounds==3&&savedRounds==2&&magazineRounds.at(sameRounds)==mag.capacity-3);
        eject();const auto empty=lastDroppedReference;magazineRounds[empty]=0;
        handAt(100);heldReference=empty;step();handAt(mag.travel);repeat(5);handAt(0);repeat(12);
        assert(!absent&&rounds==1&&savedRounds==0&&reload.ammo().chambered);
        --rounds;step();assert(!reload.ammo().chambered&&savedRounds==0);
        slide.clear();assert(reload.clear());return 0;
    }
    if(profile.mechanism!=Mechanism::Pistol) {
        // ROCK has already accepted the contacted surface. Either allowed
        // hand can approach over/under/sideways with fingers-only authority.
        for(const auto side:{Hand::Left,Hand::Right})for(const auto rotation:{
            std::array<float,4>{0,0,0,1},std::array<float,4>{1,0,0,0},std::array<float,4>{0,.70710678f,0,.70710678f}}) {
            const unsigned mask=side==Hand::Left?1:2;
            if(profile.grabPoints&&std::none_of(profile.grabPoints->begin(),profile.grabPoints->end(),[&](const auto& p){return p.hands&mask;}))continue;
            SlideDriver probe;probe.connect(services);probe.externalControl(false);
            assert(probe.bind(profile,binding,std::span(&target,1))==Status::Ok);
            gripHand=side;grip=true;++gripSequence;
            const auto place=[&](float u) {
                hand=transform(Pose{{0,0,0},rotation,1});
                if(profile.mechanism==Mechanism::ManualBolt)for(int a=0;a<3;++a)hand.translate[a]=profile.inputAxis[a]*profile.inputTravel*u;
                else {
                    const auto start=sampleSlide(profile,profile.slideTrack,0);
                    const auto closed=sampleSlide(profile,profile.boltTrack,0),open=sampleSlide(profile,profile.boltTrack,1);
                    Point stroke{};float length2=0;
                    for(int a=0;a<3;++a){stroke[a]=open.position[a]-closed.position[a];length2+=stroke[a]*stroke[a];}
                    if(length2<.0001f) {
                        const auto contact=profile.grabPoints&&!profile.grabPoints->empty()?profile.grabPoints->front().position:Point{};
                        const auto a=transformPoint(transform(start),contact),b=transformPoint(transform(sampleSlide(profile,profile.slideTrack,1)),contact);
                        for(int axis=0;axis<3;++axis)stroke[axis]=b[axis]-a[axis];
                    }
                    for(int a=0;a<3;++a)hand.translate[a]=start.position[a]+u*stroke[a];
                }
            };
            const auto advance=[&]{++frame.frameIndex;const auto e=probe.update(frame);assert(e.event!=SlideEvent::Failed);
                if(probe.held()) {
                    assert(poseLease&&pose.hand==side&&pose.flags==2&&pose.fingerLocalTransformMask==0x7fff);
                    const auto& expected=profile.operatingFingers[side==Hand::Left?0:1];assert(expected.hand==side);
                    for(int i=0;i<15;++i) {
                        for(int j=0;j<9;++j)assert(std::abs(pose.fingerLocalTransforms[i].rotate[j]-expected.joints[i].rotate[j])<1e-6f);
                        for(int j=0;j<3;++j)assert(std::abs(pose.fingerLocalTransforms[i].translate[j]-expected.joints[i].translate[j])<1e-6f);
                    }
                }else assert(!poseLease);return e;};
            place(0);assert(advance().event==SlideEvent::Grabbed&&probe.operatingHand()==side);
            place(.65f);for(int i=0;i<45;++i)advance();
            assert(probe.progress()>.2f);
            grip=false;advance();assert(!probe.held());assert(probe.clear().event!=SlideEvent::Failed);
            assert(!poseLease&&!paperLease&&!inputLease);
            if(side==Hand::Left&&rotation[3]==1) {
                // A failed clear is retried before another grab can acquire.
                ++gripSequence;grip=true;assert(probe.bind(profile,binding,std::span(&target,1))==Status::Ok);place(0);advance();
                grip=false;refuseFingerClear=2;++frame.frameIndex;
                assert(probe.update(frame).event==SlideEvent::Failed&&poseLease);
                ++frame.frameIndex;
                assert(probe.update(frame).event==SlideEvent::Cancelled&&!poseLease);
                assert(probe.clear().event!=SlideEvent::Failed);
                // Magazine handoff replaces the same owner's slot. Releasing
                // the old operating grab must not erase that new full pose.
                ++gripSequence;grip=true;assert(probe.bind(profile,binding,std::span(&target,1))==Status::Ok);place(0);advance();
                animation::HandVisualAuthorityRequestV1 magazinePose;magazinePose.hand=side;magazinePose.flags=3;setPose(1,&magazinePose);
                probe.yieldFingerPose(side);grip=false;++frame.frameIndex;
                assert(probe.update(frame).event!=SlideEvent::Failed&&poseLease&&pose.flags==3);
                probe.clear();assert(poseLease);clearPose(1,side);
            }
        }
        rifleMechanism=true;gripHand=Hand::Left;
        const bool manual=profile.mechanism==Mechanism::ManualBolt;
        const auto repeat=[&](int n){for(int i=0;i<n;++i)step();};
        const auto pull=[&](float u){
            if(manual){hand=transform(Pose{});for(int i=0;i<3;++i)hand.translate[i]=profile.inputAxis[i]*profile.inputTravel*u;}
            else hand=transform(sampleSlide(profile,profile.slideTrack,u));
        };
        if(!manual)rounds=3; // one fired, one manually ejected, one chambered
        bind();step();assert(reload.ammo().chambered&&!rightGate);
        const auto beforeShot=playedSounds.size();--rounds;
        assert(reload.captureForSave(slide));
        assert(savedRounds==(manual?rounds:rounds-1));
        assert(bool(savedFlags&Chamber)==!manual&&bool(savedFlags&SpentCase)==manual);
        step();repeat(30);
        assert(playedSounds.size()==beforeShot); // native fire owns its own audio
        if(!manual) {
            grip=true;pull(0);step();pull(1);step();const auto pause=playedSounds.size();repeat(10);assert(playedSounds.size()==pause);
            grip=false;repeat(30);if(soundProfile)assert(played("pull")>0&&played("forward")>0);
        }
        if(manual) {
            assert(!reload.ammo().chambered&&rightGate&&!slide.locked()&&shells==0);
            // Halfway selects an extreme, then the full authored stroke runs.
            // A sub-threshold pull cannot eject; letting go after committing
            // opening completes it and holds open rather than springing shut.
            grip=true;pull(0);step();pull(.49f);repeat(40);assert(shells==0&&slide.progress()==0);
            pull(.51f);step();assert(slide.progress()>0&&slide.progress()<1&&shells==0);
            grip=false;repeat(45);assert(slide.progress()==1&&!slide.locked()&&shells==1&&rounds==1);
            repeat(45);assert(slide.progress()==1&&shells==1&&!reload.ammo().chambered);
            grip=true;pull(1);step();pull(.7f);repeat(40);assert(slide.progress()==1);
            pull(.49f);step();assert(!reload.ammo().chambered&&slide.progress()>0);
            grip=false;repeat(45);
            assert(reload.ammo().chambered&&!rightGate&&rounds==1&&shells==1);
        }else assert(reload.ammo().chambered&&!rightGate);
        // Last round: manual bolts stay closed/spent; self-loading bolts catch.
        rounds=0;step();repeat(30);assert(slide.locked()==!manual&&rightGate);
        if(!manual) {
            const auto dry=played("dry");triggerHeld=true;step();repeat(8);if(soundProfile)assert(played("dry")==dry+1);assert(slide.locked());triggerHeld=false;step();
            if(profile.mechanism==Mechanism::ChargingHandle) {
                const auto release=played("bolt-release"),forward=played("forward");
                grip=true;pull(0);step();pull(.4f);step();grip=false;repeat(30);
                assert(slide.progress()==0&&slide.boltProgress()==1&&slide.locked());
                if(soundProfile)assert(played("forward")==forward&&played("bolt-release")==release); // short pull never crosses the authored rear-return cue
                // Do not rebind: grabbing a caught handle cannot turn this
                // last-shot catch into an explicit manual-empty catch.
            }
        }
        reloadHeld=true;step();reloadHeld=false;repeat(5);assert(absent&&installedCollisionSuppressed);
        handAt(100);step(true);repeat(4);assert(carried&&poseLease);
        handAt(mag.travel);repeat(5);assert(contactLease&&carried);
        handAt(0);repeat(10);assert(!absent&&!carried&&consumed==1&&!installedCollisionSuppressed);
        assert(rounds==mag.capacity&&!reload.ammo().chambered);
        const auto beforeCatch=played("bolt-release"),beforeReturn=played("forward");
        if(manual) {
            const auto previous=shells;grip=true;pull(0);step();pull(.51f);step();grip=false;repeat(45);
            assert(shells==previous+1&&!slide.locked()&&slide.progress()==1&&rightGate);
            grip=true;pull(1);step();pull(.49f);step();grip=false;repeat(45);
        }else {reloadHeld=true;step();reloadHeld=false;repeat(35);}
        assert(reload.ammo().chambered&&!rightGate&&reload.ammo().magazine==mag.capacity-1);
        if(soundProfile) {
            if(profile.mechanism==Mechanism::ChargingHandle)assert(played("bolt-release")==beforeCatch+1&&played("forward")==beforeReturn);
            else assert(played("forward")>beforeReturn);
            assert(played("mag-out")>0&&played("mag-seat")>0);
            if(manual)assert(played("unlock")>0&&played("pull")>0&&played("lock")>0);
        }
        // Repeated reloads retain ownership through the native pose runtime's
        // disabled state during hand detach. No rebind or redraw between cycles.

        for(int cycle=0;cycle<2;++cycle) {
            rounds=0;step();repeat(30);assert(slide.locked()==!manual&&rightGate&&reload.bound());
            if(!manual){++gripSequence;grip=true;pull(slide.progress());step();grip=false;step();}
            reloadHeld=true;step();reloadHeld=false;repeat(5);assert(absent&&slide.locked()==!manual);
            handAt(100);step(true);repeat(4);handAt(mag.travel);repeat(5);handAt(0);repeat(10);
            assert(!absent&&rounds==mag.capacity);
            if(manual){grip=true;pull(0);step();pull(.51f);repeat(45);pull(.49f);step();grip=false;repeat(45);}
            else {reloadHeld=true;step();reloadHeld=false;repeat(35);}
            assert(reload.bound()&&paperLease&&reload.ammo().chambered&&!rightGate);
        }

        // Tactical magazine changes retain a real chambered round.
        reloadHeld=true;step();reloadHeld=false;repeat(5);assert(absent&&rounds==1&&!rightGate);
        handAt(100);step(true);repeat(4);handAt(mag.travel);repeat(5);handAt(0);repeat(10);
        assert(rounds==mag.capacity+1&&reload.ammo().chambered&&!rightGate);
        // The retained last live round must not also click; a later empty press does.
        reloadHeld=true;step();reloadHeld=false;repeat(5);
        const auto dryBefore=played("dry");triggerHeld=true;rounds=0;step();repeat(30);assert(played("dry")==dryBefore);triggerHeld=false;step();
        if(manual){grip=true;pull(0);step();pull(.51f);repeat(45);pull(.49f);step();grip=false;repeat(45);}
        assert(!reload.ammo().chambered&&slide.boltProgress()==(manual?0.f:1.f));
        assert(slide.locked()==!manual);
        triggerHeld=true;step();repeat(20);if(soundProfile)assert(played("dry")==dryBefore+1);
        triggerHeld=false;step();triggerHeld=true;step();if(soundProfile)assert(played("dry")==dryBefore+2);triggerHeld=false;step();
        slide.clear();assert(reload.clear()&&!paperLease&&!inputLease&&!contactLease);
        if(manual) {
            SlideMotion reused;Point input{};reused.begin(profile,input);
            for(int i=0;i<3;++i)input[i]=profile.inputAxis[i]*profile.inputTravel;
            reused.pull(input);reused.release();reused.tick(1);assert(reused.progress()==1);
            // Changing from a manual bolt to a catch-held self-loader must
            // restore spring return even before the next physical grab.
            reused.reset();reused.holdOpen();reused.tick(.1f);assert(reused.progress()<1);
        }
        std::cout<<"Rifle reload verified: "<<pack.weapon.plugin<<" magazine "<<magazineId<<"\n";return 0;
    }
    reloadHeld=true;bind();step();assert(paperLease&&inputLease&&!rightGate&&!absent);
    step();assert(!absent); // held at admission never replays a menu accept
    reloadHeld=false;step();rawAvailable=false;reloadHeld=true;step();rawAvailable=true;step();assert(!absent);
    reloadHeld=false;step();
    // The observed runtime press is physical right A. Only that hand is
    // reserved from native reload and allowed to run the DIAMOND action.
    leftHeld=true;step();assert(!absent&&capturedHand==Hand::Right);leftHeld=false;step();
    rounds=0;step();assert(slide.locked()&&rightGate&&drives==profile.slideTracks.size());
    // Input 1.2 pressSequence stays zero, as in ROCK while the right firing
    // gate is active. Raw firing-hand input still starts exactly one removal.
    // A long hold cannot drop the magazine, including with an empty chamber.
    reloadHeld=true;step();for(int i=0;i<45;++i)step();assert(!absent);
    reloadHeld=false;step();assert(!absent);
    busy=true;reloadHeld=true;step();assert(!absent);reloadHeld=false;step();assert(absent&&!carried&&rounds==0&&!poseLease&&installedCollisionSuppressed);
    for(int i=0;i<3;++i)step();assert(!carried); // held X cannot supply repeatedly
    reloadHeld=false;step();
    step(true);assert(spawned==0); // A pouch press cannot replace an occupied hand.
    busy=false;handAt(100);for(int i=0;i<5;++i)step();assert(spawned==0&&!carried);
    step(true);assert(spawned==1&&!carried&&!reload.ownsMagazineHand()); // Eject/free hand alone never supplies.
    step();step();assert(carried&&poseLease&&guideLease&&!leftGate&&!reservation&&reload.ownsMagazineHand());
    assert(pose.fingerLocalTransformMask==32767&&pose.flags==3);
    for(int i=0;i<15;++i)for(int j=0;j<9;++j)assert(pose.fingerLocalTransforms[i].rotate[j]==mag.fingers[i].rotate[j]);
    // A released magazine stays in the world; only the newly supplied one is
    // adopted, and a release cannot strand wrist or guide authority.
    const auto abandoned=heldReference;heldReference=0;staleHeldReference=abandoned;
    for(int i=0;i<4;++i)step();assert(references.contains(abandoned)&&!poseLease&&!guideLease&&!contactLease&&spawned==1);
    staleHeldReference=0;
    for(int i=0;i<4;++i)step();assert(spawned==1&&!heldReference);
    step(true);step();step();assert(spawned==2&&heldReference!=abandoned&&carried);
    // Ordinary carried magazines still collide away from the guide.
    const auto freeBody=references.at(heldReference);blocked=true;handAt(110);
    for(int i=0;i<4;++i)step();assert(!contactLease&&references.at(heldReference).translate[2]==freeBody.translate[2]);
    blocked=false;handAt(mag.travel);for(int i=0;i<4;++i)step();assert(carried&&contactLease);
    const auto guidedReference=heldReference;
    // Withdrawal clears suppression while retaining the same physical grab.
    handAt(100);for(int i=0;i<4;++i)step();assert(!contactLease&&heldReference==guidedReference&&poseLease);
    heldReference=0;step();assert(!contactLease&&!guideLease&&references.contains(guidedReference));
    step(true);step();step();assert(spawned==3&&heldReference!=guidedReference);
    handAt(mag.travel);for(int i=0;i<4;++i)step();assert(carried&&contactLease);
    // Dropping directly on the rail also restores collisions, without consuming.
    const auto railDrop=heldReference;heldReference=0;step();assert(!contactLease&&!guideLease&&references.contains(railDrop)&&consumed==0);
    handAt(100);step(true);step();step();assert(spawned==4&&heldReference!=railDrop);
    handAt(mag.travel);for(int i=0;i<4;++i)step();assert(contactLease&&carried);
    // All contacts are suppressed on the guide, including with the gun. Keep
    // renewing while stationary, then seat despite the simulated obstruction.
    blocked=true;const auto insertionReference=heldReference;
    for(int i=0;i<10;++i)step();assert(contactLease&&heldReference==insertionReference&&consumed==0);
    handAt(0);for(int i=0;i<8;++i)step();blocked=false;
    assert(!absent&&!carried&&rounds==mag.capacity&&!poseLease&&!leftGate&&!reservation&&slide.locked()&&rightGate&&consumed==1&&dropped==1);
    assert(reload.ammo().active&&reload.ammo().magazine==mag.capacity&&!reload.ammo().chambered);
    assert(references.contains(abandoned)&&!guideLease&&!contactLease&&!installedCollisionSuppressed);
    reloadHeld=true;step();reloadHeld=false;for(int i=0;i<30;++i)step();assert(!slide.locked()&&!slide.active()&&!rightGate&&paperLease&&shells==0);
    assert(reload.ammo().magazine==mag.capacity-1&&reload.ammo().chambered);
    // Repeat in one binding: releasing the previous catch must not disable
    // last-round catching on the next load. Touching an automatic catch must
    // not change the first button press from magazine removal to release.
    for(int cycle=0;cycle<2;++cycle) {
        while(rounds){--rounds;step();}
        assert(slide.locked()&&rightGate);
        ++gripSequence;grip=true;hand=transform(sampleSlide(profile,profile.slideTrack,1));step();
        grip=false;step();assert(slide.locked());
        reloadHeld=true;step();reloadHeld=false;step();assert(absent&&slide.locked());
        handAt(100);step(true);for(int i=0;i<5;++i)step();
        handAt(mag.travel);for(int i=0;i<5;++i)step();
        handAt(0);for(int i=0;i<10;++i)step();assert(!absent&&rounds==mag.capacity);
        reloadHeld=true;step();reloadHeld=false;for(int i=0;i<30;++i)step();
        assert(reload.ammo().chambered&&!slide.locked()&&!rightGate);
    }
    // Rack a live chamber: exactly one engine shell and one native round.
    grip=true;hand=transform(sampleSlide(profile,profile.slideTrack,0));step();
    hand=transform(sampleSlide(profile,profile.slideTrack,1));step();assert(shells==1&&rounds==mag.capacity-1);
    for(int i=0;i<5;++i)step();assert(shells==1);
    grip=false;for(int i=0;i<30;++i)step();assert(!rightGate&&paperLease);
    // Native refill/removal failure unwinds all leases without a new clone.
    failFill=true;reloadHeld=true;step();reloadHeld=false;++frame.frameIndex;physicsStep();
    assert(reload.update(frame,slide).event==SlideEvent::Failed);
    assert(!reload.bound()&&!carried&&!absent&&!paperLease&&!inputLease&&!leftGate&&!rightGate&&!reservation&&!poseLease);
    failFill=false;reloadHeld=false;bind();step();paperResult=paper::api::PaperResultV1::NotReady;
    ++frame.frameIndex;const auto denied=reload.update(frame,slide);
    assert(denied.event!=SlideEvent::Failed&&reload.bound()&&slide.bound()&&inputLease&&rightGate);
    paperResult=paper::api::PaperResultV1::Ok;step();assert(reload.bound()&&paperLease);
    // A refused collision lease must leave the native object available and
    // unwind only our guide/visual authority; it must not fake a successful seat.
    paperResult=paper::api::PaperResultV1::Ok;rounds=0;bind();step();
    reloadHeld=true;step();reloadHeld=false;handAt(100);step(true);for(int i=0;i<6;++i)step();
    assert(heldReference&&carried);const auto refusedReference=heldReference;
    denyContacts=true;handAt(mag.travel);bool refused=false;
    for(int i=0;i<5&&!refused;++i) {
        ++frame.frameIndex;physicsStep();
        refused=reload.update(frame,slide).event==SlideEvent::Failed;
    }
    assert(refused&&!reload.bound()&&!contactLease&&!guideLease&&!poseLease&&!installedCollisionSuppressed&&heldReference==refusedReference&&references.contains(refusedReference));
    denyContacts=false;reloadHeld=false;bind();step();denyInstalledCollision=true;reloadHeld=true;step();reloadHeld=false;
    ++frame.frameIndex;physicsStep();
    assert(reload.update(frame,slide).event==SlideEvent::Failed);
    assert(!reload.bound()&&!installedCollisionSuppressed&&!contactLease&&!guideLease&&!poseLease&&!absent);
    // Draw and carry a spare while the installed magazine remains seated.
    denyInstalledCollision=false;reloadHeld=false;heldReference=0;rounds=mag.capacity;handAt(100);bind();step();
    const auto beforeSpare=spawned;step(true);step(true);step(true);
    assert(spawned==beforeSpare+1&&heldReference&&!absent&&!installedCollisionSuppressed&&!reload.ownsMagazineHand());
    const auto spare=heldReference;reloadHeld=true;step();reloadHeld=false;step();
    assert(absent&&heldReference==spare&&spawned==beforeSpare+1&&poseLease&&guideLease);
    // A manually recovered magazine uses the same insertion path, without any
    // fresh spawn or duplicate. It is not necessary to draw another from pouch.
    heldReference=0;step();for(int i=0;i<3;++i)step();assert(spawned==beforeSpare+1);
    heldReference=spare;step();assert(guideLease&&poseLease&&spawned==beforeSpare+1);
    // Tactical reload: ejecting a loaded magazine retains exactly one round.
    assert(rounds==1&&!rightGate);
    handAt(mag.travel);for(int i=0;i<5;++i)step();handAt(0);for(int i=0;i<8;++i)step();
    assert(!absent&&rounds==mag.capacity+1&&!rightGate&&!slide.active());
    assert(reload.ammo().magazinePresent&&reload.ammo().magazine==mag.capacity&&reload.ammo().chambered);
    --rounds;step();assert(rounds==mag.capacity&&!rightGate); // fire immediately, no rack
    reloadHeld=true;step();reloadHeld=false;for(int i=0;i<5;++i)step();
    assert(absent&&rounds==1&&!rightGate);
    assert(!reload.ammo().magazinePresent&&reload.ammo().magazine==0&&reload.ammo().chambered);
    const auto dryBeforeShot=std::count(playedSounds.begin(),playedSounds.end(),0x1dacd);
    triggerHeld=true;rounds=0;step();assert(rightGate); // retained chamber can fire once without a magazine
    assert(std::count(playedSounds.begin(),playedSounds.end(),0x1dacd)==dryBeforeShot); // last live shot is not a dry click
    triggerHeld=false;step();
    assert(reload.ammo().magazine==0&&!reload.ammo().chambered);
    assert(slide.locked()); // A real retained-round shot catches without a magazine.
    reloadHeld=true;step();reloadHeld=false;for(int i=0;i<30;++i)step();assert(!slide.locked());
    // An empty full manual pull stays back, including over-pull and release.
    ++gripSequence;grip=true;hand=transform(sampleSlide(profile,profile.slideTrack,0));step();
    hand=transform(sampleSlide(profile,profile.slideTrack,1));step();assert(slide.locked());
    for(int k=0;k<3;++k)hand.translate[k]+=hand.translate[k]-transform(sampleSlide(profile,profile.slideTrack,0)).translate[k];
    step();grip=false;for(int i=0;i<30;++i)step();assert(slide.locked()&&rightGate&&rounds==0);
    if(soundProfile){
        const auto dry=played("dry");triggerHeld=true;step();for(int i=0;i<20;++i)step();
        assert(played("dry")==dry+1&&slide.locked()&&rounds==0);
        triggerHeld=false;step();triggerHeld=true;step();assert(played("dry")==dry+2);
        triggerHeld=false;step();
    }
    reloadHeld=true;step();reloadHeld=false;for(int i=0;i<30;++i)step();assert(!slide.locked()&&!slide.active()&&rightGate&&rounds==0);
    // Repeating the empty gesture re-latches; explicit release cannot create ammo.
    ++gripSequence;grip=true;hand=transform(sampleSlide(profile,profile.slideTrack,0));step();
    hand=transform(sampleSlide(profile,profile.slideTrack,1));step();grip=false;for(int i=0;i<30;++i)step();assert(slide.locked());
    assert(reload.clear()&&!guideLease&&!poseLease&&!installedCollisionSuppressed);
    // A real manual pull from closed ejects the last chambered round and
    // catches empty. This distinct catch is released by the button.
    rounds=1;reloadHeld=false;bind();step();assert(!slide.locked());
    ++gripSequence;grip=true;hand=transform(sampleSlide(profile,profile.slideTrack,0));step();
    hand=transform(sampleSlide(profile,profile.slideTrack,1));step();assert(slide.locked()&&rounds==0);
    grip=false;step();reloadHeld=true;step();reloadHeld=false;for(int i=0;i<30;++i)step();
    assert(!slide.locked()&&!slide.active()&&!absent&&rounds==0&&rightGate);
    if(soundProfile){
        const auto dryCount=[&]{return std::count(playedSounds.begin(),playedSounds.end(),0x1dacd);};
        const auto prior=dryCount();triggerHeld=true;step();for(int i=0;i<30;++i)step();assert(dryCount()==prior+1);
        triggerHeld=false;step();triggerHeld=true;step();assert(dryCount()==prior+2);
        rawAvailable=false;step();rawAvailable=true;step();assert(dryCount()==prior+2);
        triggerHeld=false;step();triggerHeld=true;step();assert(dryCount()==prior+3);
        const auto cueCount=[&](const std::string& id){const auto c=std::find_if(soundProfile->cues.begin(),soundProfile->cues.end(),[&](const auto& s){return s.id==id;});assert(c!=soundProfile->cues.end());return std::count(playedSounds.begin(),playedSounds.end(),c->descriptor.localId);};
        assert(cueCount("pull")>0&&cueCount("forward")>0&&cueCount("mag-out")>0&&cueCount("mag-seat")>0);
    }
    assert(reload.clear());
    std::cout<<"PASS: production reload loop, empty lock, firing-hand capture, busy-hand supply, authored insertion, release, single shell/round, failure cleanup\n";
}
