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
        std::string runtimePath;
    };
    struct Profile {
        std::string recipeId, animation, animationHash;
        FormKey weapon;
        std::vector<FormKey> mods;
        std::vector<Track> tracks;
        std::vector<std::uint32_t> slideTracks;
        std::uint32_t slideTrack{}, openFrame{}, closedFrame{}, frames{};
        float duration{};
        bool springReturn{};
        std::string framePath;
    };
    struct SlideVariant {FormKey receiver,magazine;Profile profile;};
    struct ConfigurationSlot {std::string name;std::vector<FormKey> records;};
    struct SlidePack {
        FormKey weapon;
        std::vector<ConfigurationSlot> slots;
        std::vector<SlideVariant> variants;
    };
    SlidePack parseSlidePack(std::string_view json);
    // One bounded startup read. Never call from a provider/frame callback.
    SlidePack loadSlidePack(const std::filesystem::path& path);
    // Samples the authoring curve directly; pull=0 closed, pull=1 fully open.
    Pose sampleSlide(const Profile& profile,std::uint32_t track,float pull);
}
