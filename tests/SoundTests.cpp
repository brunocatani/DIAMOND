#include "ReloadSounds.h"
#include <cassert>
#include <iostream>
using namespace diamond;
int main(int argc,char** argv){try{
    assert(argc==2);const auto profiles=loadSounds(argv[1]);assert(profiles.size()==7);
    for(const auto& p:profiles){assert(p.weapon.localId==0xf9b&&!p.cues.empty());bool dry=false;for(const auto& c:p.cues)if(c.enabled&&c.trigger==SoundTrigger::DryFire)dry=c.descriptor.plugin=="fallout4.esm"&&c.descriptor.localId==0x1dacd;assert(dry);}
    SoundCue c;c.enabled=true;c.trigger=SoundTrigger::Opening;c.progress=.5f;SoundCueGate g;
    assert(!g.cross(0,c,0,.4f));assert(g.cross(0,c,.4f,.51f));assert(!g.cross(0,c,.51f,.51f));assert(!g.cross(0,c,.51f,.49f));assert(!g.cross(0,c,.49f,.51f));
    assert(!g.cross(0,c,.51f,.3f));assert(g.cross(0,c,.3f,.6f));g.reset();assert(g.cross(0,c,0,1));
    c.trigger=SoundTrigger::Closing;c.progress=0;assert(g.cross(1,c,1,0));assert(!g.cross(1,c,0,0));
    std::cout<<"PASS: seven exported sound profiles, source dry-fire identity, direction/hold/jitter/rearm/skipped-frame cues\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
