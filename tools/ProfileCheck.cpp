#include "Profile.h"
#include "Magazine.h"
#include "ReloadSounds.h"
#include <iostream>
int main(int argc,char** argv) {
    if(argc!=2){std::cerr<<"Usage: DiamondProfileCheck <weapon profile.json>\n";return 2;}
    try {
        const auto pack=diamond::loadSlidePack(argv[1]);
        const auto magazines=diamond::loadMagazines(std::filesystem::path(argv[1]).parent_path()/(std::filesystem::path(argv[1]).stem().string()+"Magazines.json"));
        diamond::validateMagazineCoverage(pack,magazines);
        const auto sounds=diamond::loadSounds(std::filesystem::path(argv[1]).parent_path()/(std::filesystem::path(argv[1]).stem().string()+"Sounds.json"));
        diamond::validateSoundCoverage(pack,sounds);
        std::size_t samples=0;for(const auto& v:pack.variants)samples+=v.profile.frames*v.profile.tracks.size();
        std::cout<<"Valid weapon profile: "<<pack.variants.size()<<" receiver/magazine selections, "<<pack.slots.size()<<" configuration slots, "<<samples<<" full follower samples\n";
        std::cout<<"This verifies imported data only; in-game source binding and mechanics require runtime validation.\n";
        std::cout<<"Validated "<<magazines.size()<<" magazine rails, capacities and complete saved hand poses\n";
        return 0;
    }catch(const std::exception& error){std::cerr<<"Rejected profile: "<<error.what()<<"\n";return 1;}
}
