#include "Profile.h"
#include "Magazine.h"
#include "ReloadSounds.h"
#include "GrabLocations.h"
#include <algorithm>
#include <iostream>
int main(int argc,char** argv) {
    if(argc!=2&&!(argc==4&&std::string_view(argv[1])=="--grab-locations")){std::cerr<<"Usage: DiamondProfileCheck <weapon profile.json> | --grab-locations <locations.json> <profile directory>\n";return 2;}
    try {
        if(argc==4){
            const auto records=diamond::loadGrabLocations(argv[2]);std::vector<diamond::FormKey> weapons;std::size_t variants=0;
            for(const auto* name:{"Glock","RU556","M1A","Timberwolf","L118A2","Thanatos"}){
                auto pack=diamond::loadSlidePack(std::filesystem::path(argv[3])/(std::string(name)+".json"));
                weapons.push_back(pack.weapon);const auto matches=diamond::applyGrabLocations(pack,records);variants+=matches;
                std::cout<<name<<": "<<matches<<" variants with authored grab locations\n";
            }
            for(const auto& r:records)if(std::find(weapons.begin(),weapons.end(),r.weapon)==weapons.end())throw std::runtime_error("Grab locations name an unsupported weapon");
            std::cout<<"Validated "<<records.size()<<" operating-part policies across "<<variants<<" variants\n";return 0;
        }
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
