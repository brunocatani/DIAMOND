#include "ReloadSounds.h"
#include <cassert>
#include <iostream>
using namespace diamond;
int main(int argc,char** argv){try{
    if(argc==2&&std::string_view(argv[1])=="--defaults"){
        SoundProfile p;applyMissingSoundDefaults(p);assert(p.cues.size()==3);
        assert(p.cues[0].descriptor.localId==0x1dacd&&p.cues[1].descriptor.localId==0xc7d67&&p.cues[2].descriptor.localId==0xc7d68);
        applyMissingSoundDefaults(p);assert(p.cues.size()==3);
        p.cues[0].descriptor={"native.esp",123};p.cues[0].enabled=false;
        applyMissingSoundDefaults(p);assert(!p.cues[0].enabled&&p.cues[0].descriptor.localId==123);
        SoundProfile releaseOnly;SoundCue release;release.id="release";release.trigger=SoundTrigger::BoltRelease;release.descriptor={"native.esp",456};release.enabled=true;releaseOnly.cues.push_back(release);
        applyMissingSoundDefaults(releaseOnly);assert(releaseOnly.cues.back().descriptor==release.descriptor);
        SoundCueGate gate;gate.mark(2);assert(!gate.cross(2,p.cues[2],1,.5f));
        assert(!gate.cross(2,p.cues[2],.5f,1));assert(gate.cross(2,p.cues[2],1,.5f));
        p.cues[2].progress=0;gate.mark(2);assert(!gate.cross(2,p.cues[2],1,.5f));assert(!gate.cross(2,p.cues[2],.5f,0));
        assert(!gate.cross(2,p.cues[2],0,1));assert(gate.cross(2,p.cues[2],1,0));
        std::cout<<"PASS mechanical sound defaults, native mute, reuse and closing rearm\n";return 0;
    }
    assert(argc==2);const std::filesystem::path root=argv[1];std::size_t total=0;
    for(const auto& [name,count]:std::array<std::pair<const char*,std::size_t>,6>{{{"Glock",7},{"RU556",8},{"M1A",4},{"Timberwolf",2},{"L118A2",2},{"Thanatos",2}}}) {
        const auto pack=loadSlidePack(root/(std::string(name)+".json"));
        const auto profiles=loadSounds(root/(std::string(name)+"Sounds.json"));assert(profiles.size()==count);
        validateSoundCoverage(pack,profiles);total+=profiles.size();
        for(const auto& p:profiles){assert(p.weapon==pack.weapon&&!p.cues.empty());bool dry=false;for(const auto& c:p.cues)if(c.enabled&&c.trigger==SoundTrigger::DryFire)dry=c.descriptor.plugin=="fallout4.esm"&&c.descriptor.localId==0x1dacd;assert(dry);}
        const auto rejected=[&](const auto& invalid){try{validateSoundCoverage(pack,invalid);return false;}catch(const std::exception&){return true;}};
        auto bad=profiles;bad.pop_back();assert(rejected(bad));bad=profiles;bad[0].weapon.localId^=1;assert(rejected(bad));
        bad=profiles;bad[0].magazine.localId=0xffffff;assert(rejected(bad));bad=profiles;bad.push_back(bad.front());assert(rejected(bad));
    }
    SoundCue c;c.enabled=true;c.trigger=SoundTrigger::Opening;c.progress=.5f;SoundCueGate g;
    assert(!g.cross(0,c,0,.4f));assert(g.cross(0,c,.4f,.51f));assert(!g.cross(0,c,.51f,.51f));assert(!g.cross(0,c,.51f,.49f));assert(!g.cross(0,c,.49f,.51f));
    assert(!g.cross(0,c,.51f,.3f));assert(g.cross(0,c,.3f,.6f));g.reset();assert(g.cross(0,c,0,1));
    c.trigger=SoundTrigger::Closing;c.progress=0;assert(g.cross(1,c,1,0));assert(!g.cross(1,c,0,0));
    c.trigger=SoundTrigger::Opening;c.progress=0;assert(g.cross(2,c,0,.1f));assert(!g.cross(2,c,.1f,.1f));assert(!g.cross(2,c,.1f,0));assert(g.cross(2,c,0,.1f));
    std::cout<<"PASS: "<<total<<" exported magazine sound profiles, exact weapon coverage, dry-fire identity, direction/hold/jitter/rearm/skipped-frame cues\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
