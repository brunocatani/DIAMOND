#pragma once
#include "Profile.h"
#include <ROCK/Abi.h>
#include <span>

namespace diamond {
    using Point=std::array<float,3>;
    // ROCK's public matrix stores Ni basis rows: local points use transpose(R).
    rock::api::Transform transform(const Pose& pose) noexcept;
    rock::api::Transform compose(const rock::api::Transform& parent,const rock::api::Transform& child) noexcept;
    rock::api::Transform inverse(const rock::api::Transform& value) noexcept;
    Point transformPoint(const rock::api::Transform& value,const Point& point) noexcept;
    bool validTransform(const rock::api::Transform& value) noexcept;

    class SlideMotion {
    public:
        void begin(const Profile& profile,const Point& handInAuthoringSpace);
        void pull(const Point& handInAuthoringSpace) noexcept;
        void release() noexcept { held_=false; }
        void tick(float seconds) noexcept;
        void reset() noexcept {progress_=peak_=manualTarget_=0;held_=manual_=closing_=overpulled_=false;keyCount_=0;}
        void holdOpen() noexcept {progress_=1;peak_=1;}
        bool overpulled() const noexcept {return overpulled_;}
        float progress() const noexcept {return progress_;}
        float peak() const noexcept {return peak_;}
        bool held() const noexcept {return held_;}
        bool active() const noexcept {return held_||progress_>0;}
        bool closingPath() const noexcept {return closing_;}
    private:
        struct Key {Point point;float progress;};
        std::array<Key,8192> curve_{};
        std::size_t keyCount_{};
        Point handStart_{},curveStart_{};
        float progress_{},peak_{};
        bool held_{},overpulled_{};
        bool manual_{},closing_{};
        Point axis_{};
        float travel_{},startProgress_{},manualTarget_{},manualDuration_{};
    };
}
