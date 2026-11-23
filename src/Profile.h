#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#include <optional>
#include "PoseCurve.h"
#include <ROCK/Abi.h>

namespace diamond {
    struct OperatingFingers {
        rock::api::Hand hand{rock::api::Hand::None};
        std::array<rock::api::Transform,15> joints;
    };
    enum class Mechanism {Pistol,ChargingHandle,OperatingHandle,ManualBolt,ReciprocatingBolt,CellLever,ManualCell,Revolver,BreakAction};
    constexpr bool openingFeedAccess(Mechanism mechanism) noexcept {return mechanism==Mechanism::CellLever||mechanism==Mechanism::Revolver||mechanism==Mechanism::BreakAction;}
    constexpr bool chamberlessFeed(Mechanism mechanism) noexcept {return openingFeedAccess(mechanism)||mechanism==Mechanism::ManualCell;}
    enum class MagazineRelease {Button,Manual,Mechanism,None};
    struct SavedHand {
        rock::api::Hand hand{rock::api::Hand::None};
        rock::api::Transform placement;
        std::array<rock::api::Transform,15> fingers;
    };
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
        SharedCurve<Pose> poses;
        std::string runtimePath;
        SharedCurve<Pose> opening,closing;
        SharedCurve<Pose> firePoses;
        SharedCurve<Pose> grabPoses; // Closed-to-open distance mapping while held.
        Pose firedRest;
        bool payload{};
        bool boltFollower{};
        Pose loadedRest,emptyRest;
    };
    struct Profile {
        struct Feed {bool unitLoading{},tubeFeed{},loadWhileClosed{};};
        std::string templateId;
        std::optional<Feed> feed;
        FormKey operatingAttachPoint;
        struct GrabPoint {
            std::string id,name;
            std::array<float,3> position{};
            float radius{};
            std::uint32_t hands{};
        };
        std::string recipeId, animation;
        FormKey weapon;
        std::vector<FormKey> mods;
        std::vector<Track> tracks;
        std::vector<std::uint32_t> slideTracks;
        std::uint32_t slideTrack{}, openFrame{}, closedFrame{}, frames{};
        float duration{};
        bool springReturn{};
        std::string framePath;
        Mechanism mechanism{Mechanism::Pistol};
        MagazineRelease magazineRelease{MagazineRelease::Button};
        std::uint32_t boltTrack{};
        bool manualBoltFromReload{};
        bool slapClose{};
        bool hkSlap{},lastShotHoldOpen{true},singleHandle{},openBolt{};
        SharedCurve<Pose> fireCycle;
        float fireDuration{},ejectProgress{.98f},inputTravel{};
        std::uint32_t fireOpen{};
        std::array<float,3> inputAxis{};
        std::vector<float> openingProgress,closingProgress;
        // Absent keeps ROCK's default part acquisition; present but empty disables grabs.
        std::optional<std::vector<GrabPoint>> grabPoints;
        // No wrist placement: the live ROCK grab owns position and approach.
        std::array<OperatingFingers,2> operatingFingers;
    };
    struct SlideVariant {FormKey receiver,magazine;Profile profile;FormKey operatingPart;};
    struct ConfigurationSlot {std::string name;std::vector<FormKey> records;};
    struct SlidePack {
        FormKey weapon;
        std::vector<ConfigurationSlot> slots;
        std::vector<SlideVariant> variants;
        FormKey standardReceiver;
        FormKey magazineAttachPoint{"fallout4.esm",0x5d4d7},operatingAttachPoint;
        // Mutually exclusive source overrides for the same weapon record.
        FormKey overrideMarker;
        bool requiresOverride{};
        // Explicit private-pack admission for conversions with receiver-owned
        // magazines and underbarrel modes that must retain their native reload.
        std::vector<FormKey> embeddedMagazineReceivers,blockedMods;
        // Native random-selection containers retained alongside their chosen
        // physical magazine. These never select a magazine by themselves.
        std::vector<FormKey> magazineCollections;
        std::vector<FormKey> weaponAliases; // Explicitly authored records sharing this reload and magazine objects.
    };
    SlidePack parseSlidePack(std::string_view json);
    // One bounded startup read. Never call from a provider/frame callback.
    SlidePack loadSlidePack(const std::filesystem::path& path);
    Pose sampleGrabPose(const Profile&,std::uint32_t track,float pull);
    // Samples the authoring curve directly; pull=0 closed, pull=1 fully open.
    Pose sampleSlide(const Profile& profile,std::uint32_t track,float pull);
    Pose interpolate(const Pose&,const Pose&,float);
    // One rigid motion from the first pose to the second: a turn about a fixed
    // axis plus a slide along it. A part whose node origin is away from its
    // hinge stays on the hinge's arc, where interpolate would carry it off.
    Pose swing(const Pose&,const Pose&,float);
    Pose sampleMechanism(const Profile&,std::uint32_t track,float pull,bool closing,bool fired,float fireSeconds=-1);
    SlidePack parseWeaponPack(std::string_view json);
}
