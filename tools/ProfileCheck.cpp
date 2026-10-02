#include "Profile.h"
#include "Magazine.h"
#include "ReloadSounds.h"
#include "GrabLocations.h"
#include "ContentCatalog.h"
#include "ContentLimits.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <iostream>
int main(int argc,char** argv) {
    if(argc==2&&std::string_view(argv[1])=="--capabilities") {
        using namespace diamond::content_limits;
        std::cout<<nlohmann::json{{"format","diamond-content-validator"},{"version",1},{"catalog",true},
            {"limits",{{"packs",packs},{"worldObjects",worldObjects},{"weaponsPerPack",weaponsPerPack},
                {"variantsPerWeapon",variantsPerWeapon},{"fileBytes",fileBytes},{"packBytes",packBytes},{"catalogBytes",catalogBytes}}}}.dump()<<'\n';return 0;
    }
    if(argc==3&&std::string_view(argv[1])=="--catalog") {
        const std::filesystem::path data(argv[2]);
        const auto catalog=diamond::loadContentCatalog(data/"F4SE/Plugins/DIAMOND/Packs",data);
        nlohmann::json issues=nlohmann::json::array();std::size_t objects=0,variants=0;
        for(const auto& issue:catalog.issues)issues.push_back({{"pack",issue.packId},{"reason",issue.message}});
        for(const auto& weapon:catalog.weapons){objects+=weapon.magazines.size()*2;variants+=weapon.profile.variants.size();}
        const bool valid=issues.empty()&&!catalog.weapons.empty();
        std::cout<<nlohmann::json{{"ok",valid},{"weapons",catalog.weapons.size()},{"variants",variants},{"objects",objects},{"issues",issues}}.dump()<<'\n';return valid?0:1;
    }
    const bool authored=argc==6&&std::string_view(argv[1])=="--authored";
    if(argc!=2&&!authored&&!(argc==4&&std::string_view(argv[1])=="--grab-locations")){std::cerr<<"Usage: DiamondProfileCheck <weapon profile.json> | --authored <profiles> <magazines> <sounds> <grabs> | --grab-locations <locations.json> <profile directory>\n";return 2;}
    try {
        if(authored) {
            auto pack=diamond::loadSlidePack(argv[2]);
            const auto magazines=diamond::loadMagazines(argv[3]);diamond::validateMagazineCoverage(pack,magazines);
            const auto sounds=diamond::loadSounds(argv[4]);diamond::validateSoundCoverage(pack,sounds);
            const auto grabs=diamond::loadGrabLocations(argv[5]);
            for(const auto& point:grabs)if(!diamond::matchesGrabSource(pack,point))throw std::runtime_error("Grab point belongs to another operating source");
            diamond::applyGrabLocations(pack,grabs);
            std::cout<<"Validated "<<pack.variants.size()<<" configurations and "<<magazines.size()<<" magazine fits through DIAMOND's runtime parsers\n";return 0;
        }
        if(argc==4){
            const auto records=diamond::loadGrabLocations(argv[2]);std::vector<bool> accepted(records.size());std::size_t variants=0;
            for(const auto* name:{"Glock","RU556","M1A","Timberwolf","L118A2","Thanatos","MK18","MK18Empire","SREPService","SREPHoneyBadger","SREPAR10","SREPXM16E1"}){
                auto pack=diamond::loadSlidePack(std::filesystem::path(argv[3])/(std::string(name)+".json"));
                std::vector<diamond::GrabLocations> applicable;
                for(std::size_t i=0;i<records.size();++i)if(diamond::matchesGrabSource(pack,records[i])){accepted[i]=true;applicable.push_back(records[i]);}
                const auto matches=diamond::applyGrabLocations(pack,applicable);variants+=matches;
                std::cout<<name<<": "<<matches<<" variants with authored grab locations\n";
            }
            if(std::find(accepted.begin(),accepted.end(),false)!=accepted.end())throw std::runtime_error("Grab locations name an unsupported operating source");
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
