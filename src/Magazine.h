#pragma once
#include "SlideMotion.h"

namespace diamond {
    struct MagazineProfile {
        FormKey record;
        std::string model,gripId;
        std::uint32_t capacity{};
        bool sharedBody{}; // Exported full/empty tracks resolve to one magazine node.
        rock::api::Transform seat,handInMagazine;
        std::array<rock::api::Transform,15> fingers;
        struct Part {std::string name;rock::api::Transform weaponLocal;};
        std::vector<Part> parts;
        Point outward{};
        float travel{},captureRadius{},releaseMargin{},dropSeconds{};
    };
    std::vector<MagazineProfile> loadMagazines(const std::filesystem::path& path);
    void validateMagazineCoverage(const SlidePack&,std::span<const MagazineProfile>);
    enum class MagazinePhase {Seated,Waiting,Free,Rail,Seating};
    // Same translation rail and swept capture used by Reload Maker. The raw
    // physical wrist remains the input when the displayed wrist is constrained.
    class MagazineMotion {
    public:
        void reset() noexcept {*this={};}
        bool eject() noexcept;
        void supply(const MagazineProfile&,const rock::api::Transform& handInWeapon) noexcept;
        void move(const MagazineProfile&,const rock::api::Transform& handInWeapon,const rock::api::Transform* physicalMagazine=nullptr,bool captureEnabled=true) noexcept;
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
        bool waitingForPhysicalExit_{};
    };
}
