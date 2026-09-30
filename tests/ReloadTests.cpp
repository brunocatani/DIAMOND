#include "ReloadDriver.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <spdlog/spdlog.h>

namespace test {
using namespace rock::api;
core::SnapshotV1 frame;
paper::api::PaperRuntimeStateV1 paper;
weapon::EquippedWeaponStateV1 weapon;
Transform hand;
std::uint64_t gripSequence=1;
std::uint32_t rounds=2,shells{},drives{};
bool busy{},grip{},paperLease{},inputLease{},leftGate{},rightGate{},reservation{},poseLease{},absent{},carried{},failFill{};
bool reloadHeld{},leftHeld{},rawAvailable=true;
Hand capturedHand=Hand::None;
paper::api::PaperResultV1 paperResult=paper::api::PaperResultV1::Ok;
animation::HandVisualAuthorityRequestV1 pose;
Status ROCK_CALL targets(OwnerToken,const weaponparts::WeaponPartTargetV1*,std::uint32_t) noexcept{return Status::Ok;}
Status ROCK_CALL clearTargets(OwnerToken) noexcept{return Status::Ok;}
Status ROCK_CALL drive(OwnerToken,const weaponparts::WeaponPartDriveTargetV1*,std::uint32_t n) noexcept{assert(paperLease&&rightGate);drives=n;return Status::Ok;}
Status ROCK_CALL clearDrive(OwnerToken) noexcept{drives=0;return Status::Ok;}
Status ROCK_CALL results(OwnerToken owner,weaponparts::WeaponPartDriveApplicationResultV1* out,std::uint32_t,std::uint32_t* n) noexcept {
    *n=drives;for(std::uint32_t i=0;i<drives;++i){out[i]={};out[i].ownerToken=owner;out[i].groupId=1;out[i].weaponGenerationKey=weapon.weaponGenerationKey;out[i].frameIndex=frame.frameIndex;out[i].result=weaponparts::WeaponPartDriveApplicationV1::Applied;}return Status::Ok;
}
Status ROCK_CALL readWeapon(OwnerToken,weapon::EquippedWeaponStateV1* out) noexcept{*out=weapon;return Status::Ok;}
Status ROCK_CALL primary(OwnerToken,Hand* out) noexcept{*out=Hand::Right;return Status::Ok;}
Status ROCK_CALL source(OwnerToken,std::uint64_t generation,std::uint64_t key,weaponparts::SourcePoseV1* out) noexcept{*out={};out->weaponGenerationKey=generation;out->sourceKey=key;out->world=out->weaponRootLocal=diamond::transform(diamond::Pose{});return Status::Ok;}
Status ROCK_CALL readGrip(OwnerToken owner,Hand h,weaponparts::WeaponPartGripStateV1* out) noexcept {
    *out={};if(grip&&h==Hand::Left){out->active=out->attachOnly=1;out->hand=h;out->gripSequence=gripSequence;out->weaponGenerationKey=weapon.weaponGenerationKey;out->providerOwnerToken=owner;out->providerGroupId=1;}return Status::Ok;
}
Status ROCK_CALL readHand(OwnerToken,Hand h,hands::HandFrameV1* out) noexcept {
    *out={};out->flags=1;out->hand=h;out->transform=hand;out->frameIndex=frame.frameIndex;out->worldGeneration=frame.worldGeneration;out->skeletonGeneration=frame.skeletonGeneration;out->providerGeneration=frame.providerGeneration;return Status::Ok;
}
Status ROCK_CALL suppress(OwnerToken,const input::HandInputSuppressionRequestV1* value) noexcept{(value->hand==Hand::Left?leftGate:rightGate)=true;return Status::Ok;}
Status ROCK_CALL clearGate(OwnerToken,Hand h) noexcept{(h==Hand::Left?leftGate:rightGate)=false;return Status::Ok;}
Status ROCK_CALL sample(OwnerToken,SampleV1* s) noexcept{*s={};s->frameIndex=frame.frameIndex;s->worldGeneration=frame.worldGeneration;s->skeletonGeneration=frame.skeletonGeneration;s->providerGeneration=frame.providerGeneration;return Status::Ok;}
Status ROCK_CALL capture(OwnerToken,const input::v1_2::ReloadInputRequest* request) noexcept{assert(request->hand==Hand::Right);capturedHand=request->hand;inputLease=true;return Status::Ok;}
Status ROCK_CALL clearCapture(OwnerToken) noexcept{inputLease=false;capturedHand=Hand::None;return Status::Ok;}
Status ROCK_CALL button(OwnerToken owner,input::v1_2::ReloadInputState* s) noexcept{*s={};s->active=inputLease;s->owner=owner;s->hand=capturedHand;return Status::Ok;}
Status ROCK_CALL rawButton(OwnerToken,Hand h,std::uint32_t id,input::RawWandButtonStateV1* s) noexcept {
    assert(id==7);*s={};s->available=rawAvailable;s->held=h==Hand::Right?reloadHeld:leftHeld;s->sampleSequence=frame.frameIndex;
    s->availabilityReason=rawAvailable?input::InputAvailabilityReasonV1::Available:input::InputAvailabilityReasonV1::BlockingMenu;return Status::Ok;
}
Status ROCK_CALL interaction(OwnerToken,Hand h,grab::HandInteractionStateV1* s) noexcept {
    *s={};s->hand=h;s->flags=1|(busy?8:0);s->phase=busy?grab::HandInteractionPhaseV1::Holding:grab::HandInteractionPhaseV1::Idle;s->frameIndex=frame.frameIndex;s->worldGeneration=frame.worldGeneration;s->skeletonGeneration=frame.skeletonGeneration;s->providerGeneration=frame.providerGeneration;return Status::Ok;
}
Status ROCK_CALL reserve(OwnerToken,const grab::OffhandReservationRequestV1*) noexcept{reservation=true;return Status::Ok;}
Status ROCK_CALL clearReserve(OwnerToken) noexcept{reservation=false;return Status::Ok;}
Status ROCK_CALL setPose(OwnerToken,const animation::HandVisualAuthorityRequestV1* p) noexcept{pose=*p;poseLease=true;return Status::Ok;}
Status ROCK_CALL clearPose(OwnerToken,Hand) noexcept{poseLease=false;return Status::Ok;}
paper::api::PaperResultV1 PAPER_CALL acquire(std::uint64_t,const paper::physical_reload::Request*) noexcept{if(paperResult==paper::api::PaperResultV1::Ok)paperLease=true;return paperResult;}
paper::api::PaperResultV1 PAPER_CALL clearPaper(std::uint64_t) noexcept{paperLease=false;return paper::api::PaperResultV1::Ok;}
paper::api::PaperResultV1 PAPER_CALL readPaper(std::uint64_t owner,paper::physical_reload::State* s) noexcept{*s={};s->active=paperLease;s->owner=owner;return paper::api::PaperResultV1::Ok;}
}
// Test the production orchestrator through its existing native boundary. These
// definitions replace ONLY NativeReload.cpp in this test executable.
namespace diamond {
struct NativeReload::Scene {};
NativeReload::NativeReload()=default;
NativeReload::~NativeReload()=default;
bool NativeReload::initialize() noexcept{return true;}
bool NativeReload::count(std::uint32_t,std::uint32_t& out) const noexcept{out=test::rounds;return true;}
bool NativeReload::fill(std::uint32_t,std::uint32_t n) const noexcept{if(test::failFill)return false;test::rounds=n;return true;}
bool NativeReload::ejectShell(std::uint32_t) const noexcept{++test::shells;return true;}
bool NativeReload::bindMagazine(const MagazineProfile&,rock::api::OwnerToken,const rock::api::weaponparts::ApiV1&,std::uint32_t,std::uint64_t,std::span<const rock::api::weaponparts::SourceV1>){return true;}
bool NativeReload::present(const rock::api::Transform&,bool absent,bool carried) noexcept{test::absent=absent;test::carried=carried;return true;}
void NativeReload::clear() noexcept{test::absent=test::carried=false;}
}
int main(int argc,char** argv) {
    using namespace diamond;using namespace test;
    spdlog::set_level(spdlog::level::off);assert(argc==3);
    const auto pack=loadSlidePack(argv[1]);const auto magazines=loadMagazines(argv[2]);
    const auto& profile=std::find_if(pack.variants.begin(),pack.variants.end(),[](const auto& v){return v.receiver.localId==0xfaf&&v.magazine.localId==0xfa4;})->profile;
    const auto& mag=*std::find_if(magazines.begin(),magazines.end(),[](const auto& m){return m.record.localId==0xfa4;});
    weaponparts::ApiV1 parts{};parts.setWeaponPartTargetsV1=&targets;parts.clearWeaponPartTargetsV1=&clearTargets;
    parts.setWeaponPartDriveTargetsV1=&drive;parts.clearWeaponPartDriveTargetsV1=&clearDrive;parts.copyWeaponPartDriveApplicationResultsV1=&results;
    parts.getWeaponPartGripStateV1=&readGrip;parts.querySourcePose=&source;
    hands::ApiV1 hands{};hands.getHandFrameV1=&readHand;
    weapon::ApiV1 weapons{};weapons.getEquippedWeaponStateV1=&readWeapon;weapons.getPrimaryHandV1=&primary;
    input::v1_2::Api input{};input.v1_1.v1.setHandInputSuppressionV1=&suppress;input.v1_1.v1.clearHandInputSuppressionV1=&clearGate;input.v1_1.v1.getSample=&sample;
    input.v1_1.v1.getRawWandButtonStateV1=&rawButton;
    input.setReloadInput=&capture;input.clearReloadInput=&clearCapture;input.getReloadInput=&button;
    grab::ApiV1 grabApi{};grabApi.getHandInteractionStateV1=&interaction;grabApi.acquireOffhandReservationV1=&reserve;grabApi.renewOffhandReservationV1=&reserve;grabApi.releaseOffhandReservationV1=&clearReserve;
    animation::ApiV1 animation{};animation.setHandVisualAuthorityV1=&setPose;animation.clearHandVisualAuthorityV1=&clearPose;
    paper::physical_reload::ApiV1 paperApi{};paperApi.acquire=&acquire;paperApi.clear=&clearPaper;paperApi.read=&readPaper;
    frame.providerReady=frame.frikSkeletonReady=1;frame.worldGeneration=1;frame.skeletonGeneration=2;frame.providerGeneration=3;
    frame.lifecycleFlags=static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed)|static_cast<std::uint32_t>(core::LifecycleFlag::VisualWriteAllowed);frame.deltaSeconds=1.f/90;
    test::weapon.weaponFormId=100;test::weapon.weaponGenerationKey=11;test::weapon.flags=1|512;
    test::paper.weaponFormId=100;test::paper.weaponGenerationKey=11;test::paper.worldGeneration=1;test::paper.skeletonGeneration=2;test::paper.rockProviderGeneration=3;test::paper.paperProviderGeneration=4;
    SlideBinding binding;binding.weaponForm=100;binding.generation=11;binding.anchorKey=9;
    for(auto track:profile.slideTracks)binding.trackKeys[track]=100+track;
    SlideServices services{1,2,&parts,&hands,&weapons,&input.v1_1.v1,&paperApi,true};
    SlideDriver slide;slide.connect(services);ReloadDriver reload;assert(reload.connect({services,&input,&animation,&grabApi}));
    weaponparts::WeaponPartTargetV1 target;
    const auto bind=[&]{assert(slide.bind(profile,binding,std::span(&target,1))==Status::Ok);assert(reload.bind(mag,binding,{}));slide.externalControl(true);};
    const auto step=[&]{++frame.frameIndex;test::paper.frameIndex=frame.frameIndex;auto event=reload.update(frame,test::paper,slide);
        if(event.event==SlideEvent::Failed)std::cerr<<"Frame "<<frame.frameIndex<<": "<<event.reason<<" status="<<event.status<<std::endl;
        assert(event.event!=SlideEvent::Failed);};
    const auto handAt=[&](float distance){auto p=mag.seat;for(int i=0;i<3;++i)p.translate[i]+=mag.outward[i]*distance;hand=compose(p,mag.handInMagazine);};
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
    busy=true;reloadHeld=true;step();assert(absent&&!carried&&rounds==0&&!poseLease);
    for(int i=0;i<3;++i)step();assert(!carried); // held X cannot supply repeatedly
    reloadHeld=false;step();
    busy=false;handAt(100);step();assert(carried&&poseLease&&leftGate&&reservation);
    assert(pose.fingerLocalTransformMask==32767&&pose.flags==3);
    for(int i=0;i<15;++i)for(int j=0;j<9;++j)assert(pose.fingerLocalTransforms[i].rotate[j]==mag.fingers[i].rotate[j]);
    handAt(mag.travel);step();assert(carried);
    handAt(0);step();assert(!absent&&!carried&&rounds==mag.capacity&&!poseLease&&!leftGate&&!reservation&&slide.locked()&&rightGate);
    reloadHeld=true;step();reloadHeld=false;for(int i=0;i<30;++i)step();assert(!slide.locked()&&!slide.active()&&!rightGate&&paperLease&&shells==0);
    // Rack a live chamber: exactly one engine shell and one native round.
    grip=true;hand=transform(sampleSlide(profile,profile.slideTrack,0));step();
    hand=transform(sampleSlide(profile,profile.slideTrack,1));step();assert(shells==1&&rounds==mag.capacity-1);
    for(int i=0;i<5;++i)step();assert(shells==1);
    grip=false;for(int i=0;i<30;++i)step();assert(!rightGate&&paperLease);
    // Native refill/removal failure unwinds all leases without a new clone.
    failFill=true;reloadHeld=true;++frame.frameIndex;test::paper.frameIndex=frame.frameIndex;
    assert(reload.update(frame,test::paper,slide).event==SlideEvent::Failed);
    assert(!reload.bound()&&!carried&&!absent&&!paperLease&&!inputLease&&!leftGate&&!rightGate&&!reservation&&!poseLease);
    failFill=false;reloadHeld=false;bind();step();paperResult=paper::api::PaperResultV1::NotReady;
    ++frame.frameIndex;test::paper.frameIndex=frame.frameIndex;const auto denied=reload.update(frame,test::paper,slide);
    assert(denied.event==SlideEvent::Failed&&denied.status==static_cast<std::uint32_t>(paperResult));
    assert(!reload.bound()&&!paperLease&&!inputLease);
    std::cout<<"PASS: production reload loop, empty lock, firing-hand capture, busy-hand supply, authored insertion, release, single shell/round, failure cleanup\n";
}
