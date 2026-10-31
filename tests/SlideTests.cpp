#include "SlideDriver.h"
#include "GrabLocations.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <iostream>

namespace {
using namespace rock::api;
namespace parts=rock::api::weaponparts;
core::SnapshotV1 frame;

weapon::EquippedWeaponStateV1 equipped;
Transform authorInRoot,authorWorld;
diamond::Point handPoint;
std::array<parts::WeaponPartDriveTargetV1,64> submitted;
std::uint32_t submittedCount{};
std::uint64_t gripSequence=1;
bool held{},targets{},paperLease{},inputGate{},handValid=true,refusePaper{},rejectDrive{},noResults{},failClearOnce{};
Hand firingHand=Hand::Right,operatingHand=Hand::Left;
unsigned targetClears{},driveClears{};

Status ROCK_CALL setTargets(OwnerToken,const parts::WeaponPartTargetV1*,std::uint32_t count) noexcept {targets=count>0;return Status::Ok;}
Status ROCK_CALL clearTargets(OwnerToken) noexcept {targets=false;++targetClears;return Status::Ok;}
Status ROCK_CALL drive(OwnerToken,const parts::WeaponPartDriveTargetV1* values,std::uint32_t count) noexcept {
    assert(paperLease&&count<=submitted.size());submittedCount=count;std::copy_n(values,count,submitted.begin());return Status::Ok;
}
Status ROCK_CALL clearDrive(OwnerToken) noexcept {if(failClearOnce){failClearOnce=false;return Status::Busy;}submittedCount=0;++driveClears;return Status::Ok;}
Status ROCK_CALL getGrip(OwnerToken owner,Hand hand,parts::WeaponPartGripStateV1* out) noexcept {
    *out={};if(held&&hand==operatingHand){out->active=out->attachOnly=1;out->hand=hand;out->gripSequence=gripSequence;
        out->weaponGenerationKey=equipped.weaponGenerationKey;out->providerOwnerToken=owner;out->providerGroupId=1;}
    return Status::Ok;
}
Status ROCK_CALL getHand(OwnerToken,Hand hand,hands::HandFrameV1* out) noexcept {
    *out={};if(!handValid)return Status::NotReady;
    out->hand=hand;out->flags=1;out->frameIndex=frame.frameIndex;out->worldGeneration=frame.worldGeneration;
    out->skeletonGeneration=frame.skeletonGeneration;out->providerGeneration=frame.providerGeneration;
    out->transform=authorWorld;const auto world=diamond::transformPoint(authorWorld,handPoint);std::copy(world.begin(),world.end(),out->transform.translate);return Status::Ok;
}
Status ROCK_CALL getSource(OwnerToken,std::uint64_t generation,std::uint64_t key,parts::SourcePoseV1* out) noexcept {
    if(key!=9||generation!=equipped.weaponGenerationKey)return Status::GenerationMismatch;
    *out={};out->sourceKey=key;out->weaponGenerationKey=generation;out->weaponRootLocal=authorInRoot;out->world=authorWorld;return Status::Ok;
}
Status ROCK_CALL readWeapon(OwnerToken,weapon::EquippedWeaponStateV1* out) noexcept {*out=equipped;return Status::Ok;}
Status ROCK_CALL readFiring(OwnerToken,Hand* out) noexcept {*out=firingHand;return Status::Ok;}
Status ROCK_CALL suppress(OwnerToken,const input::v1_3::ReloadGestureRequest* value) noexcept {
    assert(value->hand==firingHand&&value->leaseFrames==2&&value->flags==1);inputGate=true;return Status::Ok;
}
Status ROCK_CALL clearInput(OwnerToken) noexcept {inputGate=false;return Status::Ok;}
paper::api::PaperResultV1 PAPER_CALL acquire(std::uint64_t,const paper::physical_reload::v3::Request* value) noexcept {
    assert(value->weaponGenerationKey==equipped.weaponGenerationKey&&value->observedFrame==frame.frameIndex);
    if(refusePaper)return paper::api::PaperResultV1::OwnerConflict;paperLease=true;return paper::api::PaperResultV1::Ok;
}
paper::api::PaperResultV1 PAPER_CALL clearPaper(std::uint64_t) noexcept {paperLease=false;return paper::api::PaperResultV1::Ok;}
Status ROCK_CALL results(OwnerToken owner,parts::WeaponPartDriveApplicationResultV1* out,std::uint32_t capacity,std::uint32_t* count) noexcept {
    assert(capacity>=submittedCount);*count=noResults?0:submittedCount;
    for(std::uint32_t i=0;i<*count;++i){out[i]={};out[i].ownerToken=owner;out[i].groupId=1;out[i].weaponGenerationKey=equipped.weaponGenerationKey;
        out[i].frameIndex=frame.frameIndex;out[i].result=rejectDrive?parts::WeaponPartDriveApplicationV1::LostPriority:parts::WeaponPartDriveApplicationV1::Applied;}
    return Status::Ok;
}
diamond::SlideUpdate step(diamond::SlideDriver& driver){++frame.frameIndex;return driver.update(frame);}
float difference(const Transform& a,const Transform& b){float max=0;for(int i=0;i<9;++i)max=std::max(max,std::abs(a.rotate[i]-b.rotate[i]));for(int i=0;i<3;++i)max=std::max(max,std::abs(a.translate[i]-b.translate[i]));return std::max(max,std::abs(a.scale-b.scale));}
diamond::Point quaternionPoint(const diamond::Pose& pose,const diamond::Point& point){
    // Independent q*v*q^-1 reference for the authoring convention. This checks
    // the Ni-matrix transpose, not only a compose/inverse round trip.
    const auto& q=pose.quaternion;
    const diamond::Point t{2*(q[1]*point[2]-q[2]*point[1]),2*(q[2]*point[0]-q[0]*point[2]),2*(q[0]*point[1]-q[1]*point[0])};
    const diamond::Point cross{q[1]*t[2]-q[2]*t[1],q[2]*t[0]-q[0]*t[2],q[0]*t[1]-q[1]*t[0]};
    diamond::Point result;for(int i=0;i<3;++i)result[i]=pose.position[i]+pose.scale*(point[i]+q[3]*t[i]+cross[i]);return result;
}
}
int main(int argc,char** argv) {
    if(argc==3&&std::string_view(argv[1])=="--firing-capture") {
        const auto pack=diamond::loadSlidePack(argv[2]);
        bool movingFollower=false;
        for(const auto& variant:pack.variants) {
            const auto& p=variant.profile;
            const auto handle=diamond::sampleSlide(p,p.slideTrack,0);
            for(std::uint32_t track=0;track<p.tracks.size();++track) {
                const auto& source=p.tracks[track];
                if(!source.boltFollower||source.firePoses.empty())continue;
                for(std::size_t i=0;i<source.firePoses.size();++i) {
                    const float seconds=p.fireDuration*float(i)/float(source.firePoses.size()-1);
                    const auto actual=diamond::sampleMechanism(p,track,0,false,false,seconds);
                    const auto stationary=diamond::sampleMechanism(p,p.slideTrack,0,false,false,seconds);
                    for(int axis=0;axis<3;++axis) {
                        assert(std::abs(actual.position[axis]-source.firePoses[i].position[axis])<.0001f);
                        assert(std::abs(stationary.position[axis]-handle.position[axis])<.0001f);
                        movingFollower|=std::abs(actual.position[axis]-source.firePoses.front().position[axis])>.01f;
                    }
                    for(int axis=0;axis<4;++axis)
                        assert(std::abs(actual.quaternion[axis]-source.firePoses[i].quaternion[axis])<.0001f);
                }
            }
        }
        assert(movingFollower);
        std::cout<<"PASS captured native firing followers and stationary handle\n";return 0;
    }
    if(argc==3&&std::string_view(argv[1])=="--controller-capture") {
        try {
        const auto pack=diamond::loadSlidePack(argv[2]);
        assert(!pack.variants.empty());
        for(const auto& variant:pack.variants) {
            const auto& p=variant.profile;
            assert(p.mechanism==diamond::Mechanism::ChargingHandle);
            const auto track=p.tracks[p.slideTrack].grabPoses.empty()?p.slideTrack:p.boltTrack;
            const auto closed=diamond::sampleSlide(p,track,0),open=diamond::sampleSlide(p,track,1);
            diamond::Point start=closed.position,delta{};
            for(int i=0;i<3;++i)delta[i]=open.position[i]-closed.position[i];
            diamond::SlideMotion motion;assert(motion.begin(p,start));
            for(float fraction:{.25f,.5f,.75f,1.f}) {
                diamond::Point hand;for(int i=0;i<3;++i)hand[i]=start[i]+fraction*delta[i];
                motion.pull(hand);assert(std::abs(motion.progress()-fraction)<.001f);
            }
        }
        std::cout<<"PASS captured charging-handle controller travel\n";return 0;
        } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
    }
    if(argc==4&&std::string_view(argv[1])=="--cell-capture") {
        auto pack=diamond::loadSlidePack(argv[2]);
        const auto points=diamond::loadGrabLocations(argv[3]);
        assert(diamond::applyGrabLocations(pack,points)>0);
        for(const auto& variant:pack.variants) {
            const auto& profile=variant.profile;
            assert(profile.mechanism==diamond::Mechanism::CellLever&&profile.grabPoints&&!profile.grabPoints->empty());
            const auto contact=profile.grabPoints->front().position;
            const auto closed=quaternionPoint(diamond::sampleSlide(profile,profile.slideTrack,0),contact);
            const auto open=quaternionPoint(diamond::sampleSlide(profile,profile.slideTrack,1),contact);
            diamond::SlideMotion motion;assert(motion.begin(profile,closed));
            for(float fraction:{.25f,.5f,.75f,1.f}) {
                diamond::Point hand;for(int axis=0;axis<3;++axis)hand[axis]=closed[axis]+fraction*(open[axis]-closed[axis]);
                motion.pull(hand);assert(std::abs(motion.progress()-fraction)<.001f);
            }
            motion.release();motion.tick(1);assert(std::abs(motion.progress()-1)<.001f);
            assert(motion.begin(profile,open));motion.pull(closed);assert(motion.progress()<.001f);
        }
        std::cout<<"PASS captured cell-door contact travel, held opening and manual closure\n";return 0;
    }
    if(argc==2&&std::string_view(argv[1])=="--cell-lever") {
        diamond::Profile cell;cell.mechanism=diamond::Mechanism::CellLever;cell.springReturn=false;
        cell.frames=3;cell.openFrame=0;cell.closedFrame=2;cell.slideTrack=cell.boltTrack=0;
        diamond::Track lever;lever.poses={diamond::Pose{{0,0,0},{0,0,.70710678f,.70710678f},1},diamond::Pose{{0,0,0},{0,0,.38268343f,.92387953f},1},diamond::Pose{{0,0,0},{0,0,0,1},1}};
        cell.tracks.push_back(lever);
        diamond::SlideMotion motion;
        assert(motion.begin(cell,{2,0,0}));motion.pull({0,2,0});assert(std::abs(motion.progress()-1)<.001f);
        motion.release();motion.tick(5);assert(std::abs(motion.progress()-1)<.001f);
        diamond::MechanismState saved{1,1,0,diamond::MechanismState::Stored|diamond::MechanismState::Ejected};
        motion.restore(cell,saved);motion.tick(5);assert(std::abs(motion.progress()-1)<.001f);
        assert(motion.begin(cell,{0,2,0}));motion.pull({2,0,0});assert(motion.progress()<.001f);
        motion.restore(cell,saved);motion.close();motion.tick(.1f);assert(motion.progress()>0&&motion.progress()<1);
        auto closing=saved;closing.operating=motion.progress();closing.flags|=diamond::MechanismState::Closing;
        motion.restore(cell,closing);motion.tick(1);assert(motion.progress()==0);
        const auto rest=diamond::sampleMechanism(cell,0,0,false,true,.1f);
        assert(std::abs(rest.quaternion[3]-1)<.001f);
        return 0;
    }
    assert(argc==2);const auto pack=diamond::loadSlidePack(argv[1]);
    const auto variant=std::find_if(pack.variants.begin(),pack.variants.end(),[](const auto& v){return v.receiver.localId==0xfaf&&v.magazine.localId==0xfa4;});
    assert(variant!=pack.variants.end());const auto& profile=variant->profile;
    assert(profile.slideTracks.size()==4);
    diamond::Pose framePose{{8,-3,4},{0,0,.3826834324f,.9238795325f},1.2f};
    authorInRoot=diamond::transform(framePose);
    // Loose presentation accumulates native parents before converting the
    // submitted root-local drive back to its immediate parent. Zero-initialized
    // API transforms collapse every basis vector and make the part disappear.
    assert(!diamond::validTransform(Transform{}));
    auto parentRoot=diamond::identityTransform();
    parentRoot=diamond::compose(parentRoot,authorInRoot);
    const auto partLocal=diamond::transform(diamond::Pose{{3,7,-2},{0,.2588190451f,0,.9659258263f},.8f});
    const auto submittedRoot=diamond::compose(parentRoot,partLocal);
    const auto savedLocal=diamond::compose(diamond::inverse(parentRoot),submittedRoot);
    assert(diamond::validTransform(savedLocal));
    assert(difference(savedLocal,partLocal)<.0001f);
    const auto directRootPart=diamond::compose(diamond::inverse(diamond::identityTransform()),partLocal);
    assert(difference(directRootPart,partLocal)<.0001f);
    auto moved=framePose;moved.position={1200,-3400,850};moved.quaternion={.3826834324f,0,0,.9238795325f};
    authorWorld=diamond::transform(moved);
    assert(diamond::validTransform(authorWorld));
    const diamond::Point point{2,3,4};const auto roundtrip=diamond::transformPoint(diamond::inverse(authorWorld),diamond::transformPoint(authorWorld,point));
    for(int i=0;i<3;++i)assert(std::abs(roundtrip[i]-point[i])<.0005f);
    const auto combined=diamond::compose(authorWorld,authorInRoot);
    const auto direct=diamond::transformPoint(combined,point),nested=diamond::transformPoint(authorWorld,diamond::transformPoint(authorInRoot,point));
    for(int i=0;i<3;++i)assert(std::abs(direct[i]-nested[i])<.001f);

    parts::ApiV1 partsApi;partsApi.setWeaponPartTargetsV1=&setTargets;partsApi.clearWeaponPartTargetsV1=&clearTargets;
    partsApi.setWeaponPartDriveTargetsV1=&drive;partsApi.clearWeaponPartDriveTargetsV1=&clearDrive;
    partsApi.getWeaponPartGripStateV1=&getGrip;partsApi.querySourcePose=&getSource;partsApi.copyWeaponPartDriveApplicationResultsV1=&results;
    hands::ApiV1 handsApi;handsApi.getHandFrameV1=&getHand;
    weapon::ApiV1 weaponApi;weaponApi.getEquippedWeaponStateV1=&readWeapon;weaponApi.getPrimaryHandV1=&readFiring;
    input::v1_4::Api inputApi;inputApi.setGameplayReloadGesture=&suppress;inputApi.v1_3.clearReloadGesture=&clearInput;
    inputApi.v1_3.v1_2.v1_1.v1.getSample=[](OwnerToken,SampleV1* out) noexcept { *out={};out->frameIndex=frame.frameIndex;out->worldGeneration=frame.worldGeneration;out->skeletonGeneration=frame.skeletonGeneration;out->providerGeneration=frame.providerGeneration;return Status::Ok;};
    paper::physical_reload::v3::Api paperApi;paperApi.acquire=&acquire;paperApi.clear=&clearPaper;
    diamond::SlideDriver driver;driver.connect({1,2,&partsApi,&handsApi,&weaponApi,&inputApi,&paperApi});
    frame.providerReady=frame.frikSkeletonReady=1;frame.worldGeneration=1;frame.skeletonGeneration=2;frame.providerGeneration=3;
    frame.lifecycleFlags=static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed)|static_cast<std::uint32_t>(core::LifecycleFlag::VisualWriteAllowed);
    frame.deltaSeconds=1.f/90;
    equipped.weaponFormId=100;equipped.weaponGenerationKey=11;equipped.flags=1|512;
    diamond::SlideBinding binding;binding.weaponForm=100;binding.generation=11;binding.anchorKey=9;
    for(auto track:profile.slideTracks)binding.trackKeys[track]=100+track;
    parts::WeaponPartTargetV1 target;target.flags=2|256;target.sourceKey=binding.trackKeys[profile.slideTrack];
    target.weaponGenerationKey=11;target.grabMode=parts::WeaponPartGrabModeV1::AttachOnly;target.groupId=1;target.priority=100;
    const auto bind=[&]{assert(driver.bind(profile,binding,std::span(&target,1))==Status::Ok);assert(driver.presentationDrives().empty());};
    bind();
    const diamond::MechanismState caught{1,1,1,diamond::MechanismState::Stored|diamond::MechanismState::Locked|diamond::MechanismState::Racked|diamond::MechanismState::Ejected};
    assert(driver.restoreMechanism(caught)&&driver.locked()&&driver.progress()==1);
    assert(!driver.takeEject()&&!driver.takeRack());
    assert(driver.savedMechanism().flags==caught.flags);
    driver.clear();
    auto manualProfile=profile;manualProfile.mechanism=diamond::Mechanism::ManualBolt;
    diamond::SlideMotion restored;restored.restore(manualProfile,caught);restored.tick(5);assert(restored.progress()==1);
    auto closing=caught;closing.operating=.75f;closing.manualTarget=0;closing.flags|=diamond::MechanismState::Closing;
    restored.restore(manualProfile,closing);restored.tick(manualProfile.duration);assert(restored.progress()==0);
    const diamond::Point contact{1.3f,-.4f,.8f};
    const auto closedSlide=diamond::sampleSlide(profile,profile.slideTrack,0),openSlide=diamond::sampleSlide(profile,profile.slideTrack,1);
    const auto startHand=diamond::transformPoint(diamond::transform(closedSlide),contact);
    // Controller progress is linear travel; authored animation timing is not.
    // Keep checking every original follower sample below without making the
    // input hand trace the old nonlinear animation-contact path.
    const auto pullTo=[&](float p){for(unsigned i=0;i<3;++i)handPoint[i]=startHand[i]+p*(openSlide.position[i]-closedSlide.position[i]);};
    const auto checkFollowers=[&](float p){
        assert(submittedCount==profile.slideTracks.size());
        for(std::size_t i=0;i<profile.slideTracks.size();++i){const auto track=profile.slideTracks[i];
            assert(submitted[i].sourceKey==binding.trackKeys[track]);
            assert(difference(submitted[i].targetTransform,diamond::compose(authorInRoot,diamond::transform(diamond::sampleSlide(profile,track,p))))<.003f);}
    };
    bind();assert(step(driver).event==diamond::SlideEvent::None&&!paperLease&&!inputGate);
    held=true;pullTo(0);assert(step(driver).event==diamond::SlideEvent::Grabbed);checkFollowers(0);
    const auto captured=driver.presentationDrives();
    assert(captured.size()==submittedCount);
    for(std::size_t i=0;i<captured.size();++i){
        assert(captured[i].sourceKey==submitted[i].sourceKey);
        assert(difference(captured[i].targetTransform,submitted[i].targetTransform)<.0001f);
    }
    // Every source key in the complete stroke, plus intermediate poses. The
    // barrel's own translation AND rotation must survive every submitted frame.
    const auto intervals=profile.closedFrame-profile.openFrame;
    for(std::uint32_t i=0;i<=intervals*2;++i){
        const auto p=float(i)/float(intervals*2);pullTo(p);step(driver);assert(std::abs(driver.progress()-p)<.002f);checkFollowers(p);
        for(std::size_t j=0;j<submittedCount;++j)assert(difference(driver.presentationDrives()[j].targetTransform,submitted[j].targetTransform)<.0001f);
        if(i%2==0)for(std::size_t follower=0;follower<profile.slideTracks.size();++follower){
            const auto& original=profile.tracks[profile.slideTracks[follower]].poses[profile.closedFrame-i/2];
            const auto expected=quaternionPoint(framePose,quaternionPoint(original,point));
            const auto actual=diamond::transformPoint(submitted[follower].targetTransform,point);
            for(int axis=0;axis<3;++axis)assert(std::abs(expected[axis]-actual[axis])<.003f);
        }
    }
    const auto barrel=profile.slideTracks[1];assert(profile.tracks[barrel].name=="WeaponExtra1");
    const auto closedBarrel=diamond::transform(diamond::sampleSlide(profile,barrel,0)),openBarrel=diamond::transform(diamond::sampleSlide(profile,barrel,1));
    float rotationChange=0;for(int i=0;i<9;++i)rotationChange=std::max(rotationChange,std::abs(openBarrel.rotate[i]-closedBarrel.rotate[i]));
    assert(rotationChange>.01f&&std::abs(openBarrel.translate[2]-closedBarrel.translate[2])>.1f);
    // Rotating/translating the whole gun while holding still relative to it
    // must not rack the slide; raw hand and weapon are compared in one frame.
    moved.position={-1700,800,2100};moved.quaternion={0,.70710678f,0,.70710678f};authorWorld=diamond::transform(moved);
    step(driver);assert(std::abs(driver.progress()-1)<.002f);
    held=false;assert(step(driver).event==diamond::SlideEvent::Released);
    bool returned=false;for(int i=0;i<30;++i){const auto event=step(driver);if(event.event==diamond::SlideEvent::Returned){returned=true;break;}}
    assert(returned&&!paperLease&&!inputGate&&submittedCount==0&&targets);

    // Physical slide acquisition is independent of configured firing hand.
    // The provider's active AttachOnly grab remains the ownership authority.
    for(const auto primary:{Hand::Left,Hand::Right})for(const auto side:{Hand::Left,Hand::Right}) {
        held=false;driver.clear();firingHand=primary;operatingHand=side;bind();step(driver);
        ++gripSequence;held=true;pullTo(0);
        assert(step(driver).event==diamond::SlideEvent::Grabbed);
        pullTo(.6f);step(driver);assert(std::abs(driver.progress()-.6f)<.002f);
        held=false;step(driver);for(int i=0;i<30;++i)step(driver);
        assert(!paperLease&&!inputGate);
    }
    firingHand=Hand::Right;operatingHand=Hand::Left;held=false;bind();step(driver);

    // Regrabbing during spring return preserves the current stroke position.
    ++gripSequence;held=true;pullTo(0);step(driver);pullTo(.8f);step(driver);held=false;step(driver);
    const auto midway=driver.progress();++gripSequence;held=true;pullTo(midway);
    assert(step(driver).event==diamond::SlideEvent::Grabbed&&std::abs(driver.progress()-midway)<.002f);
    held=false;for(int i=0;i<30;++i)step(driver);

    ++gripSequence;held=true;pullTo(0);step(driver);pullTo(.65f);step(driver);assert(driver.progress()>.6f);
    frame.menuBlocking=1;assert(step(driver).event==diamond::SlideEvent::Cancelled);assert(!targets&&!paperLease&&!inputGate&&submittedCount==0);
    frame.menuBlocking=0;held=false;bind();step(driver);
    ++gripSequence;held=true;pullTo(0);refusePaper=true;
    assert(step(driver).event==diamond::SlideEvent::Failed&&!paperLease&&!inputGate&&submittedCount==0);
    assert(step(driver).event==diamond::SlideEvent::None); // Failed held gesture is not replayed.
    refusePaper=false;held=false;step(driver);++gripSequence;held=true;step(driver);
    rejectDrive=true;assert(step(driver).event==diamond::SlideEvent::Failed&&!paperLease&&!inputGate&&submittedCount==0);rejectDrive=false;
    held=false;step(driver);++gripSequence;held=true;step(driver);handValid=false;
    assert(step(driver).event==diamond::SlideEvent::Failed&&!paperLease&&!inputGate);handValid=true;
    held=false;step(driver);++gripSequence;held=true;step(driver);++equipped.weaponGenerationKey;
    assert(step(driver).event==diamond::SlideEvent::Cancelled&&!targets&&!paperLease&&!inputGate);
    --equipped.weaponGenerationKey;held=false;bind();step(driver);++gripSequence;held=true;pullTo(0);step(driver);noResults=true;
    bool failed=false;for(int i=0;i<5;++i)failed|=step(driver).event==diamond::SlideEvent::Failed;
    assert(failed&&!paperLease&&!inputGate&&submittedCount==0);noResults=false;
    held=false;step(driver);++gripSequence;held=true;step(driver);firingHand=Hand::Left;
    assert(step(driver).event==diamond::SlideEvent::Cancelled&&!targets&&!paperLease&&!inputGate);
    firingHand=Hand::Right;held=false;bind();step(driver);++gripSequence;held=true;pullTo(0);step(driver);pullTo(.5f);step(driver);
    failClearOnce=true;assert(driver.clear().event==diamond::SlideEvent::Failed&&paperLease&&inputGate&&submittedCount);
    assert(step(driver).event==diamond::SlideEvent::Cancelled&&!paperLease&&!inputGate&&!submittedCount&&!targets);
    driver.clear();assert(driveClears>=5&&targetClears>=2);
    // Session-level PAPER ownership survives closing; catch hold drives the
    // same complete follower group without a physical hand gesture.
    held=false;driver.externalControl(true);paperLease=true;bind();driver.lockOpen();
    for(int i=0;i<30;++i){step(driver);assert(driver.locked()&&driver.progress()==1);checkFollowers(1);assert(!driver.takeRack());}
    ++gripSequence;held=true;pullTo(1);step(driver);assert(driver.locked()&&!driver.takeRack());
    pullTo(.8f);step(driver);assert(driver.locked()&&driver.progress()==1); // cannot push through catch
    pullTo(1);
    const auto closed=diamond::transformPoint(diamond::transform(diamond::sampleSlide(profile,profile.slideTrack,0)),contact);
    const auto open=handPoint;for(int i=0;i<3;++i)handPoint[i]+=(open[i]-closed[i])*.1f;
    step(driver);assert(!driver.locked()&&!driver.takeRack());
    held=false;returned=false;for(int i=0;i<30;++i)returned|=step(driver).event==diamond::SlideEvent::Returned;
    assert(returned&&paperLease&&!inputGate); // only Runtime may clear session lease
    // A loaded manual rack emits one event; lingering or regrabbing at the
    // rear endpoint cannot emit another until the slide travels forward.
    ++gripSequence;held=true;pullTo(0);step(driver);pullTo(1);step(driver);assert(driver.takeRack());
    for(int i=0;i<5;++i){step(driver);assert(!driver.takeRack());}
    held=false;frame.deltaSeconds=0;step(driver);++gripSequence;held=true;pullTo(1);step(driver);assert(!driver.takeRack());
    pullTo(.4f);step(driver);pullTo(1);step(driver);assert(driver.takeRack());
    held=false;frame.deltaSeconds=1.f/90;driver.clear();paperLease=false;
    // Generic grab-only presentation: acquiring deploys at zero pull,
    // physical displacement samples the held curve, release restores normal.
    auto folding=profile;auto& deployed=folding.tracks[folding.slideTrack].grabPoses;
    auto closedPose=diamond::sampleSlide(profile,profile.slideTrack,0),rearPose=diamond::sampleSlide(profile,profile.slideTrack,1);
    closedPose.position[0]+=3;rearPose.position[0]+=3;deployed={closedPose,rearPose};
    driver.externalControl(false);assert(driver.bind(folding,binding,std::span(&target,1))==Status::Ok);
    held=false;step(driver);pullTo(0);++gripSequence;held=true;step(driver);
    const auto checkDeployed=[&](float p){
        const auto expected=diamond::compose(authorInRoot,diamond::transform(diamond::sampleGrabPose(folding,folding.slideTrack,p)));
        auto it=std::find_if(submitted.begin(),submitted.begin()+submittedCount,[&](const auto& d){return d.sourceKey==binding.trackKeys[folding.slideTrack];});
        assert(it!=submitted.begin()+submittedCount);for(int i=0;i<3;++i)assert(std::abs(it->targetTransform.translate[i]-expected.translate[i])<.003f);
    };
    checkDeployed(0);pullTo(.5f);step(driver);checkDeployed(.5f);
    held=false;for(int i=0;i<40;++i)step(driver);assert(!driver.held());driver.clear();
    std::cout<<"PASS: full Glock stroke and independent barrel rotation/translation, moving weapon coordinates, spring return, provider/priority/tracking failures and cleanup\n";
}
