#pragma once
#include "SlideMotion.h"
#include <filesystem>
#include <memory>
#include <ROCK/Grab.h>
#include <algorithm>
#include <cmath>

namespace diamond {
    struct PouchConfig {
        rock::api::Transform chestLocal;
        Point grabCenter{},grabHalfExtents{};
        Point indicatorOffset{0,0,8};
        rock::api::Transform indicatorRotation{transform(Pose{})};
        bool indicatorFacePlayer{true};
        // The weapon counter shows the chambered round as a cartridge beside
        // the magazine count; off, it counts it with the magazine.
        bool counterChamberCartridge{true};
        bool enabled{true},haptics{true},showGrabZone{true};
        float hapticIntensity{.35f},hapticInterval{.12f};
    };
    PouchConfig loadPouchConfig(const std::filesystem::path&,bool createIfMissing=false);
    bool insidePouch(const PouchConfig&,const rock::api::Transform& pouchWorld,const Point& handWorld) noexcept;
    inline bool pouchHandFree(const rock::api::grab::HandInteractionState& hand) noexcept {
        constexpr auto occupied=(1u<<3)|(1u<<4)|(1u<<5)|(1u<<6)|(1u<<7)|(1u<<8)|(1u<<10)|(1u<<12)|(1u<<13)|(1u<<14)|(1u<<22)|(1u<<23);
        return (hand.flags&1)&&!(hand.flags&occupied)&&!hand.heldBodyCount&&
            (hand.phase==rock::api::grab::HandInteractionPhase::Idle||hand.phase==rock::api::grab::HandInteractionPhase::Touching);
    }
    // Physical ownership, not raw button level, is the release authority.
    // Toggle releases and force-grab completion can happen on a pressed button.
    inline std::uint32_t pouchReleasedReference(std::uint32_t& candidate,std::uint32_t held,
        rock::api::Status liveStatus) noexcept {
        if(held){candidate=held;return 0;}
        if(liveStatus!=rock::api::Status::HandUnavailable)return 0;
        const auto released=candidate;candidate=0;return released;
    }
    class PouchFeedback {
    public:
        bool update(bool available,float delta,float interval) noexcept {
            if(!available){remaining_=0;return false;}
            if(std::isfinite(delta))remaining_-=std::clamp(delta,0.f,.1f);
            if(remaining_>0)return false;
            remaining_=interval;return true;
        }
        void reset() noexcept {remaining_=0;}
    private:float remaining_{};
    };
    class PouchPress {
    public:
        bool update(bool available,bool held,bool inside,bool enabled) noexcept {
            if(!available){seen_=false;return false;}
            const bool pressed=seen_&&!held_&&held;
            const bool entered=seen_&&!inside_&&inside;
            seen_=true;held_=held;inside_=inside;
            return held&&inside&&enabled&&(pressed||entered);
        }
        void reset() noexcept {*this={};}
    private:
        bool seen_{},held_{},inside_{};
    };
    // Owns only the visual pouch. All magazine creation/grabs stay in the
    // existing reload/native provider path. No scene lookup or file I/O loops.
    class AmmoPouch {
    public:
        AmmoPouch();
        ~AmmoPouch();
        bool prepare(const PouchConfig&);
        void configure(const PouchConfig&) noexcept;
        bool update(std::uint32_t skeletonGeneration,rock::api::Transform& world);
        void detach() noexcept;
        const PouchConfig& config() const noexcept {return config_;}
    private:
        struct Scene;
        std::unique_ptr<Scene> scene_;
        PouchConfig config_;
    };
}
