#pragma once
#include "SlideMotion.h"
#include <ROCK/Collision.h>
#include <ROCK/Core.h>
#include <optional>

namespace diamond {
enum class PalmSampleUse { Pickup, Visual };
// The provider constructs this anchor from the wrist and finger bases; its
// translation is in the palm. Never replace missing evidence with the wrist.
inline std::optional<rock::api::Transform> palmSample(std::span<const rock::api::collision::PlayerColliderDescriptor> colliders,
    const rock::api::Sample& publication,const rock::api::core::Snapshot& frame,rock::api::Hand hand,
    PalmSampleUse use=PalmSampleUse::Pickup) noexcept {
    using namespace rock::api::collision;
    if(publication.frameIndex!=frame.sample.frameIndex||publication.worldGeneration!=frame.sample.worldGeneration||
        publication.skeletonGeneration!=frame.sample.skeletonGeneration||publication.providerGeneration!=frame.sample.providerGeneration)return {};
    // A weapon's firing palm intentionally has contacts suppressed. Its live
    // target is still a valid visual anchor; collision enablement is not pose
    // validity. Pickup keeps its original enabled-collider requirement.
    const auto required=static_cast<unsigned>(PlayerColliderFlag::Valid)|
        static_cast<unsigned>(use==PalmSampleUse::Pickup?PlayerColliderFlag::Enabled:PlayerColliderFlag::LifecycleAllowed)|
        static_cast<unsigned>(PlayerColliderFlag::PrimaryPalmAnchor)|static_cast<unsigned>(PlayerColliderFlag::TransformValid);
    std::optional<rock::api::Transform> result;
    for(const auto& collider:colliders)if(collider.kind==PlayerColliderKind::Hand&&collider.hand==hand&&(collider.flags&required)==required) {
        if(result||collider.frameIndex!=frame.sample.frameIndex||!validTransform(collider.transform))return {};
        result=collider.transform;
    }
    return result;
}
}
