#pragma once
#include "SlideMotion.h"
#include <algorithm>

namespace diamond {
    struct MagazineProfile {
        FormKey record;
        FormKey fullForm,emptyForm;
        std::string expectedFullModel,expectedEmptyModel;
        std::string model,gripId;
        std::string fullPath{"Weapon/WeaponMagazine"},emptyPath{"Weapon/WeaponExtra3"},emptyHidePrefix;
        std::vector<std::string> emptyHideNodes;
        std::vector<std::string> excludedFullPieces,excludedEmptyPieces;
        std::vector<std::string> parkedMagazinePaths; // Native reload spare, never the supplied physical magazine.
        bool hasPayloadSelector() const noexcept {return !emptyHidePrefix.empty()||!emptyHideNodes.empty();}
        bool isPayload(std::string_view name) const noexcept {
            if(!emptyHidePrefix.empty()&&name.starts_with(emptyHidePrefix))return true;
            for(const auto& node:emptyHideNodes)if(name==node)return true;
            return false;
        }
        std::uint32_t capacity{};
        bool unitLoading{}; // One loose round loads a fixed internal feed.
        bool tubeFeed{}; // Native tube capacity includes its separate chamber.
        bool loadWhileClosed{}; // Side gate access is independent of the action.
        struct Chamber {std::string path;Point offsetInWeapon{};};
        std::vector<Chamber> chambers; // Parallel, individually loaded chambers; offsets from the primary socket.
        std::uint32_t looseCapacity() const noexcept {return unitLoading?1u:capacity;}
        bool sharedBody{}; // Exported full/empty tracks resolve to one magazine node.
        rock::api::Transform seat,handInMagazine;
        std::array<rock::api::Transform,15> fingers;
        SavedHand rightGrip;
        struct RailKey {float progress;Pose delta;};
        std::vector<RailKey> motion;
        struct LoadingPart {std::string path;std::vector<RailKey> motion;};
        std::vector<LoadingPart> loadingParts;
        struct Part {std::string name;rock::api::Transform weaponLocal;std::string path;};
        std::vector<Part> parts;
        std::vector<Part> emptyParts;
        Point outward{};
        Point capturePointInMagazine{}; // Explicit authored point; default is the native carrier origin.
        float travel{},captureRadius{},releaseMargin{},dropSeconds{},ejectionSpeed{};
        float contactAssistRadius{};
        float loadingAssistRadius() const noexcept {return contactAssistRadius>0?contactAssistRadius:std::max(2.5f,captureRadius*3.f);}
    };
    std::vector<MagazineProfile> loadMagazines(const std::filesystem::path& path);
    std::vector<MagazineProfile> parseMagazines(std::string_view bytes);
    void validateMagazineCoverage(const SlidePack&,std::span<const MagazineProfile>);
    MagazineProfile chamberLoadingProfile(const MagazineProfile&,unsigned chamber);
    rock::api::Transform magazineRailPose(const MagazineProfile&,float distance);
    inline const rock::api::Transform& magazineHand(const MagazineProfile& p,rock::api::Hand hand) noexcept {return hand==rock::api::Hand::Right?p.rightGrip.placement:p.handInMagazine;}
    enum class MagazinePhase {Seated,Waiting,Free,Rail,Seating};
    // Same translation rail and swept capture used by Reload Maker. The raw
    // physical wrist remains the input when the displayed wrist is constrained.
    class MagazineMotion {
    public:
        void reset() noexcept {*this={};}
        bool eject() noexcept;
        void supply(const MagazineProfile&,const rock::api::Transform& handInWeapon,rock::api::Hand hand=rock::api::Hand::Left) noexcept;
        void requireGuideExit() noexcept {waitingForPhysicalExit_=true;}
        void move(const MagazineProfile&,const rock::api::Transform& handInWeapon,const rock::api::Transform* physicalMagazine=nullptr,bool captureEnabled=true,bool weaponContact=false) noexcept;
        void dropped() noexcept {if(carried())phase_=MagazinePhase::Waiting;}
        void seat() noexcept {phase_=MagazinePhase::Seated;}
        MagazinePhase phase() const noexcept {return phase_;}
        bool carried() const noexcept {return phase_==MagazinePhase::Free||phase_==MagazinePhase::Rail||phase_==MagazinePhase::Seating;}
        const rock::api::Transform& pose() const noexcept {return pose_;}
    private:
        MagazinePhase phase_{MagazinePhase::Seated};
        rock::api::Transform pose_{};
        Point previous_{},railStartHand_{};
        float railStartDistance_{};
        bool waitingForPhysicalExit_{},assistedCapture_{};
        rock::api::Hand hand_{rock::api::Hand::Left};
    };
}
