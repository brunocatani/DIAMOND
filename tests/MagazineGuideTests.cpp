#include "Magazine.h"
#include <cassert>
#include <cmath>
using namespace diamond;
int main() {
    // A compact straight magazine path; exercise production swept-capture math
    // without loading or authoring a weapon collection.
    MagazineProfile p;p.seat=transform(Pose{});p.handInMagazine=transform(Pose{});
    p.outward={0,0,-1};p.travel=12;p.captureRadius=1.5f;p.releaseMargin=2;
    const auto hand=[](float x,float depth){return transform({{x,0,-depth},{0,0,0,1},1});};
    MagazineMotion m;assert(m.eject());m.supply(p,hand(3,6));
    m.move(p,hand(1.9f,6));assert(m.phase()==MagazinePhase::Rail); // offset approach missed the old narrow line
    m.move(p,hand(1.9f,.3f));assert(m.phase()==MagazinePhase::Seating);
    for(int i=0;i<3;++i)assert(std::abs(m.pose().translate[i]-p.seat.translate[i])<1e-5f);
    m.reset();assert(m.eject());m.supply(p,hand(4,6));m.move(p,hand(3,6));assert(m.phase()==MagazinePhase::Free);
    // No enlarged infinite rail: approaches beyond either end remain free.
    for(float depth:{-4.f,16.f}){m.reset();assert(m.eject());m.supply(p,hand(4,depth));m.move(p,hand(0,depth));assert(m.phase()==MagazinePhase::Free);}
    // Withdrawal/cooldown must still prevent immediate reattachment.
    m.reset();assert(m.eject());m.supply(p,hand(0,6));m.requireGuideExit();
    auto body=hand(0,6);m.move(p,hand(0,6),&body);assert(m.phase()==MagazinePhase::Free);
    body=hand(4,6);m.move(p,body,&body);assert(m.phase()==MagazinePhase::Free);
    body=hand(0,6);m.move(p,body,&body,false);assert(m.phase()==MagazinePhase::Free);
    m.move(p,body,&body,true);assert(m.phase()==MagazinePhase::Rail);
}
