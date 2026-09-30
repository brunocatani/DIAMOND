#include "Magazine.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>

using namespace diamond;
namespace {
auto atDistance(const MagazineProfile& p,float distance) {
    auto mag=p.seat;for(int i=0;i<3;++i)mag.translate[i]+=p.outward[i]*distance;
    return compose(mag,p.handInMagazine);
}
void near(const rock::api::Transform& a,const rock::api::Transform& b) {
    for(int i=0;i<3;++i)assert(std::abs(a.translate[i]-b.translate[i])<.002f);
    for(int i=0;i<9;++i)assert(std::abs(a.rotate[i]-b.rotate[i])<.002f);
}
}
int main(int argc,char** argv) {
    assert(argc==2);const auto profiles=loadMagazines(argv[1]);assert(profiles.size()==6);
    const auto slides=loadSlidePack(std::filesystem::path(argv[1]).parent_path()/"Glock.json");
    validateMagazineCoverage(slides,profiles);
    // Runtime selects by the complete canonical FormKey, not local ID alone.
    std::size_t reloadVariants=0;
    for(const auto& variant:slides.variants) {
        const auto selected=std::find_if(profiles.begin(),profiles.end(),[&](const auto& p){return p.record==variant.magazine;});
        if(selected!=profiles.end())++reloadVariants;
        else assert(variant.magazine.localId==0x2e6c);
    }
    assert(reloadVariants==168);
    auto wrongCase=profiles;wrongCase[0].record.plugin="Glock19x.esp";bool rejected=false;
    try{validateMagazineCoverage(slides,wrongCase);}catch(const std::exception&){rejected=true;}assert(rejected);
    const std::array<std::pair<std::uint32_t,std::uint32_t>,6> expected{{{0xfa4,17},{0xfa5,22},{0x176f,24},{0x1770,29},{0x1779,33},{0x177a,38}}};
    for(const auto& p:profiles) {
        const auto it=std::find_if(expected.begin(),expected.end(),[&](const auto& e){return e.first==p.record.localId;});
        assert(it!=expected.end()&&p.capacity==it->second);
        MagazineMotion motion;assert(motion.eject());assert(!motion.eject());
        auto hand=atDistance(p,p.travel+p.captureRadius*3);motion.supply(p,hand);
        assert(motion.phase()==MagazinePhase::Free);near(compose(motion.pose(),p.handInMagazine),hand);
        // Supplying again cannot teleport or duplicate the carried magazine.
        const auto before=motion.pose();motion.supply(p,atDistance(p,0));near(motion.pose(),before);
        hand=atDistance(p,p.travel-p.captureRadius*2);motion.move(p,hand);
        assert(motion.phase()==MagazinePhase::Rail);
        near(motion.pose(),compose(atDistance(p,p.travel),inverse(p.handInMagazine)));
        // Rail is relative to capture, not an immediate seat when a long frame
        // crosses the capture sphere. Lateral wrist movement stays constrained.
        const auto capture=hand;
        hand.translate[0]+=p.outward[1]*5;hand.translate[1]-=p.outward[0]*5;
        motion.move(p,hand);
        assert(motion.phase()==MagazinePhase::Rail);
        hand=capture;
        for(int i=0;i<3;++i)hand.translate[i]+=p.outward[i]*(p.releaseMargin+1);
        motion.move(p,hand);assert(motion.phase()==MagazinePhase::Free);
        // Recapture then push the complete authored distance and commit once.
        hand=atDistance(p,p.travel);motion.move(p,hand);assert(motion.phase()==MagazinePhase::Rail);
        for(int i=0;i<3;++i)hand.translate[i]-=p.outward[i]*p.travel;
        motion.move(p,hand);assert(motion.phase()==MagazinePhase::Seating);near(motion.pose(),p.seat);
        motion.seat();assert(motion.phase()==MagazinePhase::Seated);motion.move(p,atDistance(p,100));near(motion.pose(),p.seat);
        assert(motion.eject());motion.reset();assert(motion.phase()==MagazinePhase::Seated);
        // Arbitrary world translation/rotation/scale must not alter raw hand
        // coordinates passed into the rail calculation.
        const auto world=transform({{1450,-370,52},{0,0,.70710678f,.70710678f},1.2f});
        hand=atDistance(p,p.travel);near(compose(inverse(world),compose(world,hand)),hand);
    }
    std::cout<<"PASS: six exact magazine poses/capacities, one replacement per eject, swept capture, withdrawal, full insertion and reset\n";
}
