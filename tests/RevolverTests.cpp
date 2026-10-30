#include "Profile.h"
#include "GrabLocations.h"
#include "SlideMotion.h"
#include <cassert>
#include <cmath>
#include <iostream>

// Captured .44 DA source: a stationary crane, indexing cylinder and hammer
// cycle while firing, independently of the cylinder's opening gesture.
int main(int argc,char** argv) {
    assert(argc==3);
    auto pack=diamond::loadSlidePack(argv[1]);
    diamond::applyGrabLocations(pack,diamond::loadGrabLocations(argv[2]));
    const auto& p=pack.variants.front().profile;
    assert(p.grabPoints&&!p.grabPoints->empty());
    const auto contact=p.grabPoints->front().position;
    const auto a=diamond::transformPoint(diamond::transform(diamond::sampleSlide(p,p.slideTrack,0)),contact);
    const auto b=diamond::transformPoint(diamond::transform(diamond::sampleSlide(p,p.slideTrack,1)),contact);
    diamond::SlideMotion motion;
    assert(motion.begin(p,a));motion.pull(b);
    assert(std::abs(motion.progress()-1)<.0001f);
    motion.release();motion.tick(2);
    assert(std::abs(motion.progress()-1)<.0001f);
    assert(motion.begin(p,b));motion.pull(a);motion.release();
    assert(motion.progress()<.0001f);
    bool distinguishesFiring=false;
    for(unsigned i=0;i<p.tracks.size();++i) {
        const auto& curve=p.tracks[i].firePoses;
        assert(curve.size()>1);
        const auto closed=diamond::sampleSlide(p,i,0);
        for(unsigned frame=0;frame<curve.size();++frame) {
            const auto sampled=diamond::sampleMechanism(p,i,0,false,true,p.fireDuration*float(frame)/float(curve.size()-1));
            for(unsigned c=0;c<3;++c)assert(std::abs(sampled.position[c]-curve[frame].position[c])<.0001f);
            float dot=0,restDot=0;
            for(unsigned c=0;c<4;++c){dot+=sampled.quaternion[c]*curve[frame].quaternion[c];restDot+=sampled.quaternion[c]*closed.quaternion[c];}
            assert(std::abs(std::abs(dot)-1)<.0001f);
            distinguishesFiring|=std::abs(restDot)<.99f;
        }
    }
    assert(distinguishesFiring);
    std::cout<<"Captured cylinder input holds open; every firing follower follows the DA source instead of the access stroke\n";
}
