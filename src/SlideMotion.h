#pragma once
#include "Profile.h"
#include <ROCK/Abi.h>
#include <span>
#include <cmath>

namespace diamond {
    using Point=std::array<float,3>;
    constexpr rock::api::Transform identityTransform() noexcept {
        return {{1,0,0,0,1,0,0,0,1},{0,0,0},1};
    }
    // ROCK's public matrix stores Ni basis rows: local points use transpose(R).
    rock::api::Transform transform(const Pose& pose) noexcept;
    rock::api::Transform compose(const rock::api::Transform& parent,const rock::api::Transform& child) noexcept;
    rock::api::Transform inverse(const rock::api::Transform& value) noexcept;
    Point transformPoint(const rock::api::Transform& value,const Point& point) noexcept;
    bool validTransform(const rock::api::Transform& value) noexcept;

    // Per-item mechanism state. No provider keys or live scene pointers persist.
    struct MechanismState {
        float operating{},bolt{},manualTarget{};
        std::uint32_t flags{};
        enum : std::uint32_t { Stored=1,Closing=2,Fired=4,Notched=8,Locked=16,Racked=32,Ejected=64 };
        bool valid() const noexcept {
            return std::isfinite(operating)&&std::isfinite(bolt)&&std::isfinite(manualTarget)&&
                operating>=0&&operating<=1&&bolt>=0&&bolt<=1&&manualTarget>=0&&manualTarget<=1&&!(flags&~127u);
        }
    };

    class SlideMotion {
    public:
        bool begin(const Profile& profile,const Point& handInAuthoringSpace);
        void pull(const Point& handInAuthoringSpace) noexcept;
        void release() noexcept { held_=false; }
        void close() noexcept {closing_=true;manualTarget_=0;}
        void tick(float seconds) noexcept;
        void reset() noexcept {progress_=peak_=manualTarget_=0;held_=manual_=stays_=closing_=overpulled_=displaced_=false;}
        void holdOpen() noexcept {progress_=1;peak_=1;}
        void restore(const Profile& profile,const MechanismState& state) noexcept {
            reset();stays_=profile.mechanism==Mechanism::CellLever;manual_=profile.mechanism==Mechanism::ManualBolt;manualDuration_=profile.duration;
            progress_=peak_=state.operating;manualTarget_=state.manualTarget;closing_=(state.flags&MechanismState::Closing)!=0;
        }
        float manualTarget() const noexcept {return manualTarget_;}
        bool displaced() const noexcept {return displaced_;}
        bool overpulled() const noexcept {return overpulled_;}
        float progress() const noexcept {return progress_;}
        float peak() const noexcept {return peak_;}
        bool held() const noexcept {return held_;}
        bool active() const noexcept {return held_||progress_>0;}
        bool closingPath() const noexcept {return closing_;}
    private:
        Point handStart_{};
        float progress_{},peak_{};
        bool held_{},overpulled_{},displaced_{};
        bool manual_{},stays_{},closing_{};
        Point axis_{};
        float travel_{},startProgress_{},manualTarget_{},manualDuration_{};
    };
}
