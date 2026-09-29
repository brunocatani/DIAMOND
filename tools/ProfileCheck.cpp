#include "Profile.h"
#include <iostream>
int main(int argc,char** argv) {
    if(argc!=2){std::cerr<<"Usage: DiamondProfileCheck <Reload Maker simulation export.json>\n";return 2;}
    try {
        const auto profile=diamond::loadProfile(argv[1]);
        std::cout<<"Valid Glock profile: "<<profile.recipeId<<"\n"
            <<profile.mods.size()<<" exact mods, "<<profile.tracks.size()<<" tracks, "<<profile.frames<<" frames\n"
            <<"Slide: "<<profile.closedFrame<<" closed -> "<<profile.openFrame<<" open\n"
            <<"Magazine travel: "<<profile.rail.travel<<" game units\n";
        for(auto index:profile.slideTracks){
            const auto closed=diamond::sampleSlide(profile,index,0),open=diamond::sampleSlide(profile,index,1);
            std::cout<<profile.tracks[index].name<<": ("<<closed.position[0]<<","<<closed.position[1]<<","<<closed.position[2]
                <<") -> ("<<open.position[0]<<","<<open.position[1]<<","<<open.position[2]<<")\n";
        }
        std::cout<<"This verifies imported data only; in-game source binding and mechanics require runtime validation.\n";
        return 0;
    }catch(const std::exception& error){std::cerr<<"Rejected profile: "<<error.what()<<"\n";return 1;}
}
