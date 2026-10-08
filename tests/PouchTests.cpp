#include "AmmoPouch.h"
#include <cassert>
#include <limits>
#include <fstream>
#include <iterator>
#include <DIAMOND/Configuration.h>
#include "PouchSettingsMailbox.h"
#include "PouchGuide.h"
#include "PalmSample.h"
#include <thread>
#include <atomic>
using namespace diamond;
int main(int argc,char** argv) {
    {
        std::uint32_t held{};
        assert(diamond::pouchReleasedReference(held,123,rock::api::Status::Ok)==0);
        assert(diamond::pouchReleasedReference(held,0,rock::api::Status::NotReady)==0&&held==123);
        assert(diamond::pouchReleasedReference(held,123,rock::api::Status::HandUnavailable)==0); // stale published hold
        assert(diamond::pouchReleasedReference(held,0,rock::api::Status::HandUnavailable)==123);
        assert(diamond::pouchReleasedReference(held,0,rock::api::Status::HandUnavailable)==0); // exactly once
        diamond::pouchReleasedReference(held,123,rock::api::Status::Ok);
        diamond::pouchReleasedReference(held,456,rock::api::Status::Ok);
        assert(diamond::pouchReleasedReference(held,0,rock::api::Status::HandUnavailable)==456);
    }

    assert(argc==2);const std::filesystem::path path=argv[1];std::filesystem::remove(path);
    const auto config=loadPouchConfig(path,true);
    assert((config.ammoHudOffset==Point{0,0,6}));
    assert((config.indicatorOffset==Point{0,0,8})&&config.indicatorFacePlayer&&validTransform(config.indicatorRotation));
    const auto read=[&]{std::ifstream input(path);return std::string(std::istreambuf_iterator<char>(input),{});};
    const auto created=read();assert(created.find("fUpGame = 6.7656")!=std::string::npos);
    loadPouchConfig(path,true);assert(read()==created); // Existing files are never regenerated.
    const auto parent=transform({{2400,-400,50},{0,0,.70710678f,.70710678f},1.2f});
    const auto pouch=compose(parent,config.chestLocal);
    assert(insidePouch(config,pouch,transformPoint(pouch,config.grabCenter)));
    for(int axis=0;axis<3;++axis)for(const float sign:{-1.f,1.f}) {
        auto point=config.grabCenter;point[axis]+=sign*(config.grabHalfExtents[axis]-.01f);
        assert(insidePouch(config,pouch,transformPoint(pouch,point)));
        point[axis]+=sign*.02f;assert(!insidePouch(config,pouch,transformPoint(pouch,point)));
    }
    assert(!insidePouch(config,pouch,{std::numeric_limits<float>::quiet_NaN(),0,0}));
    PouchPress gesture;
    assert(!gesture.update(true,true,true,true)); // initial held input is not a press
    assert(!gesture.update(true,false,true,true));assert(gesture.update(true,true,true,true));
    for(int i=0;i<20;++i)assert(!gesture.update(true,true,true,true));
    assert(!gesture.update(true,false,false,true));assert(!gesture.update(true,true,false,true));
    assert(gesture.update(true,true,true,true)); // crossing the zone while already squeezing draws once
    for(int i=0;i<20;++i)assert(!gesture.update(true,true,true,true));
    assert(!gesture.update(true,true,false,true));assert(gesture.update(true,true,true,true));
    assert(!gesture.update(false,false,true,true));assert(!gesture.update(true,true,true,true));
    assert(!gesture.update(true,false,true,true));assert(!gesture.update(true,true,true,false));
    assert(!gesture.update(true,true,true,true)); // becoming enabled does not replay input
    gesture.reset();assert(!gesture.update(true,false,true,true));assert(gesture.update(true,true,true,true));
    gesture.reset();assert(!gesture.update(true,false,false,true));assert(!gesture.update(true,false,true,true)); // open hand never draws
    assert(!gesture.update(true,true,false,false));assert(!gesture.update(true,true,true,false));
    assert(!gesture.update(true,true,true,true)); // occupied/unsupported entry is not a deferred draw
    PouchFeedback haptic;assert(haptic.update(true,.01f,.12f));
    for(int i=0;i<10;++i)assert(!haptic.update(true,.01f,.12f));
    assert(haptic.update(true,.03f,.12f));assert(!haptic.update(false,.01f,.12f));assert(haptic.update(true,.01f,.12f));
    rock::api::grab::HandInteractionStateV1 hand;hand.flags=1;hand.phase=rock::api::grab::HandInteractionPhaseV1::Idle;
    assert(pouchHandFree(hand));
    for(const auto flag:{3,4,5,6,7,8,10,12,13,14,22,23}){hand.flags=1|(1u<<flag);assert(!pouchHandFree(hand));}
    hand.flags=1;hand.heldBodyCount=1;assert(!pouchHandFree(hand));
    {std::ofstream out(path);out<<"; custom comment\n[Pouch]\nfUpGame = -4.25\nfRotationXDegrees = 90\nfScale = 1.5\n[Feedback]\nbHaptics = false\n[Unrelated]\nKeep = intact\n";}
    const auto custom=read();const auto changed=loadPouchConfig(path,true);
    assert(changed.chestLocal.translate[0]==-4.25f&&changed.chestLocal.scale==1.5f&&!changed.haptics&&validTransform(changed.chestLocal));
    assert(read()==custom);
    assert((changed.ammoHudOffset==Point{0,0,6})); // Old INIs retain compiled HUD defaults without rewrites.
    {std::ofstream out(path,std::ios::app);out<<"[AmmoHUD]\nfOffsetRightGame = -2.5\nfOffsetUpGame = 4\nfOffsetOutwardGame = 8.1\n";}
    const auto withHud=loadPouchConfig(path);assert((withHud.ammoHudOffset==Point{-2.5f,4,8.1f}));
    assert(withHud.chestLocal.translate[0]==changed.chestLocal.translate[0]);
    {std::ofstream out(path,std::ios::app);out<<"[PouchUI]\nfIndicatorRightGame = 2\nfIndicatorUpGame = 3\nfIndicatorOutwardGame = 4\nfIndicatorTurnDegrees = 90\nbIndicatorFacePlayer = false\n";}
    const auto withIndicator=loadPouchConfig(path);assert((withIndicator.indicatorOffset==Point{2,3,4})&&!withIndicator.indicatorFacePlayer);
    assert(withIndicator.ammoHudOffset==withHud.ammoHudOffset&&withIndicator.chestLocal.translate[0]==withHud.chestLocal.translate[0]);
    // PALM's settings caller and ROCK's frame callback are different threads.
    // The production mailbox publishes complete snapshots and keeps the latest.
    PouchSettingsMailbox mailbox;std::atomic_bool done{};
    std::thread producer([&]{for(int n=1;n<=1000;++n){auto value=config;value.chestLocal.translate[0]=float(n);value.grabCenter[0]=float(-n);mailbox.publish(value);}done=true;});
    int last=0;
    while(!done.load()){if(const auto value=mailbox.take()){assert(value->chestLocal.translate[0]==-value->grabCenter[0]);last=static_cast<int>(value->chestLocal.translate[0]);}std::this_thread::yield();}
    producer.join();if(const auto value=mailbox.take())last=static_cast<int>(value->chestLocal.translate[0]);assert(last==1000&&!mailbox.take());
    mailbox.publish(withHud);assert(mailbox.take()->ammoHudOffset==withHud.ammoHudOffset);
    mailbox.publish(withIndicator);assert(mailbox.take()->indicatorOffset==withIndicator.indicatorOffset);
    const auto lines=pouchBoundary(config,pouch,PouchHint::Ready);
    assert(lines.size()==12);
    for(const auto& line:lines)for(const auto* endpoint:{line.startGame,line.endGame}) {
        const auto local=transformPoint(inverse(pouch),{endpoint[0],endpoint[1],endpoint[2]});
        for(int axis=0;axis<3;++axis)assert(std::abs(std::abs(local[axis]-config.grabCenter[axis])-config.grabHalfExtents[axis])<.001f);
    }
    for(int axis=0;axis<3;++axis) {
        auto within=config.grabCenter,outside=within;within[axis]+=.99f*config.grabHalfExtents[axis];outside[axis]+=1.01f*config.grabHalfExtents[axis];
        assert(insidePouch(config,pouch,transformPoint(pouch,within))&&!insidePouch(config,pouch,transformPoint(pouch,outside)));
    }
    const Point viewer{2400,-400,150};const auto hint=pouchHintPose(config,pouch,viewer);assert(hint&&std::abs(hint->physicalWidth/hint->physicalHeight-4.f)<.001f);
    float facing=0;for(int i=0;i<3;++i)facing+=hint->front[i]*(viewer[i]-hint->center[i]);assert(facing>0);
    // Independent six-axis placement: rotation changes the panel axes, never
    // its anchor/offset or the real pickup volume. Fixed mode ignores the head.
    const auto identity=transform(Pose{});
    auto placed=withIndicator;placed.grabCenter={0,4,3};placed.grabHalfExtents={4,3,3};
    const auto fixed=pouchHintPose(placed,identity,{0,20,30});const auto turnedHead=pouchHintPose(placed,identity,{50,-20,10});
    assert(fixed&&turnedHead);
    assert(fixed->center[0]==2&&fixed->center[1]==7&&fixed->center[2]==7);
    assert(std::abs(fixed->front[0]-1)<.001f&&std::abs(fixed->right[2]+1)<.001f&&fixed->up[1]==1);
    for(int i=0;i<3;++i)assert(fixed->center[i]==turnedHead->center[i]&&fixed->front[i]==turnedHead->front[i]);
    auto neutral=placed;neutral.indicatorRotation=identity;neutral.indicatorOffset={0,0,0};
    const auto beforeLines=pouchBoundary(neutral,identity,PouchHint::Ready),afterLines=pouchBoundary(placed,identity,PouchHint::Ready);
    for(unsigned n=0;n<12;++n)for(int i=0;i<3;++i)assert(beforeLines[n].startGame[i]==afterLines[n].startGame[i]&&beforeLines[n].endGame[i]==afterLines[n].endGame[i]);
    // Outward comfort distance stays eight game units even on a resized bag.
    auto billboard=config;billboard.grabCenter={0,0,0};auto scaled=identity;scaled.scale=2;
    const auto front=pouchHintPose(billboard,scaled,{0,30,0});assert(front&&std::abs(front->center[1]-8)<.001f&&front->front[1]>.999f);
    billboard.indicatorRotation=transform({{}, {0,0,.70710678f,.70710678f},1});
    const auto rolled=pouchHintPose(billboard,scaled,{0,30,0});assert(rolled&&std::abs(rolled->right[2]-1)<.001f);
    for(int i=0;i<3;++i)assert(std::abs(rolled->center[i]-front->center[i])<.001f);
    for(const auto invalid:{"nan","999","invalid"}) {
        {std::ofstream out(path);out<<"[Pouch]\nfScale = "<<invalid<<'\n';}
        bool rejected=false;try{loadPouchConfig(path);}catch(...){rejected=true;}assert(rejected);
        {std::ofstream out(path);out<<"[AmmoHUD]\nfOffsetOutwardGame = "<<invalid<<'\n';}
        rejected=false;try{loadPouchConfig(path);}catch(...){rejected=true;}assert(rejected);
        {std::ofstream out(path);out<<"[PouchUI]\nfIndicatorTiltDegrees = "<<invalid<<'\n';}
        rejected=false;try{loadPouchConfig(path);}catch(...){rejected=true;}assert(rejected);
    }
    {
    using namespace rock::api;const auto identity=transform(Pose{});
    core::SnapshotV1 frame;frame.frameIndex=77;frame.worldGeneration=1;frame.skeletonGeneration=2;frame.providerGeneration=3;
    SampleV1 sample;sample.frameIndex=77;sample.worldGeneration=1;sample.skeletonGeneration=2;sample.providerGeneration=3;
    collision::PlayerColliderDescriptorV1 left;left.hand=Hand::Left;left.frameIndex=77;left.flags=1|2|4|8;left.transform=identity;
    std::array entries{left};const auto center=palmSample(entries,sample,frame,Hand::Left);assert(center);
    PouchConfig pouch;pouch.grabCenter={0,0,0};pouch.grabHalfExtents={2,2,2};
    assert(insidePouch(pouch,identity,{center->translate[0],center->translate[1],center->translate[2]}));
    assert(!insidePouch(pouch,identity,{-8,0,0})); // wrist can stay outside with palm inside
    entries[0].hand=Hand::Right;assert(!palmSample(entries,sample,frame,Hand::Left));entries[0]=left;
    entries[0].flags&=~4u;assert(!palmSample(entries,sample,frame,Hand::Left));entries[0]=left;
    ++sample.skeletonGeneration;assert(!palmSample(entries,sample,frame,Hand::Left));--sample.skeletonGeneration;
    --entries[0].frameIndex;assert(!palmSample(entries,sample,frame,Hand::Left));
    const std::array duplicate{left,left};assert(!palmSample(duplicate,sample,frame,Hand::Left));

    }
    // Leave a valid generated fixture for PALM's separately built bridge test.
    std::filesystem::remove(path);loadPouchConfig(path,true);
}
