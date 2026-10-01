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
    assert(argc==2);const std::filesystem::path path=argv[1];std::filesystem::remove(path);
    const auto config=loadPouchConfig(path,true);
    assert((config.ammoHudOffset==Point{0,0,6}));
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
    assert(!gesture.update(true,true,true,true)); // entering while held cannot draw
    assert(!gesture.update(false,false,true,true));assert(!gesture.update(true,true,true,true));
    assert(!gesture.update(true,false,true,true));assert(!gesture.update(true,true,true,false));
    assert(!gesture.update(true,true,true,true)); // becoming enabled does not replay input
    gesture.reset();assert(!gesture.update(true,false,true,true));assert(gesture.update(true,true,true,true));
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
    // PALM's settings caller and ROCK's frame callback are different threads.
    // The production mailbox publishes complete snapshots and keeps the latest.
    PouchSettingsMailbox mailbox;std::atomic_bool done{};
    std::thread producer([&]{for(int n=1;n<=1000;++n){auto value=config;value.chestLocal.translate[0]=float(n);value.grabCenter[0]=float(-n);mailbox.publish(value);}done=true;});
    int last=0;
    while(!done.load()){if(const auto value=mailbox.take()){assert(value->chestLocal.translate[0]==-value->grabCenter[0]);last=static_cast<int>(value->chestLocal.translate[0]);}std::this_thread::yield();}
    producer.join();if(const auto value=mailbox.take())last=static_cast<int>(value->chestLocal.translate[0]);assert(last==1000&&!mailbox.take());
    mailbox.publish(withHud);assert(mailbox.take()->ammoHudOffset==withHud.ammoHudOffset);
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
    for(const auto invalid:{"nan","999","invalid"}) {
        {std::ofstream out(path);out<<"[Pouch]\nfScale = "<<invalid<<'\n';}
        bool rejected=false;try{loadPouchConfig(path);}catch(...){rejected=true;}assert(rejected);
        {std::ofstream out(path);out<<"[AmmoHUD]\nfOffsetOutwardGame = "<<invalid<<'\n';}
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
