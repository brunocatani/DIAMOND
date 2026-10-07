#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace diamond {
// Native velocity setters require the dynamic-initialized bit. Merely lacking
// the static/keyframed bits also admits a body whose motion is not ready yet.
inline bool liveRoundDynamic(std::uint32_t flags,std::uint32_t motionIndex) noexcept {
    return (flags&7)==2&&motionIndex!=0;
}
// This is only the short wait for native 3D/physics creation. The engine owns
// the persistent ammo reference; expiring/resetting a ticket never deletes it.
struct LiveRoundLaunch {
    std::uint32_t reference{},ammo{},cell{};
    std::array<float,3> velocity{},spin{};
    float age{};
    bool prepared{},launched{};
    float launchAge{};
};
class LiveRoundMotion {
public:
    static constexpr std::size_t capacity=32;
    static constexpr float loadTimeout=1.5f;
    bool available() const noexcept {
        return std::any_of(entries_.begin(),entries_.end(),[](const auto& e){return !e.reference;});
    }
    bool empty() const noexcept {
        return std::none_of(entries_.begin(),entries_.end(),[](const auto& e){return e.reference!=0;});
    }
    bool add(const LiveRoundLaunch& entry) noexcept {
        if(!entry.reference||!entry.ammo||!entry.cell)return false;
        for(const auto& e:entries_)if(e.reference==entry.reference)return false;
        for(auto& e:entries_)if(!e.reference){e=entry;e.age=0;return true;}
        return false;
    }
    void clear() noexcept {entries_={};}
    void world(std::uint32_t generation) noexcept {
        if(generation!=world_){clear();world_=generation;}
    }
    // Callback returns true after applying motion OR cancelling it because the
    // reference was picked up/deleted. Timeout is delivered exactly once.
    template<class Apply>void update(float dt,Apply&& apply) {
        dt=std::isfinite(dt)?std::clamp(dt,0.f,.1f):0;
        for(auto& e:entries_)if(e.reference) {
            e.age+=dt;const bool expired=e.age>=loadTimeout;
            if(apply(e,expired)||expired)e={};
        }
    }
private:
    std::array<LiveRoundLaunch,capacity> entries_{};
    std::uint32_t world_{};
};
}
