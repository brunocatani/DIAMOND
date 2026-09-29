#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace diamond {
    struct FormKey {
        std::string plugin;
        std::uint32_t localId{};
        bool operator==(const FormKey&) const = default;
    };
    struct Pose {
        std::array<float,3> position{};
        std::array<float,4> quaternion{0,0,0,1};
        float scale{1};
    };
    struct Track {
        FormKey record;
        std::string model, path, name;
        std::vector<Pose> poses;
    };
    struct MagazineRail {
        std::array<float,3> outward{}, handle{};
        float travel{}, captureRadius{}, releaseMargin{}, animationSeconds{};
        std::uint32_t emptyTrack{}, fullTrack{};
        bool sharedBody{};
    };
    struct Profile {
        std::string recipeId, animation, animationHash;
        FormKey weapon;
        std::vector<FormKey> mods;
        std::vector<Track> tracks;
        std::vector<std::uint32_t> slideTracks, magazineTracks;
        std::uint32_t slideTrack{}, magazineTrack{}, openFrame{}, closedFrame{}, frames{};
        float duration{};
        bool springReturn{};
        MagazineRail rail;
    };
    // One bounded startup read. Never call from a provider/frame callback.
    Profile loadProfile(const std::filesystem::path& path);
    Profile parseProfile(std::string_view json);
    // Samples the authoring curve directly; pull=0 closed, pull=1 fully open.
    Pose sampleSlide(const Profile& profile,std::uint32_t track,float pull);
}
