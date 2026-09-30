#include "AmmoPouch.h"
#include <cassert>
#include <limits>
#include <fstream>
#include <iterator>
#include <DIAMOND/Configuration.h>
using namespace diamond;
int main(int argc,char** argv) {
    assert(argc==2);const std::filesystem::path path=argv[1];std::filesystem::remove(path);
    const auto config=loadPouchConfig(path,true);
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
    for(const auto invalid:{"nan","999","invalid"}) {
        {std::ofstream out(path);out<<"[Pouch]\nfScale = "<<invalid<<'\n';}
        bool rejected=false;try{loadPouchConfig(path);}catch(...){rejected=true;}assert(rejected);
    }
    // Leave a valid generated fixture for PALM's separately built bridge test.
    std::filesystem::remove(path);loadPouchConfig(path,true);
}
