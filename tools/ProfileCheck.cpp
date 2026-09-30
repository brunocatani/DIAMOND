#include "Profile.h"
#include "Magazine.h"
#include <iostream>
int main(int argc,char** argv) {
    if(argc!=2){std::cerr<<"Usage: DiamondProfileCheck <Reload Maker Glock slide pack.json>\n";return 2;}
    try {
        const auto pack=diamond::loadSlidePack(argv[1]);
        const auto magazines=diamond::loadMagazines(std::filesystem::path(argv[1]).parent_path()/"GlockMagazines.json");
        diamond::validateMagazineCoverage(pack,magazines);
        std::size_t samples=0;for(const auto& v:pack.variants)samples+=v.profile.frames*v.profile.tracks.size();
        std::cout<<"Valid native Glock slide pack: "<<pack.variants.size()<<" receiver/magazine pairs, "<<pack.slots.size()<<" configuration slots, "<<samples<<" full follower samples\n";
        std::cout<<"This verifies imported data only; in-game source binding and mechanics require runtime validation.\n";
        std::cout<<"Validated "<<magazines.size()<<" magazine rails, capacities and complete saved left-hand poses\n";
        return 0;
    }catch(const std::exception& error){std::cerr<<"Rejected profile: "<<error.what()<<"\n";return 1;}
}
