#include "Configuration.h"
#include <cassert>
#include <limits>
#include <fstream>
#include <iterator>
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

    assert(argc==2);const std::filesystem::path directory=argv[1];std::filesystem::remove_all(directory);std::filesystem::create_directories(directory);
    const auto toml=directory/"DIAMOND.toml",ini=directory/"DIAMOND.ini";
    const auto read=[&](const std::filesystem::path& file){std::ifstream input(file);return std::string(std::istreambuf_iterator<char>(input),{});};
    using S=configuration::Setting;
    const auto valueOf=[](const configuration::Snapshot& snapshot,S id){return snapshot.values[static_cast<std::size_t>(id)];};
    {
        // A DIAMOND.ini of earlier versions carries its changed values over once.
        {std::ofstream out(ini);out<<"; custom comment\n[Pouch]\nbEnabled = true\nfUpGame = -13.4\nfRotationXDegrees = 28.0\nfScale = 0.8\n"
            "[GrabArea]\nfHalfHeight = 8.0\n[Feedback]\nbHaptics = false\nbShowGrabZone = false\n[AmmoHUD]\nfOffsetOutwardGame = 6.0\n"
            "[PouchUI]\nfIndicatorRightGame = 12.9\nbIndicatorFacePlayer = false\n";}
        Configuration migrated;assert(migrated.initialize(directory));
        assert(std::filesystem::exists(toml)&&!std::filesystem::exists(ini));
        configuration::Snapshot snapshot;assert(migrated.snapshot(&snapshot)==configuration::Status::Ok&&snapshot.count==configuration::kSettingCount);
        assert(valueOf(snapshot,S::PouchUp)==-13.4f&&valueOf(snapshot,S::PouchRotationX)==28&&valueOf(snapshot,S::PickupHalfHeight)==8);
        assert(valueOf(snapshot,S::Haptics)==0&&valueOf(snapshot,S::IndicatorRight)==12.9f&&valueOf(snapshot,S::IndicatorFacePlayer)==0);
        assert(valueOf(snapshot,S::PickupOutline)==static_cast<float>(configuration::Visibility::Never));
        assert(valueOf(snapshot,S::PouchForward)==9.8f); // never changed: the current default
        const auto taken=migrated.take();assert(taken&&taken->pouch.chestLocal.translate[0]==-13.4f&&!taken->pouch.haptics&&!migrated.take());
        // Writes go to DIAMOND.toml by name and reach the frame owner as a complete value.
        std::string error;
        assert(migrated.setValue(S::MagazineStyle,static_cast<float>(configuration::CounterStyle::Plain),error)==configuration::Status::Ok);
        assert(migrated.setValue(S::IndicatorColor,3,error)==configuration::Status::Ok);
        assert(migrated.setValue(S::PouchScale,1.5f,error)==configuration::Status::Ok);
        assert(migrated.setValue(S::WeaponChamberCartridge,0,error)==configuration::Status::Ok);
        assert(migrated.setValue(S::PouchScale,9,error)==configuration::Status::InvalidArgument);
        assert(migrated.setValue(S::MagazineStyle,1.5f,error)==configuration::Status::InvalidArgument);
        assert(migrated.setValue(S::MagazineStyle,3,error)==configuration::Status::InvalidArgument);
        const auto next=migrated.take();
        assert(next&&next->magazine.style==configuration::CounterStyle::Plain&&next->pouch.indicatorColor==3&&next->pouch.chestLocal.scale==1.5f&&!next->weapon.chamberCartridge);
        const auto text=read(toml);
        assert(text.find("Style = \"Plain\"")!=std::string::npos&&text.find("Color = \"Green\"")!=std::string::npos);
        assert(text.find("Up = -13.4")!=std::string::npos);
    }
    {
        // A later start reads the same file; the player's notes stay with their option.
        auto text=read(toml);const auto at=text.find("Up = -13.4");assert(at!=std::string::npos);
        text.insert(at,"# my chest rig\n");{std::ofstream out(toml);out<<text;}
        Configuration again;assert(again.initialize(directory));
        configuration::Snapshot snapshot;assert(again.snapshot(&snapshot)==configuration::Status::Ok);
        assert(valueOf(snapshot,S::PouchUp)==-13.4f&&valueOf(snapshot,S::MagazineStyle)==0&&valueOf(snapshot,S::PouchScale)==1.5f);
        assert(read(toml).find("# my chest rig")!=std::string::npos);
        // A choice name the file does not know keeps the default.
        {auto edited=read(toml);const auto style=edited.find("Style = \"Plain\"");edited.replace(style,16,"Style = \"Fancy\"");std::ofstream out(toml);out<<edited;}
        Configuration unknown;assert(unknown.initialize(directory));
        assert(unknown.snapshot(&snapshot)==configuration::Status::Ok&&valueOf(snapshot,S::MagazineStyle)==static_cast<float>(configuration::CounterStyle::Hud));
    }
    std::filesystem::remove_all(directory);std::filesystem::create_directories(directory);
    const auto config=makeConfig(defaultValues()).pouch;
    assert((config.indicatorOffset==Point{0,0,8})&&config.indicatorFacePlayer&&validTransform(config.indicatorRotation));
    const auto parent=transform({{2400,-400,50},{0,0,.70710678f,.70710678f},1.2f});
    const auto pouch=compose(parent,config.chestLocal);
    assert(insidePouch(config,pouch,transformPoint(pouch,config.grabCenter)));
    for(int axis=0;axis<3;++axis)for(const float sign:{-1.f,1.f}) {
        auto point=config.grabCenter;point[axis]+=sign*(config.grabHalfExtents[axis]-.01f);
        assert(insidePouch(config,pouch,transformPoint(pouch,point)));
        point[axis]+=sign*.02f;assert(!insidePouch(config,pouch,transformPoint(pouch,point)));
    }
    assert(!insidePouch(config,pouch,{std::numeric_limits<float>::quiet_NaN(),0,0}));
    // Near is the pickup area grown by kNearPouchGame game units, on a resized bag too.
    {
        auto nearby=config;nearby.grabCenter={0,0,0};nearby.grabHalfExtents={2,2,2};auto doubled=transform(Pose{});doubled.scale=2;
        assert(nearPouch(nearby,doubled,{4+kNearPouchGame-.1f,0,0})&&!nearPouch(nearby,doubled,{4+kNearPouchGame+.1f,0,0}));
        assert(pouchPartShows(Visibility::Near,false,true)&&!pouchPartShows(Visibility::Inside,false,true)&&pouchPartShows(Visibility::Inside,true,true));
        assert(!pouchPartShows(Visibility::Never,true,true)&&pouchPartShows(Visibility::Always,false,false));
    }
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
    rock::api::grab::HandInteractionState hand;hand.flags=1;hand.phase=rock::api::grab::HandInteractionPhase::Idle;
    assert(pouchHandFree(hand));
    for(const auto flag:{3,4,5,6,7,8,10,12,13,14,22,23}){hand.flags=1|(1u<<flag);assert(!pouchHandFree(hand));}
    hand.flags=1;hand.heldBodyCount=1;assert(!pouchHandFree(hand));
    // RPS UI's configurator thread and ROCK's frame callback are different threads.
    // The production mailbox publishes complete values and keeps the latest.
    SettingsMailbox mailbox;std::atomic_bool done{};
    Config whole;whole.pouch=config;
    std::thread producer([&]{for(int n=1;n<=1000;++n){auto value=whole;value.pouch.chestLocal.translate[0]=float(n);value.pouch.grabCenter[0]=float(-n);mailbox.publish(value);}done=true;});
    int last=0;
    while(!done.load()){if(const auto value=mailbox.take()){assert(value->pouch.chestLocal.translate[0]==-value->pouch.grabCenter[0]);last=static_cast<int>(value->pouch.chestLocal.translate[0]);}std::this_thread::yield();}
    producer.join();if(const auto value=mailbox.take())last=static_cast<int>(value->pouch.chestLocal.translate[0]);assert(last==1000&&!mailbox.take());
    const auto lines=pouchBoundary(config,pouch,PouchHint::Ready);
    assert(lines.size()==12);
    for(const auto& line:lines)for(const auto* endpoint:{line.start,line.end}) {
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
    auto placed=config;placed.indicatorOffset={2,3,4};placed.indicatorFacePlayer=false;
    placed.indicatorRotation=transform({{},{0,.70710678f,0,.70710678f},1});placed.grabCenter={0,4,3};placed.grabHalfExtents={4,3,3};
    const auto fixed=pouchHintPose(placed,identity,{0,20,30});const auto turnedHead=pouchHintPose(placed,identity,{50,-20,10});
    assert(fixed&&turnedHead);
    assert(fixed->center[0]==2&&fixed->center[1]==7&&fixed->center[2]==7);
    assert(std::abs(fixed->front[0]-1)<.001f&&std::abs(fixed->right[2]+1)<.001f&&fixed->up[1]==1);
    for(int i=0;i<3;++i)assert(fixed->center[i]==turnedHead->center[i]&&fixed->front[i]==turnedHead->front[i]);
    auto neutral=placed;neutral.indicatorRotation=identity;neutral.indicatorOffset={0,0,0};
    const auto beforeLines=pouchBoundary(neutral,identity,PouchHint::Ready),afterLines=pouchBoundary(placed,identity,PouchHint::Ready);
    for(unsigned n=0;n<12;++n)for(int i=0;i<3;++i)assert(beforeLines[n].start[i]==afterLines[n].start[i]&&beforeLines[n].end[i]==afterLines[n].end[i]);
    // Outward comfort distance stays eight game units even on a resized bag.
    auto billboard=config;billboard.grabCenter={0,0,0};auto scaled=identity;scaled.scale=2;
    const auto front=pouchHintPose(billboard,scaled,{0,30,0});assert(front&&std::abs(front->center[1]-8)<.001f&&front->front[1]>.999f);
    billboard.indicatorRotation=transform({{}, {0,0,.70710678f,.70710678f},1});
    const auto rolled=pouchHintPose(billboard,scaled,{0,30,0});assert(rolled&&std::abs(rolled->right[2]-1)<.001f);
    for(int i=0;i<3;++i)assert(std::abs(rolled->center[i]-front->center[i])<.001f);
    {
    using namespace rock::api;const auto identity=transform(Pose{});
    core::Snapshot frame;frame.sample.frameIndex=77;frame.sample.worldGeneration=1;frame.sample.skeletonGeneration=2;frame.sample.providerGeneration=3;
    Sample sample;sample.frameIndex=77;sample.worldGeneration=1;sample.skeletonGeneration=2;sample.providerGeneration=3;
    collision::PlayerColliderDescriptor left;left.hand=Hand::Left;left.frameIndex=77;left.flags=1|2|4|8;left.transform=identity;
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
}
