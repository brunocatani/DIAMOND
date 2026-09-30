#include "AmmoPouch.h"
#include <cassert>
#include <limits>
using namespace diamond;
int main(int argc,char** argv) {
    assert(argc==2);const auto config=loadPouchConfig(argv[1]);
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
}
