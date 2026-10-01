#pragma once
#include "Profile.h"
#include <span>

namespace diamond {
    struct GrabLocations {
        FormKey weapon;
        std::string group,model,path,name;
        std::vector<Profile::GrabPoint> points;
    };
    std::vector<GrabLocations> parseGrabLocations(std::string_view);
    std::vector<GrabLocations> loadGrabLocations(const std::filesystem::path&);
    // Startup only. Matches authored input-part identity, not recipe indices,
    // which change when native tracks are reduced into runtime follower packs.
    std::size_t applyGrabLocations(SlidePack&,std::span<const GrabLocations>);
    bool matchesGrabSource(const SlidePack&,const GrabLocations&);
}
